// SPDX-License-Identifier: GPL-3.0-or-later
// Replay Data FR through MMDVMHost's modem and network entry points.
#include "Defines.h"
#include "YSFControl.h"
#include "YSFFICH.h"

#include <array>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <iostream>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

void Log(unsigned int, const char*, ...) {}
void WriteJSON(const std::string&, nlohmann::json&) {}
bool g_listenOnly = false;

constexpr size_t networkHeader = 35;
constexpr size_t networkFrame = networkHeader + YSF_FRAME_LENGTH_BYTES;
constexpr size_t modemHeader = 2;
constexpr size_t modemFrame = modemHeader + YSF_FRAME_LENGTH_BYTES;

static bool uplink(CYSFControl& control, int peer, std::istream& in, std::ostream& out)
{
	std::array<unsigned char, modemFrame> modem{};
	unsigned frames = 0;
	while (in.read(reinterpret_cast<char*>(modem.data() + modemHeader), YSF_FRAME_LENGTH_BYTES)) {
		modem[0] = TAG_DATA;
		modem[1] = YSF_SYNC_OK;
		control.writeModem(modem.data(), modem.size());
		control.clock(YSF_FRAME_TIME);
		std::array<char, 200> packet{};
		const auto n = recv(peer, packet.data(), packet.size(), MSG_DONTWAIT);
		// The host consumes duplicate RF headers without forwarding another packet.
		if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
			continue;
		if (n != networkFrame || std::memcmp(packet.data(), "YSFD", 4) != 0 ||
		    !out.write(packet.data(), n))
			return false;
		++frames;
	}
	return in.eof() && !in.gcount() && frames;
}

static bool downlink(CYSFNetwork& network, CYSFControl& control, int peer, std::istream& in, std::ostream& out,
		     bool narrow)
{
	// Learn the host's ephemeral port from its own network poll.
	network.clock(5000);
	sockaddr_in host{};
	socklen_t length = sizeof(host);
	std::array<char, 200> packet{};
	if (recvfrom(peer, packet.data(), packet.size(), 0, reinterpret_cast<sockaddr*>(&host), &length) != 14 ||
	    std::memcmp(packet.data(), "YSFP", 4) != 0)
		return false;

	unsigned frames = 0;
	while (in.read(packet.data(), networkFrame)) {
		if (std::memcmp(packet.data(), "YSFD", 4) != 0 ||
		    sendto(peer, packet.data(), networkFrame, 0, reinterpret_cast<sockaddr*>(&host), length) != networkFrame)
			return false;
		network.clock(YSF_FRAME_TIME);
		control.clock(YSF_FRAME_TIME);
		std::array<unsigned char, modemFrame> modem{};
		CYSFFICH fich;
		const bool end = (packet[networkHeader - 1] & 1) != 0;
		if (control.readModem(modem.data()) != modem.size() || modem[0] != (end ? TAG_EOT : TAG_DATA) ||
		    !fich.decode(modem.data() + modemHeader) || fich.getDT() != YSF_DT_DATA_FR_MODE ||
		    fich.getMR() != YSF_MR_BUSY || fich.getDev() != narrow || fich.getDGId() != 0 ||
		    !out.write(reinterpret_cast<const char*>(modem.data() + modemHeader), YSF_FRAME_LENGTH_BYTES))
			return false;
		++frames;
	}
	return in.eof() && !in.gcount() && frames;
}

int main(int argc, char** argv)
{
	if (argc != 4)
		return 2;
	const bool from_modem = std::strcmp(argv[1], "uplink") == 0;
	const bool narrow = std::strcmp(argv[1], "downlink-narrow") == 0;
	if (!from_modem && !narrow && std::strcmp(argv[1], "downlink"))
		return 2;
	const int peer = socket(AF_INET, SOCK_DGRAM, 0);
	sockaddr_in endpoint{};
	endpoint.sin_family = AF_INET;
	endpoint.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	socklen_t length = sizeof(endpoint);
	if (peer < 0 || bind(peer, reinterpret_cast<sockaddr*>(&endpoint), length) ||
	    getsockname(peer, reinterpret_cast<sockaddr*>(&endpoint), &length))
		return 2;
	timeval timeout{1, 0};
	if (setsockopt(peer, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)))
		return 2;

	CYSFNetwork network("127.0.0.1", 0, "127.0.0.1", ntohs(endpoint.sin_port), "N0TEST", false);
	if (!network.open())
		return 2;
	network.enable(true);
	CRSSIInterpolator rssi;
	CYSFControl control("N0TEST", false, &network, 10, true, narrow, false, &rssi);
	std::ifstream in(argv[2], std::ios::binary);
	std::ofstream out(argv[3], std::ios::binary);
	const bool ok = in && out && (from_modem ?
				    uplink(control, peer, in, out) : downlink(network, control, peer, in, out, narrow));
	network.close();
	close(peer);
	out.close();
	if (!ok || !out) {
		std::cerr << "MMDVMHost Data FR " << argv[1] << " replay failed for " << argv[2] << '\n';
		return 1;
	}
	return 0;
}
