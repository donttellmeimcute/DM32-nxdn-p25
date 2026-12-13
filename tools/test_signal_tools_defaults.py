#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 lyra XE1POC
"""Check the release entry points that previously omitted the two signal tools."""
import contextlib
import io
import unittest
from unittest.mock import patch

import build_current
import build_mode_presets


class SignalToolsDefaultsTest(unittest.TestCase):
    def command(self, *args):
        with patch("sys.argv", ["build_current.py", *args]), \
                patch.object(build_current, "check_monitor_cw"), \
                patch.object(build_current, "prepare"), \
                patch.object(build_current, "out", return_value="test"), \
                patch.object(build_current, "run") as run:
            build_current.main()
        return set(run.call_args.args)

    def test_standard_profiles_have_both_tools(self):
        for preset in ("full", "multimode", "dmr-fm"):
            with self.subTest(preset=preset):
                command = self.command("--variant", preset)
                self.assertIn("CONFIG_MONITOR_SCAN=y", command)
                self.assertIn("CONFIG_CW=y", command)
                self.assertIn("CONFIG_SATELLITE_TLE=n", command)

    def test_explicit_omission_is_independent(self):
        scan_only = self.command("--without", "cw")
        self.assertIn("CONFIG_MONITOR_SCAN=y", scan_only)
        self.assertIn("CONFIG_CW=n", scan_only)
        morse_only = self.command("--without", "monitor-scan")
        self.assertIn("CONFIG_MONITOR_SCAN=n", morse_only)
        self.assertIn("CONFIG_CW=y", morse_only)
        neither = self.command("--without", "cw", "--without", "monitor-scan")
        self.assertIn("CONFIG_MONITOR_SCAN=n", neither)
        self.assertIn("CONFIG_CW=n", neither)

    def test_legacy_explicit_enabling_is_accepted(self):
        command = self.command("--with", "monitor-scan", "--with", "cw")
        self.assertIn("CONFIG_MONITOR_SCAN=y", command)
        self.assertIn("CONFIG_CW=y", command)

    def test_conflicting_selection_is_rejected(self):
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as error:
            self.command("--with", "cw", "--without", "cw")
        self.assertEqual(error.exception.code, 2)

    def test_digital_combinations_include_tools(self):
        for name, enabled in build_mode_presets.mode_variants():
            with self.subTest(variant=name):
                self.assertTrue({"monitor-scan", "cw"} <= enabled)

    def test_named_single_tool_builds_still_match_their_names(self):
        variants = dict(build_mode_presets.experimental_variants())
        self.assertEqual(variants["modes-monitor-scan"], {"monitor-scan"})
        self.assertEqual(variants["modes-cw"], {"cw"})
        self.assertEqual(variants["modes-monitor-scan-cw"], {"monitor-scan", "cw"})
        self.assertTrue({"monitor-scan", "cw", "satellite"} <= variants["modes-p25-nxdn-ysf-satellite"])


    def test_flash_opt_in_modes_only_on_curated_bases(self):
        variants = dict(build_mode_presets.experimental_variants())
        for name, enabled in variants.items():
            extra = enabled & set(build_mode_presets.FLASH_OPT_IN)
            if not extra:
                continue
            with self.subTest(variant=name):
                self.assertNotIn("m17", enabled)
                self.assertIn(tuple(m for m in build_mode_presets.MODES if m in enabled), build_mode_presets.FLASH_OPT_IN_BASES)
                self.assertTrue({"monitor-scan", "cw"} <= enabled)
        count = len(build_mode_presets.FLASH_OPT_IN)
        self.assertEqual(sum(1 for e in variants.values() if e & set(build_mode_presets.FLASH_OPT_IN)),
                         len(build_mode_presets.FLASH_OPT_IN_BASES) * (2 ** count - 1))

    def test_flash_opt_in_turns_m17_off(self):
        for module in build_mode_presets.FLASH_OPT_IN:
            with self.subTest(module=module):
                self.assertIn("CONFIG_M17=n", self.command("--with", module))


if __name__ == "__main__":
    unittest.main()
