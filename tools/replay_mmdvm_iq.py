#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Replay a recorded D-STAR or YSF RF capture through MMDVM or DM32 receivers."""

import argparse
from collections import Counter
from math import gcd
from pathlib import Path
import re
import subprocess
import tempfile

import numpy as np
from scipy import signal

from test_mmdvm_interop import REFERENCES, ROOT, build_receivers, reference


DISCRIMINATOR_RATE = 24000
DM32_FM_DEMOD_RATE = 48000
DM32_PCM_RATE = 8000


def read_filter(io_source, name):
    assignment = re.search(r"\b" + name + r"\[\]\s*=\s*\{([^}]+)\}", io_source.read_text())
    if assignment is None:
        raise SystemExit(f"MMDVM-IQ coefficient table missing: {name}")
    return np.array([int(value) for value in re.findall(r"-?\d+", assignment.group(1))]) / 32768.0


def discriminator(path, cutoff, invert, fir):
    with np.load(path) as capture:
        iq = capture["iq"]
        rate = int(capture["rate"])
        offset = int(capture["offset"])
    if iq.ndim != 1 or not np.iscomplexobj(iq) or not np.isfinite(iq).all() or len(iq) < rate:
        raise SystemExit("Expected at least a second of finite complex I/Q")
    demod_rate = DM32_FM_DEMOD_RATE if fir is None else DISCRIMINATOR_RATE
    if abs(offset) + cutoff >= rate / 2 or not 0 < cutoff < demod_rate / 2:
        raise SystemExit("The requested channel must fit inside the capture and discriminator bandwidth")
    mixed = iq * np.exp(-2j * np.pi * offset * np.arange(iq.size) / rate)
    common = gcd(rate, demod_rate)
    mixed = signal.resample_poly(mixed, demod_rate // common, rate // common)
    channel = signal.sosfilt(signal.butter(6, cutoff, fs=demod_rate, output="sos"), mixed)
    scale = demod_rate / (2 * np.pi) if fir is None else 4096.0 / np.pi
    phase = np.angle(channel[1:] * np.conj(channel[:-1])) * scale
    power = np.abs(channel[1:]) ** 2
    block = demod_rate // 50
    levels = power[: len(power) // block * block].reshape(-1, block).mean(axis=1)
    carrier = np.repeat(levels > np.percentile(levels, 90) / 10, block)
    if not carrier.any():
        raise SystemExit("No carrier available to estimate the discriminator offset")
    phase -= np.mean(phase[:len(carrier)][carrier])
    phase *= -1 if invert else 1
    if fir is None:
        # Feed an unshaped discriminator signal to the firmware's own receive filter.
        filtered = signal.resample_poly(phase * 1.5, 1, demod_rate // DM32_PCM_RATE)
    else:
        filtered = signal.lfilter(fir, (1,), phase)
    return np.clip(np.rint(filtered), -32768, 32767).astype("<i2")


def replay_dm32(capture, cutoff, invert, deviation, data_fr_output):
    host = ROOT / "build/current/tests/host"
    subprocess.run(["make", "-C", host, "airSoftmodemTest"], check=True)
    pcm = discriminator(capture, cutoff, invert, fir=None)
    with tempfile.TemporaryDirectory(prefix="dm32-ysf-iq-") as output:
        samples = Path(output) / "discriminator.s16le"
        pcm.tofile(samples)
        command = [host / "airSoftmodemTest", "--ysf-pcm", deviation, samples]
        if data_fr_output is not None:
            command.append(data_fr_output)
        subprocess.run(command, check=True, timeout=30)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("dstar", "ysf"))
    parser.add_argument("capture", type=Path, help="NPZ with iq, rate and offset fields from the Pluto IQ recorder")
    parser.add_argument("--references", type=Path, default=ROOT / "research/protocol")
    parser.add_argument("--invert", action="store_true", help="invert discriminator polarity to match the modem")
    parser.add_argument("--cutoff", type=int, default=7200, help="RF channel filter half-width, in Hz")
    parser.add_argument("--dm32", choices=("wide", "narrow"),
                        help="replay into the DM32 host receiver at 8 kHz instead of MMDVM")
    parser.add_argument("--data-fr-output", type=Path, metavar="NEW_FILE",
                        help="save Data FR with valid FICH as 120-byte frames (requires --dm32)")
    args = parser.parse_args()
    if args.dm32:
        if args.mode != "ysf":
            parser.error("--dm32 only supports YSF")
        replay_dm32(args.capture, args.cutoff, args.invert, args.dm32, args.data_fr_output)
        return
    if args.data_fr_output is not None:
        parser.error("--data-fr-output requires --dm32")
    sources = [reference(args.references.resolve() / name, *source) for name, source in REFERENCES.items()]
    filter_name = "GAUSSIAN_0_5_FILTER" if args.mode == "dstar" else "RRC_0_2_FILTER"
    fir = read_filter(sources[0] / "IO.cpp", filter_name)
    pcm = discriminator(args.capture, args.cutoff, args.invert, fir)
    with tempfile.TemporaryDirectory(prefix="dm32-mmdvm-iq-") as output:
        directory = Path(output)
        build_receivers(directory, *sources)
        samples = directory / "discriminator.pcm"
        pcm.tofile(samples)
        mode = "dstar" if args.mode == "dstar" else "dn"
        received = subprocess.check_output(
            [directory / "mmdvm-iq", mode, samples, "--pcm16"], text=True, timeout=30
        )
        frames = [line.split(maxsplit=1) for line in received.splitlines()]
        counts = Counter(frame[0] for frame in frames)
        if args.mode == "dstar":
            if counts["dstar-header"] == 0 or counts["dstar-voice"] == 0:
                raise SystemExit(f"No D-STAR call recovered: {dict(counts)}")
            print(f"D-STAR: {dict(counts)}")
        else:
            payloads = directory / "ysf.bin"
            payloads.write_bytes(b"".join(bytes.fromhex(data)[1:121] for kind, data in frames if kind == "ysf"))
            subprocess.run([directory / "mmdvm-host", "ysf-rf", payloads], check=True, timeout=30)


if __name__ == "__main__":
    main()
