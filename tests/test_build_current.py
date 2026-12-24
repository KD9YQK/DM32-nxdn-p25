import importlib.util
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch


spec = importlib.util.spec_from_file_location('build_current', Path(__file__).parents[1] / 'tools/build_current.py')
build_current = importlib.util.module_from_spec(spec)
spec.loader.exec_module(build_current)


class BuildTreeGuards(unittest.TestCase):
    def test_packet_kiss_overlay_is_applied_once_before_build(self):
        with patch('sys.argv', ['build_current.py']), \
                patch.object(build_current, 'check_monitor_cw'), \
                patch.object(build_current, 'prepare'), \
                patch.object(build_current, 'out', side_effect=['f4efc177', '1796523680']), \
                patch.object(build_current, 'run') as run:
            build_current.main()
            calls = run.call_args_list
            applied = [c.args[-1].name for c in calls if c.args[:3] == ('git', 'apply', '--binary')]
            self.assertEqual(applied.count('packet-kiss.patch'), 1)
            self.assertLess(applied.index('lossless-ui-decode.patch'), applied.index('packet-kiss.patch'))
            overlay = next(i for i, c in enumerate(calls) if c.args[-1] == build_current.PATCH_DIR / 'packet-kiss.patch')
            build = next(i for i, c in enumerate(calls) if c.args[0] == 'make')
            self.assertLess(overlay, build)

    def test_high_band_gain_default_and_opt_out(self):
        cases = (([], True), (['--weak-uhf-rx'], True), (['--no-weak-uhf-rx'], False))
        for options, enabled in cases:
            args = ['build_current.py', *options]
            with self.subTest(options=options), patch('sys.argv', args), \
                    patch.object(build_current, 'check_monitor_cw'), \
                    patch.object(build_current, 'prepare'), \
                    patch.object(build_current, 'out', side_effect=['eeb1b0ef', '1796523680']), \
                    patch.object(build_current, 'run') as run:
                build_current.main()
                applied = [call.args[-1] for call in run.call_args_list
                           if call.args[:3] == ('git', 'apply', '--binary')]
                self.assertEqual(applied.count(build_current.PATCH_DIR / 'weak-uhf-rx.patch'), int(enabled))

    def test_phase2_tracking_requires_phase2_and_follows_simulcast(self):
        for options in ([], ['--p25-phase2'], ['--extended-fm']):
            with self.subTest(options=options), patch('sys.argv', ['build_current.py', *options]), \
                    patch.object(build_current, 'check_monitor_cw'), \
                    patch.object(build_current, 'prepare'), \
                    patch.object(build_current, 'out', side_effect=['eeb1b0ef', '1796523680']), \
                    patch.object(build_current, 'run') as run:
                build_current.main()
                applied = [call.args[-1].name for call in run.call_args_list
                           if call.args[:3] == ('git', 'apply', '--binary')]
                self.assertEqual(applied.count('capacity-plus.patch'), 1)
                self.assertEqual(applied.count('air-grid-dtmf.patch'), 1)
                self.assertEqual(applied.count('easy-controls.patch'), 1)
                self.assertEqual(applied.count('registry-make-env.patch'), 1)
                self.assertEqual(applied.count('factory-centered-scroll-ci.patch'), 1)
                self.assertEqual(applied.count('radio-issues-dec14.patch'), 1)
                self.assertEqual(applied.count('ysf-room-memory.patch'), 1)
                self.assertEqual(applied.count('p25-trunk-manual-hold.patch'), 1)
                self.assertLess(applied.index('ysf-wiresx-reply.patch'), applied.index('ysf-room-memory.patch'))
                tracking = 'p25-phase2-rx-tracking.patch'
                self.assertEqual(applied.count('wiresx-status-confirmation.patch'), 1)
                self.assertEqual(applied.count('ysf-wiresx-directory.patch'), 1)
                self.assertEqual(applied.count('ysf-wiresx-reply-diagnostics.patch'), 1)
                self.assertEqual(applied.index('ysf-wiresx-reply-diagnostics.patch'),
                                 applied.index('ysf-wiresx-directory.patch') + 1)
                self.assertEqual(applied.count('dm32-ysf-budget.patch'), int('--p25-phase2' not in options))
                self.assertLess(applied.index('wiresx-status-confirmation.patch'), applied.index('ysf-wiresx-directory.patch'))
                self.assertEqual(applied.index('ysf-wiresx-model-code.patch'), applied.index('ysf-wiresx-reply-diagnostics.patch') + 1)
                self.assertEqual(applied.index('ysf-wiresx-long-reply.patch'), applied.index('ysf-wiresx-model-code.patch') + 1)
                self.assertEqual(applied.count('extended-fm.patch'), int('--extended-fm' in options))
                if '--extended-fm' in options:
                    command = run.call_args_list[-1].args
                    self.assertIn('BUILD=build/dm32-ext-fm', command)
                    self.assertIn('GITVERSION=eeb1b0ef-xfm', command)
                    self.assertIn('CONFIG_SATELLITE_TLE=y', command)
                self.assertEqual(applied.count(tracking), int('--p25-phase2' in options))
                if '--p25-phase2' in options:
                    self.assertLess(applied.index('p25-simulcast.patch'), applied.index(tracking))

    def test_caller_extensions_build_with_the_registry_fix(self):
        # Every caller extension sets a CONFIG_ that other boards' checks refuse; the registry patch keeps it to dm32
        options = ['--extension', 'p25-gps', '--extension', 'ysf-gps']
        with patch('sys.argv', ['build_current.py', *options]), \
                patch.object(build_current, 'check_monitor_cw'), \
                patch.object(build_current, 'prepare'), \
                patch.object(build_current, 'out', side_effect=['eeb1b0ef', '1796523680']), \
                patch.object(build_current, 'run') as run:
            build_current.main()
            applied = [call.args[-1].name for call in run.call_args_list
                       if call.args[:3] == ('git', 'apply', '--binary')]
            make = next(call.args for call in run.call_args_list if call.args[0] == 'make')
            self.assertLess(applied.index('registry-make-env.patch'), applied.index('p25-caller-position.patch'))
            self.assertIn('CONFIG_P25_GPS=y', make)
            self.assertIn('CONFIG_YSF_GPS=y', make)

    def test_refuses_nonempty_directory_without_initializing_git(self):
        with TemporaryDirectory() as directory:
            tree = Path(directory)
            existing = tree / 'backup.txt'
            existing.write_text('keep this file', encoding='utf-8')
            with patch.object(build_current, 'run') as run:
                run.side_effect = AssertionError('Git ran in a nonempty directory')
                with self.assertRaisesRegex(SystemExit, 'not empty'):
                    build_current.prepare(tree)
                run.assert_not_called()
            self.assertEqual(existing.read_text(encoding='utf-8'), 'keep this file')
            self.assertFalse((tree / '.git').exists())


if __name__ == '__main__':
    unittest.main()
