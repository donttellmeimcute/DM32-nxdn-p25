#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 lyra XE1POC
"""Package the DM-32UV digital mode combinations and explicit experimental builds."""

import argparse
import itertools
import json
import os
from pathlib import Path
import subprocess

from build_current import EXPERIMENTAL_MODULES, SIGNAL_MODULES

MODES = ("p25", "nxdn", "ysf", "m17", "dstar")
PREBUILT = {frozenset(MODES), frozenset(MODES[:3]), frozenset()}
SWITCHES = {**{mode: mode.upper() for mode in MODES}, **EXPERIMENTAL_MODULES}
# Opt-in modes that need the flash M17 leaves: built only on the curated bases below, never combined freely
FLASH_OPT_IN = tuple(module for module in ("dpmr-tx", "pocsag") if module in EXPERIMENTAL_MODULES)
FLASH_OPT_IN_BASES = (("p25", "nxdn", "ysf"), ("p25", "nxdn", "ysf", "dstar"))


def mode_variants():
    for count in range(1, len(MODES)):
        for selected in itertools.combinations(MODES, count):
            modes = frozenset(selected)
            if modes in PREBUILT:
                continue
            if "dstar" in modes and "p25" not in modes:
                continue
            if "m17" in modes and modes.isdisjoint(MODES[:3]):
                continue
            yield "modes-" + "-".join(selected), modes | frozenset(SIGNAL_MODULES)


def experimental_variants():
    # Keep the named single-tool variants for existing custom installations.
    # Standard presets and digital-mode combinations already include both tools.
    modules = tuple(module for module in EXPERIMENTAL_MODULES if module != "satellite" and module not in FLASH_OPT_IN)
    yield "modes-p25-nxdn-ysf-satellite", frozenset((*MODES[:3], "satellite", *SIGNAL_MODULES))
    for modes in ((), MODES[:3], MODES):
        for count in range(1, len(modules) + 1):
            for extra in itertools.combinations(modules, count):
                selected = modes + extra
                yield "modes-" + "-".join(selected), frozenset(selected)
    # Multimode, and Full without M17, with each flash opt-in mode and with all of them (the two signal tools on)
    for base in FLASH_OPT_IN_BASES:
        for count in range(1, len(FLASH_OPT_IN) + 1):
            for extra in itertools.combinations(FLASH_OPT_IN, count):
                yield "modes-" + "-".join(base + extra), frozenset((*base, *extra, *SIGNAL_MODULES))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tree", type=Path, required=True, help="prepared firmware tree with the D-STAR patch")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--version", required=True)
    parser.add_argument("--git", required=True)
    parser.add_argument("--cross", required=True)
    parser.add_argument("--jobs", type=int, default=4)
    stable = dict(mode_variants())
    experimental = dict(experimental_variants())
    variants = {**stable, **experimental}
    parser.add_argument("--experimental", action="store_true", help="also build experimental RX tools for the three presets")
    parser.add_argument("--only", action="append", choices=tuple(variants), help="build a specific combination")
    args = parser.parse_args()
    tree = args.tree.resolve()
    output = args.out.resolve()
    commit_time = subprocess.check_output(["git", "show", "-s", "--format=%ct", args.git], cwd=tree, text=True).strip()
    for variant in args.only or (variants if args.experimental else stable):
        modes = variants[variant]
        config = ["# SPDX-License-Identifier: GPL-3.0-or-later", "# Copyright (c) 2026 lyra XE1POC"]
        config.extend(f"CONFIG_{name} ?= {'y' if mode in modes else 'n'}" for mode, name in SWITCHES.items())
        config.extend(("CONFIG_NET_HTTP ?= n", "CONFIG_SFR ?= n", "CONFIG_MDC1200 ?= y"))
        (tree / "config" / "variants" / f"{variant}.mk").write_text("\n".join(config) + "\n", encoding="utf-8")
        subprocess.run([
            "make", f"-j{args.jobs}", "BOARD=dm32", f"VARIANT={variant}", f"CROSS={args.cross}",
            "RFOUNDRY_PRESET=custom", f"GITVERSION={args.git[:8]}", "GITDIRTY=",
            f"RFOUNDRY_GIT_TIME={commit_time}", "all", "stack-check",
        ], cwd=tree, check=True)
        env = dict(os.environ, MAKEFLAGS=f"CROSS={args.cross}")
        subprocess.run([
            "python3", "tools/release.py", "--board", "dm32", "--variant", variant,
            "--version", args.version, "--git", args.git, "--out", str(output),
        ], cwd=tree, env=env, check=True)
        manifest_path = output / f"rfoundry-dm32-{variant}-{args.version}.json"
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
        enabled = set(manifest["features"].split(","))
        disabled = set(manifest["off"].split(","))
        actual = {mode for mode, name in SWITCHES.items() if name in enabled}
        missing_off = {name for mode, name in SWITCHES.items() if mode not in modes} - disabled
        if actual != modes or missing_off or not {"DMR", "FM", "APRS", "MDC1200", "RSSI_GRAPH"} <= enabled:
            raise SystemExit(f"{variant}: manifest does not match the requested mode configuration")


if __name__ == "__main__":
    main()
