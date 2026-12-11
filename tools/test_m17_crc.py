#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare the assembled DM32 m17_crc with M17 Project v0.1.0 fixtures."""

import argparse
import ctypes
import json
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

VECTOR_COUNT = 25


def run(tree: Path, suite: Path, compiler: list[str]) -> int:
    core = tree / "core"
    vector_dir = suite / "vectors/crc16"
    files = sorted(vector_dir.glob("*.json"))
    if len(files) != VECTOR_COUNT:
        raise ValueError(f"Expected {VECTOR_COUNT} CRC vectors from v0.1.0 in {vector_dir}; found {len(files)}")
    with tempfile.TemporaryDirectory(prefix="dm32-m17-crc-") as tmp:
        library_path = Path(tmp) / "m17.so"
        subprocess.run(
            [*compiler, "-std=gnu99", "-O2", "-shared", "-fPIC", "-Wl,--no-undefined",
             "-I", str(core), "-I", str(tree / "hal"),
             str(core / "m17/m17_frame.c"), str(core / "fec/conv.c"),
             str(core / "fec/golay.c"), "-o", str(library_path)],
            check=True,
        )
        library = ctypes.CDLL(str(library_path))
        crc = library.m17_crc
        crc.argtypes = (ctypes.c_char_p, ctypes.c_size_t)
        crc.restype = ctypes.c_uint16
        passed = failed = 0
        ids: set[str] = set()
        for file in files:
            vector = json.loads(file.read_text(encoding="utf-8"))
            identity = vector["id"]
            if (vector["op"], vector["mode"], vector["spec_version"]) != ("crc16", "encode", "2.2.0"):
                raise ValueError(f"{identity}: unexpected vector type or M17 spec revision")
            if identity in ids:
                raise ValueError(f"Duplicate vector ID: {identity}")
            ids.add(identity)
            source = vector["inputs"]["data"]
            expected = vector["expected"]["crc"]
            data = bytes.fromhex(source["hex"])
            want = bytes.fromhex(expected["hex"])
            if source["bits"] != len(data) * 8 or expected["bits"] != 16 or len(want) != 2:
                raise ValueError(f"{identity}: unexpected input or CRC width")
            got = crc(data, len(data)).to_bytes(2, "big")
            if got == want:
                passed += 1
                print(f"PASS {identity}: {got.hex()}")
            else:
                failed += 1
                print(f"FAIL {identity}: expected {want.hex()}, got {got.hex()}")
    print(f"M17 CRC-16: {passed}/{VECTOR_COUNT} passed; {failed} failed; 0 skipped.")
    return int(failed != 0)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tree", type=Path, required=True, help="prepared DM32 source tree")
    parser.add_argument("--suite", type=Path, required=True, help="m17-conformance v0.1.0 checkout")
    parser.add_argument("--cc", default=os.environ.get("CC", "cc"), help="Linux host C compiler (default: CC or cc)")
    args = parser.parse_args()
    try:
        compiler = shlex.split(args.cc)
        if not compiler:
            raise ValueError("Host compiler command cannot be empty")
        return run(args.tree.resolve(), args.suite.resolve(), compiler)
    except (KeyError, OSError, TypeError, ValueError, subprocess.CalledProcessError) as exc:
        parser.exit(1, f"M17 CRC test error: {exc}\n")


if __name__ == "__main__":
    raise SystemExit(main())
