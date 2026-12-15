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

    def test_extensions_preserve_the_default_mode_selection(self):
        defaults = self.command()
        self.assertIn("LTO=1", defaults)
        self.assertNotIn("LTO=1", self.command("--variant", "dmr-fm"))
        self.assertIn("LTO=1", self.command("--lto"))
        for name, flag in (("p25-gps", "P25_GPS"), ("p25-alias", "P25_ALIAS"),
                           ("dstar-gps", "DSTAR_GPS"), ("ysf-gps", "YSF_GPS"),
                           ("m17-gps", "M17_GPS"), ("networks", "DMR_NETWORKS"),
                           ("repeaters", "REPEATER_LIST"), ("units", "UNITS")):
            with self.subTest(name=name):
                cmd = self.command("--extension", name)
                self.assertNotIn("CONFIG_" + flag + "=y", defaults)
                self.assertIn("CONFIG_" + flag + "=y", cmd)
                self.assertTrue({"CONFIG_M17=y", "CONFIG_DSTAR=y", "CONFIG_MONITOR_SCAN=y", "CONFIG_CW=y"} <= cmd)

    def test_conflicting_overlays_are_not_silently_skipped(self):
        for args in (("--extension", "p25-alias", "--extension", "networks"),
                     ("--extension", "m17-gps", "--without", "m17")):
            with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                self.command(*args)

    def test_dstar_serial_is_opt_in_and_requires_dstar(self):
        self.assertNotIn("CONFIG_DSTAR_SERIAL=y", self.command())
        cmd = self.command("--dstar-serial")
        self.assertTrue({"CONFIG_DSTAR=y", "CONFIG_DSTAR_SERIAL=y"} <= cmd)
        for args in (("--no-dstar",), ("--variant", "dmr-fm"), ("--with", "satellite")):
            with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                self.command("--dstar-serial", *args)

    def test_standard_profiles_have_both_tools(self):
        for preset in ("full", "multimode", "dmr-fm"):
            with self.subTest(preset=preset):
                command = self.command("--variant", preset)
                self.assertIn("CONFIG_MONITOR_SCAN=y", command)
                self.assertIn("CONFIG_CW=y", command)
                self.assertIn("CONFIG_SATELLITE_TLE=" + ("y" if preset == "full" else "n"), command)

    def test_full_tle_keeps_voice_modes_and_the_dedicated_preset(self):
        full = self.command()
        self.assertTrue({"CONFIG_SATELLITE_TLE=y", "CONFIG_M17=y", "CONFIG_DSTAR=y", "LTO=1"} <= full)
        self.assertIn("CONFIG_SATELLITE_TLE=n", self.command("--p25-phase2"))
        self.assertIn("CONFIG_SATELLITE_TLE=n", self.command("--without", "satellite"))
        lean = self.command("--with", "satellite")
        self.assertTrue({"CONFIG_SATELLITE_TLE=y", "CONFIG_M17=n", "CONFIG_DSTAR=n"} <= lean)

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

    def test_language_catalogs_can_be_built_in(self):
        command = self.command("--lang", "zh")
        self.assertIn("CONFIG_LANG_ZH=y", command)
        for language in ("es", "it", "fr"):
            command = self.command("--lang", language)
            self.assertIn(f"CONFIG_LANG_{language.upper()}=y", command)

    def test_language_option_accepts_several_codes(self):
        for args in (("--lang", "zh,fr"), ("--lang", "zh", "fr"), ("--lang", "zh", "--lang", "fr")):
            with self.subTest(args=args):
                command = self.command(*args)
                self.assertIn("CONFIG_LANG_ZH=y", command)
                self.assertIn("CONFIG_LANG_FR=y", command)
                self.assertIn("CONFIG_LANG_ES=n", command)
                self.assertIn("CONFIG_LANG_IT=n", command)
        command = self.command("--lang", "en,zh")
        self.assertIn("CONFIG_LANG_ZH=y", command)

    def test_english_only_selection_builds_no_other_catalog(self):
        command = self.command("--lang", "en")
        for language in ("es", "it", "fr", "zh"):
            self.assertIn(f"CONFIG_LANG_{language.upper()}=n", command)

    def test_language_selection_keeps_english_as_the_start_language(self):
        command = self.command("--lang", "zh", "fr")
        self.assertFalse([arg for arg in command if arg.startswith("CONFIG_LANG_DEFAULT_")])

    def test_default_language_can_be_selected(self):
        command = self.command("--default-lang", "zh")
        self.assertIn("CONFIG_LANG_ZH=y", command)
        self.assertIn("CONFIG_LANG_DEFAULT_ZH=y", command)
        for language in ("es", "it", "fr"):
            self.assertIn(f"CONFIG_LANG_DEFAULT_{language.upper()}=n", command)

    def test_default_language_catalog_is_built_with_a_selection(self):
        command = self.command("--lang", "fr", "--default-lang", "zh")
        self.assertIn("CONFIG_LANG_FR=y", command)
        self.assertIn("CONFIG_LANG_ZH=y", command)
        self.assertIn("CONFIG_LANG_ES=n", command)
        self.assertIn("CONFIG_LANG_DEFAULT_ZH=y", command)

    def test_explicit_english_default_leaves_every_other_start_language_off(self):
        command = self.command("--default-lang", "en")
        for language in ("es", "it", "fr", "zh"):
            self.assertIn(f"CONFIG_LANG_DEFAULT_{language.upper()}=n", command)

    def test_unknown_language_is_rejected(self):
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as error:
            self.command("--lang", "de")
        self.assertEqual(error.exception.code, 2)

    def test_language_options_are_opt_in(self):
        command = self.command()
        self.assertFalse([arg for arg in command if arg.startswith("CONFIG_LANG")])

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


if __name__ == "__main__":
    unittest.main()
