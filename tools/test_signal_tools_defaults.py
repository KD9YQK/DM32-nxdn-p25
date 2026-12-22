#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 lyra XE1POC
"""Check the release entry points that previously omitted the two signal tools."""
import contextlib
import io
from pathlib import Path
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

    def test_signal_tools_is_a_separate_dm32_image(self):
        for args in ((), ("--p25-phase2",), ("--tetra",), ("--tetra", "--tetra-board", "dm1801pro"),
                     ("--modem-free",), ("--signal-tools", "--with", "satellite")):
            signal = "--modem-free" in args or "--signal-tools" in args
            tetra = "--tetra" in args
            with self.subTest(args=args), patch("sys.argv", ["build_current.py", *args]), \
                    patch.object(build_current, "check_monitor_cw"), patch.object(build_current, "prepare") as prepare, \
                    patch.object(build_current, "out", side_effect=["12345678", "123", "DMR=y"] if signal
                                 else ["12345678", "123"]) as out, \
                    patch.object(build_current, "run") as run, patch.object(Path, "write_text") as write:
                build_current.main()
                calls = [c.args for c in run.call_args_list]
                cmd = calls[-1]
                self.assertEqual(cmd[0], "make")
                self.assertEqual("CONFIG_TETRA=y" in cmd, tetra)
                self.assertEqual("CONFIG_HOTSPOT=n" in cmd, signal)
                self.assertEqual("CONFIG_NET_PPP=n" in cmd, signal or tetra)
                self.assertEqual("CONFIG_DMR_IP_GATEWAY=n" in cmd, signal or tetra)
                self.assertEqual("GITVERSION=12345678-sig" in cmd, signal)
                self.assertEqual("GITVERSION=12345678-tetra" in cmd, tetra)
                self.assertEqual(any("integrate_signal_tools.py" in str(c) for c in calls), signal)
                self.assertEqual(any("signal-tools-imet.patch" in str(c) for c in calls), signal)
                self.assertEqual(any("tetra-channels.patch" in str(c) for c in calls), tetra)
                if signal:
                    self.assertEqual(prepare.call_args.args[0].name, "current-modem-free")
                    self.assertTrue({"CONFIG_M17=y", "CONFIG_DSTAR=y", "CONFIG_SATELLITE_TLE=y",
                                     "CONFIG_CW=y", "CONFIG_MONITOR_SCAN=y", "RFOUNDRY_PRESET=custom"} <= set(cmd))
                    self.assertEqual(out.call_args.args, ("make", "-s", *cmd[2:-2], "print-config"))
                    write.assert_called_once_with("DMR=y\n")
                else:
                    write.assert_not_called()

    def test_signal_tools_refuses_other_profiles_before_tree_reset(self):
        cases = [("--tetra",), ("--tetra", "--tetra-board", "dm1801pro"), ("--p25-phase2",),
                 ("--extended-fm",), ("--extended-tx",), ("--bench-tx-1p25m",), ("--dstar-tx-gmsk",),
                 ("--extension", "saver"), ("--without", "cw"), ("--no-dstar",), ("--no-m17",),
                 ("--no-mdc1200",), ("--variant", "multimode")]
        cases.extend(("--tree", str(build_current.ROOT / "build" / name))
                     for name in ("tetra", "tetra-dm1801pro", "current", "p25-phase2"))
        for args in cases:
            with self.subTest(args=args), patch("sys.argv", ["build_current.py", "--signal-tools", *args]), \
                    patch.object(build_current, "prepare") as prepare, patch.object(build_current, "run") as run, \
                    contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as result:
                build_current.main()
            self.assertEqual(result.exception.code, 2)
            prepare.assert_not_called()
            run.assert_not_called()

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
