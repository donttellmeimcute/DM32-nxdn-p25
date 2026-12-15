// SPDX-License-Identifier: GPL-3.0-or-later
// Exchange synthesized C4FM frames with the real YSFGateway handler over loopback.
#include <array>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <netinet/in.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

#include "WiresX.h"
#include "YSFFICH.h"

namespace dm32 {
extern "C" {
#include "ysf/ysf_wiresx.h"
}
}

constexpr size_t networkHeader = 35;
constexpr size_t networkFrame = networkHeader + dm32::YSF_FRAME_BYTES;

// The reference handler uses this for logging. Its decoder and packet writer
// run unchanged, with the logger stub avoiding a broker dependency.
void Log(unsigned int, const char*, ...) {}

struct Exchange {
	const char* name;
	uint8_t command;
	uint32_t room;
	WX_STATUS accepted;
	uint8_t reply_status;
};

static bool check_reply(CWiresX& node, int socket_fd, const Exchange& exchange, std::ostream* raw = nullptr)
{
	dm32::ysf_wx_rx_t rx{};
	dm32::ysf_wx_reply_t reply{};
	bool found = false;
	const uint8_t expected_command =
		exchange.command == dm32::YSF_WX_DX ? dm32::YSF_WX_DX : dm32::YSF_WX_LINK;

	// YSFGateway paces its UDP frames at roughly one every 100 ms.
	for (unsigned tick = 0; tick < 40; ++tick) {
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		node.clock(tick == 0 ? 1000 : 100);
		std::array<uint8_t, 200> packet{};
		const auto size = recv(socket_fd, packet.data(), packet.size(), MSG_DONTWAIT);
		if (size < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
			continue;
		if (size != networkFrame ||
		    std::memcmp(packet.data(), "YSFD", 4) != 0)
			return false;
		if (raw && !raw->write(reinterpret_cast<const char*>(packet.data()), networkFrame))
			return false;
		dm32::ysf_rx_frame_t decoded{};
		if (!dm32::ysf_frame_decode(packet.data() + networkHeader, &decoded.fich,
					   decoded.dch, decoded.dch2, &decoded.dch_len))
			return false;
		decoded.dch2_valid = true;
		found |= dm32::ysf_wx_rx_frame(&rx, &decoded, &reply);
		if (decoded.fich.fi == dm32::YSF_FI_TERMINATOR)
			return found && reply.command == expected_command &&
			       reply.status == exchange.reply_status && reply.room == exchange.room &&
			       reply.node_id == 43683 && std::strcmp(reply.node, "N0TEST-ND") == 0 &&
			       (exchange.room == 0 || std::strcmp(reply.name, "OFFLINE ROOM") == 0);
	}
	return false;
}

static bool check_discovery_capture(const char* path, CWiresX& node, int sink, const Exchange& exchange)
{
	std::ifstream capture(path, std::ios::binary);
	std::array<uint8_t, networkFrame> packet{};
	unsigned headers = 0, terminators = 0, accepted = 0;

	while (capture.read(reinterpret_cast<char*>(packet.data()), packet.size())) {
		auto* frame = packet.data() + networkHeader;
		CYSFFICH fich;
		if (std::memcmp(packet.data(), "YSFD", 4) != 0 ||
		    std::memcmp(packet.data() + 14, "XE1ABC    ALL       ", 20) != 0 ||
		    !fich.decode(frame) || fich.getDGId() != 0 || fich.getDT() != dm32::YSF_DT_DATA_FR)
			return false;
		headers += fich.getFI() == dm32::YSF_FI_HEADER;
		terminators += fich.getFI() == dm32::YSF_FI_TERMINATOR;
		accepted += node.process(frame, packet.data() + 14, fich, false) == exchange.accepted;
	}
	return capture.eof() && !capture.gcount() && headers == 1 && terminators == 1 &&
	       accepted == 1 && check_reply(node, sink, exchange);
}

// Exercise the gateway's own single-unit DX control, separate from a node reply.
static bool check_short_control(CWiresX& node, CYSFNetwork& network, int sink, std::ostream& raw)
{
	node.sendConnect(&network);
	dm32::ysf_wx_rx_t rx{};
	dm32::ysf_wx_reply_t reply{};
	bool observed = false;
	for (unsigned i = 0; i < 4; ++i) {
		std::array<uint8_t, 200> packet{};
		if (recv(sink, packet.data(), packet.size(), MSG_DONTWAIT) != networkFrame ||
		    std::memcmp(packet.data(), "YSFD", 4) != 0)
			return false;
		dm32::ysf_rx_frame_t frame{};
		if (!dm32::ysf_frame_decode(packet.data() + networkHeader, &frame.fich,
					   frame.dch, frame.dch2, &frame.dch_len))
			return false;
		frame.dch2_valid = true;
		if (dm32::ysf_wx_rx_frame(&rx, &frame, &reply))
			return false;
		if (!raw.write(reinterpret_cast<const char*>(packet.data()), networkFrame))
			return false;
		if (frame.fich.fi == dm32::YSF_FI_COMMUNICATION && frame.fich.fn == 1)
			observed = frame.fich.ft == 1 && rx.checked_len == 17 &&
			           std::memcmp(rx.data + 1, "\x5d\x71\x5f\x20", 4) == 0;
	}
	return observed;
}

int main(int argc, char** argv)
{
	if (argc < 2)
		return 2;
	const std::filesystem::path output(argv[1]);
	CYSFNetwork network(0, "N0CALL", false);
	CYSFReflectors reflectors("", 0);
	CWiresX node("N0TEST", "ND", &network, reflectors);
	auto* room = new CYSFReflector;
	room->m_id = "12345";
	room->m_name = "OFFLINE ROOM    ";
	room->m_desc = "OFFLINE ROOM  ";
	reflectors.current().push_back(room);

	const int sink = socket(AF_INET, SOCK_DGRAM, 0);
	if (sink < 0)
		return 1;
	sockaddr_in endpoint{};
	endpoint.sin_family = AF_INET;
	endpoint.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	socklen_t len = sizeof(endpoint);
	if (bind(sink, reinterpret_cast<sockaddr*>(&endpoint), len) ||
	    getsockname(sink, reinterpret_cast<sockaddr*>(&endpoint), &len))
		return 2;
	sockaddr_storage address{};
	std::memcpy(&address, &endpoint, len);
	if (!network.setDestination("MMDVM", address, len))
		return 3;
	node.setInfo("Offline fixture", 439475000, 430475000);

	const unsigned char source[] = "N0CALL    ";
	std::array<uint8_t, dm32::YSF_FRAME_BYTES> frame{};
	std::array<uint8_t, dm32::YSF_WX_UNIT> data{}, empty{};
	dm32::ysf_fich framing{};
	framing.fi = dm32::YSF_FI_COMMUNICATION;
	framing.cs = dm32::YSF_CS_CSD;
	framing.dt = dm32::YSF_DT_DATA_FR;
	CYSFFICH fich;

	// Initialize the reference parser's next payload slot. Its reverse ETX
	// scan starts one byte past the current payload when FN equals FT.
	framing.fn = 2;
	framing.ft = 3;
	dm32::ysf_frame_build(&framing, empty.data(), empty.data(), frame.data());
	if (!fich.decode(frame.data()))
		return 4;
	node.process(frame.data(), source, fich, false);

	framing.fn = framing.ft = 1;
	const Exchange cases[] = {
		{"Find node", dm32::YSF_WX_DX, 0, WX_STATUS::RECONNECT_CURRENT, dm32::YSF_WX_UNLINKED},
		{"Connect", dm32::YSF_WX_LINK, 12345, WX_STATUS::CONNECT_YSF, dm32::YSF_WX_LINKED},
		{"Disconnect", dm32::YSF_WX_UNLINK, 0, WX_STATUS::DISCONNECT, dm32::YSF_WX_UNLINKED},
	};
	for (int i = 2; i < argc; ++i) {
		if (!check_discovery_capture(argv[i], node, sink, cases[0])) {
			std::cerr << "WIRES-X Find node did not complete through MMDVM: " << argv[i] << '\n';
			return 8;
		}
		std::cout << "WIRES-X Find node: DM32 transmit capture accepted through MMDVMHost ("
			  << argv[i] << ")\n";
	}
	for (const auto& exchange : cases) {
		for (unsigned sequence = 0; sequence < 256; ++sequence) {
			if (!dm32::ysf_wx_request(exchange.command, exchange.room, uint8_t(sequence), data.data()))
				return 5;
			dm32::ysf_frame_build(&framing, empty.data(), data.data(), frame.data());
			if (!fich.decode(frame.data()) || node.process(frame.data(), source, fich, false) != exchange.accepted) {
				std::cerr << exchange.name << " rejected sequence input " << sequence << '\n';
				return 6;
			}
		}
		std::ofstream raw(output / ("wiresx-reply-" + std::to_string(exchange.command) + ".ysfd"), std::ios::binary);
		if (!raw || !check_reply(node, sink, exchange, &raw)) {
			std::cerr << exchange.name << " reply did not match the local fixture\n";
			return 7;
		}
		raw.close();
		if (!raw)
			return 7;
		std::cout << "WIRES-X " << exchange.name << ": 256 sequence inputs accepted and gateway reply decoded\n";
	}
	std::ofstream short_control(output / "wiresx-short-control.ysfd", std::ios::binary);
	if (!short_control || !check_short_control(node, network, sink, short_control)) {
		std::cerr << "WIRES-X: the gateway's single-unit DX control was not observed\n";
		return 9;
	}
	std::cout << "WIRES-X: observed the gateway's single-unit DX control without accepting it as a reply\n";
	close(sink);
}
