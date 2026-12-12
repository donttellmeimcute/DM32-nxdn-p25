# M17 CRC-16 conformance test

This Linux host test runs the DM32 firmware's own `m17_crc` against the 25
CRC-16 vectors in the M17 Project's
[v0.1.0 suite](https://github.com/M17-Project/m17-conformance/releases/tag/v0.1.0)
for M17 2.2.0. It covers the CRC calculation only, not callsign handling,
framing, Codec 2, or physical radio operation.

Run from the firmware repository root with Python 3.9+, Git and a native C
compiler. The two scratch directories are separate from your firmware checkout.
The preparation step fetches the pinned RadioFoundry sources and applies the
firmware patches; it does not build a radio image or require a C-SKY toolchain.

```sh
scratch=$(mktemp -d)
git clone --depth 1 --branch v0.1.0 https://github.com/M17-Project/m17-conformance.git "$scratch/suite"
test "$(git -C "$scratch/suite" rev-parse HEAD)" = f11283bd39659b4ece88326433342f73cad302b8 || exit 1
python3 -c 'from pathlib import Path; import sys; from tools.build_current import prepare; prepare(Path(sys.argv[1]), dstar=True)' "$scratch/assembled"
python3 tools/test_m17_crc.py --tree "$scratch/assembled" --suite "$scratch/suite"
```

The runner compares the fixture JSON directly with the CRC from the assembled
C source. It exits nonzero on a mismatch, an incomplete vector set, or an
invalid fixture. No Go toolchain, RF hardware, or proprietary codec is needed.

Thanks to **Jim Ancona (N1ADJ)** and the **M17 Project** for the conformance
suite, and to Jim for proposing its integration in
[DM32 issue #373](https://github.com/donttellmeimcute/DM32-nxdn-p25/issues/373).
The vectors are CC0 and are fetched separately, not bundled with the firmware.
