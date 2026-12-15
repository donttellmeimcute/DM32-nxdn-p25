#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Replay DM-32 TX captures through MMDVM-IQ and MMDVM-Host."""
import argparse
from collections import Counter
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
HARNESS = ROOT / "tests/mmdvm"
REFERENCES = {
    "MMDVM-IQ": ("https://github.com/g4klx/MMDVM-IQ.git", "eb7e5ae084e55047dba5f7191c07ddbea49230f9"),
    "MMDVM-M17": ("https://github.com/M17-Project/MMDVM.git", "e7ea81f85bc90cba8734d5ffba8f795b83beb1f7"),
    "MMDVMHost": ("https://github.com/g4klx/MMDVMHost.git", "6ffa6d354a2c185316201c27c831c766a25a5653"),
}
YSFCLIENTS = ("https://github.com/g4klx/YSFClients.git", "b709e418f21000ebbad0b9599ff0158a7b216137")
CAPTURE_TESTS = ("radioCoreTestAirInterop", "radioCoreTestM17", "radioCoreTestDstar")
MODES = ("dmr", "p25", "nxdn48", "nxdn96", "vd1", "dn", "vw", "m17", "dstar")
P25_SYNC = bytes.fromhex("5575f5ff77ff")
PAYLOAD_SIZE = {
    "dmr": 33,
    "p25-header": 99,
    "p25-ldu": 216,
    "nxdn": 48,
    "ysf": 120,
    "m17-link": 48,
    "m17-voice": 48,
}


def reference(directory, url, commit):
    git = ["git", "-C", directory]
    if not (directory / ".git").is_dir():
        directory.mkdir(parents=True, exist_ok=True)
        subprocess.run([*git, "init", "-q"], check=True)
        subprocess.run([*git, "fetch", "-q", "--depth", "1", url, commit], check=True)
        subprocess.run([*git, "checkout", "-q", "--detach", "FETCH_HEAD"], check=True)
    head = subprocess.check_output([*git, "rev-parse", "HEAD"], text=True).strip()
    dirty = subprocess.check_output([*git, "status", "--porcelain"], text=True)
    if head != commit or dirty:
        raise SystemExit(f"{directory}: expected a clean checkout at {commit}")
    return directory


def build_receivers(directory, iq, m17, host):
    cxx = ["c++", "-std=c++17", "-O2"]
    replay = [*cxx, "-include", HARNESS / "receiver_io.h", "-I", HARNESS, HARNESS / "replay.cc"]
    subprocess.run([
        *replay, "-I", iq, *(iq / f"{name}.cpp" for name in
                             ("DMRDMORX", "DMRSlotType", "DStarRX", "NXDNRX", "P25RX", "YSFRX", "Utils")),
        "-o", directory / "mmdvm-iq",
    ], check=True)
    subprocess.run([
        *replay, "-DTEST_M17", "-I", m17, m17 / "M17RX.cpp", m17 / "Utils.cpp",
        "-o", directory / "mmdvm-m17",
    ], check=True)
    subprocess.run([
        *cxx, "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections", "-I", host,
        HARNESS / "inspect.cc", *(host / f"{name}.cpp" for name in
                                  ("BPTC19696", "DMRFullLC", "DMRLC", "RS129", "Hamming", "YSFFICH",
                                   "YSFConvolution", "CRC", "Golay24128", "Utils", "P25Data", "P25NID",
                                   "P25Trellis", "P25Utils", "RS634717", "BCH")),
        "-o", directory / "mmdvm-host",
    ], check=True)
    subprocess.run([
        *cxx, "-I", host, *(host / f"{name}.cpp" for name in
                            ("NXDNLICH", "NXDNSACCH", "NXDNFACCH1", "NXDNConvolution", "NXDNCRC", "NXDNLayer3")),
        ROOT / "tests/nxdn/stubs/utils_count.cc", ROOT / "tests/nxdn/test_nxdn_current_mmdvm.cc",
        "-o", directory / "mmdvm-host-nxdn",
    ], check=True)
    subprocess.run([
        *cxx, "-I", host, HARNESS / "ysf_host.cc", *(host / f"{name}.cpp" for name in
            ("YSFControl", "YSFNetwork", "YSFFICH", "YSFPayload", "YSFConvolution",
             "CRC", "Golay24128", "Hamming", "AMBEFEC", "Utils", "Sync", "StopWatch",
             "Timer", "UDPSocket", "RSSIInterpolator")),
        "-o", directory / "mmdvm-host-ysf",
    ], check=True)


def check_wiresx(directory, tree, gateway, discovery_captures):
    core = tree / "core"
    objects = []
    for name in ("ysf_frame", "ysf_wiresx"):
        obj = directory / f"{name}.o"
        subprocess.run(["cc", "-std=c11", "-O2", "-I", core, "-c", core / "ysf" / f"{name}.c",
                        "-o", obj], check=True)
        objects.append(obj)
    binary = directory / "wiresx-loopback"
    sources = ("WiresX", "YSFFICH", "YSFPayload", "YSFConvolution", "CRC", "Golay24128", "Utils",
               "Sync", "YSFNetwork", "YSFReflectors", "StopWatch", "Timer", "UDPSocket")
    subprocess.run([
        "c++", "-std=c++17", "-O2", "-pthread", "-I", gateway, "-I", core,
        HARNESS / "wiresx.cc", *objects, *(gateway / f"{name}.cpp" for name in sources),
        "-o", binary,
    ], check=True)
    subprocess.run([binary, directory, *discovery_captures], check=True, timeout=30)


def check_wiresx_downlink(directory, modem, deviation):
    """Feed the gateway's replies through MMDVMHost and into the firmware RX modem."""
    replay_dir = directory / deviation
    replay_dir.mkdir()
    host_mode = "downlink-narrow" if deviation == "narrow" else "downlink"
    pcm_mode = "--ysf-frame-pcm-narrow" if deviation == "narrow" else "--ysf-frame-pcm"

    def replay(frames, capture=None):
        pcm = frames.with_suffix(".s16le")
        subprocess.run([modem, pcm_mode, frames, pcm], check=True, timeout=30)
        command = [modem, "--ysf-pcm", deviation, pcm]
        if capture is not None:
            command.append(capture)
        return subprocess.check_output(command, text=True, timeout=30)

    def expect_checked(output, expected_header, expected_length):
        prefix = "WIRES-X checked: DG-ID 00 bytes="
        lines = [line for line in output.splitlines() if line.startswith("WIRES-X checked:")]
        if len(lines) != 1 or not lines[0].startswith(prefix):
            raise SystemExit(f"WIRES-X: expected one checked DG-ID 00 message\n{output}")
        payload = bytes.fromhex(lines[0][len(prefix):])
        if (len(payload) != expected_length or payload[1:5] != bytes.fromhex(expected_header)
                or payload[-2] != 3 or sum(payload[:-1]) % 256 != payload[-1]):
            raise SystemExit(f"WIRES-X: checked message disagrees with the gateway fixture\n{output}")

    control = replay_dir / "wiresx-short-control.ysf"
    subprocess.run([directory / "mmdvm-host-ysf", host_mode, directory / "wiresx-short-control.ysfd",
                    control], check=True, timeout=30)
    control_log = replay(control)
    expect_checked(control_log, "5d715f20", 17)
    if "WIRES-X RX:" in control_log:
        raise SystemExit(f"WIRES-X: short control was recognized as a reply\n{control_log}")

    def expect_reply(frames, command, status, room):
        output = replay(frames)
        replies = [line for line in output.splitlines() if line.startswith("WIRES-X RX:")]
        expected = f"WIRES-X RX: command {command} status {status} node 43683 room {room:05}"
        if replies != [expected]:
            raise SystemExit(f"{frames.name}: expected {expected}\n{output}")
        expect_checked(output, "5d515f26" if command == 1 else "5d415f26", 129 if command == 1 else 91)

    for request, command, status, room in ((1, 1, 2, 0), (2, 2, 3, 12345), (3, 2, 2, 0)):
        packets = directory / f"wiresx-reply-{request}.ysfd"
        frames = replay_dir / f"wiresx-reply-{request}.ysf"
        subprocess.run([directory / "mmdvm-host-ysf", host_mode, packets, frames], check=True, timeout=30)
        expect_reply(frames, command, status, room)

    frame_size = PAYLOAD_SIZE["ysf"]
    dx = replay_dir / "wiresx-reply-1.ysf"
    reply = dx.read_bytes()
    no_header = replay_dir / "wiresx-reply-no-header.ysf"
    no_header.write_bytes(reply[frame_size:])
    expect_reply(no_header, 1, 2, 0)

    # The gateway emits a header, FN0 and then FN1. Leave the sync and FICH
    # untouched and destroy only the five coded DCH2 segments at FN1.
    bad_reply = bytearray(reply)
    second_dch = 2 * frame_size + 5 + 25 + 9
    for offset in range(second_dch, second_dch + 5 * 18, 18):
        bad_reply[offset:offset + 9] = bytes(9)
    damaged = replay_dir / "wiresx-reply-bad-dch2.ysf"
    damaged.write_bytes(bad_reply)
    capture = replay_dir / "wiresx-reply-observed.ysf"
    output = replay(damaged, capture)
    if ("WIRES-X RX:" in output or "WIRES-X checked:" in output
            or not any(line.endswith("DCH rejects=1") for line in output.splitlines())):
        raise SystemExit(f"WIRES-X: RX accepted a damaged DX payload or missed the DCH failure\n{output}")
    observed = [line for line in output.splitlines() if line.startswith("Data FR:")]
    if not any("FN/FT 1/4" in line and line.endswith("DCH2=invalid") for line in observed):
        raise SystemExit(f"WIRES-X: observation missed the damaged payload frame\n{output}")
    if capture.stat().st_size != len(observed) * frame_size:
        raise SystemExit("WIRES-X: saved Data FR frames do not match the observation log")
    print(f"WIRES-X {deviation} downlink: 8 kHz modem recovered DX, link, unlink and headerless DX through MMDVMHost, rejected bad DCH2")


def receive_wiresx_discovery(directory):
    """Replay the open-node Find node TX captured from the normal radio request."""
    capture = (directory / "wiresx-dx.bin").read_bytes()
    # Start within the repeated headers after missing the 200 ms preamble.
    # A decoder with no missed symbols uses the same path for comparison.
    packet_files = []
    for name, start_ms in (("full", 0), ("late", 450)):
        dibits_path = directory / f"wiresx-dx-{name}.dibits"
        symbols = capture[4800 * start_ms // 1000:]
        dibits_path.write_bytes(symbols)
        output = subprocess.check_output([directory / "mmdvm-iq", "dn", dibits_path], text=True, timeout=30)
        _, frames = check_frames("WIRES-X DX", symbols, output)
        frames_file = directory / f"wiresx-dx-{name}.received"
        frames_file.write_bytes(b"".join(data for _, data in frames))
        packets = frames_file.with_suffix(".ysfd")
        subprocess.run([directory / "mmdvm-host-ysf", "uplink", frames_file, packets], check=True, timeout=30)
        packet_files.append(packets)
    return packet_files


def dibits(payload):
    return bytes((byte >> shift) & 3 for byte in payload for shift in (6, 4, 2, 0))


def check_frames(mode, capture, output):
    """Validate the serial frame sequence against the actual transmitted payload."""
    counts = Counter()
    matched = []
    cursor = 0
    for line in output.splitlines():
        kind, _, hex_data = line.partition(" ")
        frame = bytes.fromhex(hex_data)
        counts[kind] += 1
        if kind == "dstar-header":
            expected = b"\0\0\0DIRECT  DIRECT  CQCQCQ  XE1ABC      "
            if len(frame) < 41 or frame[:39] != expected:
                raise SystemExit("D-STAR: MMDVM decoded an incorrect DV header")
            continue
        if kind in ("dstar-end", "m17-end"):
            continue
        if kind == "dstar-voice":
            if len(frame) < 12:
                raise SystemExit("D-STAR: MMDVM returned a truncated DV frame")
            payload = frame[:12]
            symbols = bytes(1 if (byte >> bit) & 1 else 3 for byte in payload for bit in range(8))
        else:
            length = PAYLOAD_SIZE[kind]
            payload = frame[1:1 + length]
            if len(payload) != length:
                raise SystemExit(f"{mode}: truncated {kind} from MMDVM")
            if kind == "p25-ldu" and (payload[:6] != P25_SYNC or payload[7] & 0x0F not in (5, 10)):
                if counts["p25-ldu"] > 1:
                    raise SystemExit("P25: MMDVM lost LDU alignment after acquiring the call")
                del counts["p25-ldu"]
                counts["p25-acquiring"] += 1
                continue
            symbols = dibits(payload)

        # These ring-buffer receivers can forward a stale final dibit: the
        # readout is scheduled one sample before that position is overwritten.
        window = symbols if kind in ("dstar-voice", "p25-header") else symbols[:-1]
        start = capture.find(window, cursor)
        if start < 0 or start + len(symbols) > len(capture):
            raise SystemExit(f"{mode}: MMDVM {kind} {counts[kind]} differs from the TX capture")
        cursor = start + len(symbols)
        matched.append((kind, frame[:1 + len(payload)] if kind == "dmr" else payload))
    return counts, matched


def check_dstar_slow_headers(frames, opening):
    """Reassemble late-entry headers using only the independent receiver's DV output."""
    stream = [payload[9:12] for _, payload in frames]
    sync = bytes.fromhex("552d16")
    mask = bytes.fromhex("704f93")
    checked = 0
    for i, field in enumerate(stream):
        if field != sync or i + 20 >= len(stream):
            continue
        fields = stream[i + 1:i + 21]
        data = bytes(b ^ mask[j] for field in fields for j, b in enumerate(field))
        header = bytearray()
        for pos in range(0, 54, 6):
            length = 1 if pos == 48 else 5
            if data[pos] != 0x50 + length:
                raise SystemExit("D-STAR: invalid slow-data header fragment")
            header.extend(data[pos + 1:pos + length + 1])
        if header != opening or data[54:] != b"\x66" * 6:
            raise SystemExit("D-STAR: repeated header/PFCS differs from the decoded opening")
        checked += 1
    if checked < 2:
        raise SystemExit("D-STAR: expected two complete late-entry headers")


def validate(mode, directory):
    capture = directory / f"{mode}.bin"
    receiver = directory / ("mmdvm-m17" if mode == "m17" else "mmdvm-iq")
    output = subprocess.check_output([receiver, mode, capture], text=True, timeout=30)
    counts, frames = check_frames(mode, capture.read_bytes(), output)
    payloads = directory / f"{mode}.received"
    if mode == "dstar":
        if counts["dstar-header"] != 1 or counts["dstar-end"] != 1 or counts["dstar-voice"] < 10:
            raise SystemExit("D-STAR: missing header, voice or end-of-transmission")
        opening = next(bytes.fromhex(line.split()[1]) for line in output.splitlines() if line.startswith("dstar-header "))
        check_dstar_slow_headers(frames, opening[:41])
        # A simplex receiver starts demodulating after the transmitter is already keyed.
        # Start a fresh decoder without the first 100 ms of queued symbols.
        late = directory / "dstar-delayed.bin"
        late.write_bytes(capture.read_bytes()[4800 * 100 // 1000:])
        result = subprocess.check_output([receiver, mode, late], text=True, timeout=30)
        delayed_headers = [bytes.fromhex(line.split()[1]) for line in result.splitlines()
                           if line.startswith("dstar-header ")]
        if delayed_headers != [opening]:
            raise SystemExit("D-STAR: delayed simplex acquisition lost the opening RF header")
    elif mode == "m17":
        if counts["m17-link"] != 1 or counts["m17-end"] != 1 or counts["m17-voice"] < 10:
            raise SystemExit("M17: missing link setup, voice or end-of-transmission")
        # Wake the receiver partway through the preamble. It must receive the same opening and all subsequent frames.
        delayed = directory / "m17-delayed.bin"
        trimmed = capture.read_bytes()[4800 * 150 // 1000:]
        delayed.write_bytes(trimmed)
        replay = subprocess.check_output([receiver, mode, delayed], text=True, timeout=30)
        late_counts, late_frames = check_frames(mode, trimmed, replay)
        if late_counts != counts or late_frames != frames:
            raise SystemExit("M17: delayed acquisition lost the opening header or voice")
    elif mode.startswith("nxdn"):
        # MMDVM-IQ uses a 2400-symbol/s NXDN receive clock. Feed the NXDN96
        # frame capture at that clock to verify the protocol, including LICH
        # and FACCH. NXDN96 demodulation at its native rate is outside this test.
        payloads.write_bytes(bytes(10) + b"".join(dibits(data) for _, data in frames))
        command = [directory / "mmdvm-host-nxdn", mode, payloads]
        if mode == "nxdn48":
            command.append(directory / "nxdn48-echo.bin")
        subprocess.run(command, check=True, timeout=30)
    else:
        if mode == "p25" and counts["p25-header"] < 1:
            raise SystemExit("P25: MMDVM did not decode the header")
        payloads.write_bytes(b"".join(data for kind, data in frames if kind != "p25-header"))
        subprocess.run([directory / "mmdvm-host", mode, payloads], check=True, timeout=30)
    if mode == "nxdn96":
        print(f"{mode}: {dict(counts)} at the MMDVM NXDN48 symbol clock", flush=True)
    else:
        print(f"{mode}: MMDVM receive results {dict(counts)}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tree", type=Path, default=ROOT / "build/current")
    parser.add_argument("--references", type=Path, default=ROOT / "research/protocol")
    args = parser.parse_args()
    refs = args.references.resolve()
    sources = [reference(refs / name, *source) for name, source in REFERENCES.items()]
    gateway = reference(refs / "YSFClients", *YSFCLIENTS) / "YSFGateway"
    host = args.tree.resolve() / "tests/host"
    subprocess.run(["make", "-C", host, *CAPTURE_TESTS, "nxdnEngineTest", "airSoftmodemTest"], check=True)
    with tempfile.TemporaryDirectory(prefix="dm32-mmdvm-") as output:
        directory = Path(output)
        build_receivers(directory, *sources)
        for test in CAPTURE_TESTS:
            subprocess.run([host / test, directory], cwd=host, check=True, timeout=90)
        discovery_captures = receive_wiresx_discovery(directory)
        check_wiresx(directory, args.tree.resolve(), gateway, discovery_captures)
        for deviation in ("wide", "narrow"):
            check_wiresx_downlink(directory, host / "airSoftmodemTest", deviation)
        for mode in MODES:
            validate(mode, directory)
        subprocess.run([host / "nxdnEngineTest", directory / "nxdn48-echo.bin"], cwd=host, check=True, timeout=30)


if __name__ == "__main__":
    main()
