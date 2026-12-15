import importlib.util
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch


spec = importlib.util.spec_from_file_location('build_current', Path(__file__).parents[1] / 'tools/build_current.py')
build_current = importlib.util.module_from_spec(spec)
spec.loader.exec_module(build_current)


class BuildTreeGuards(unittest.TestCase):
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
        for options in ([], ['--p25-phase2']):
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
                self.assertEqual(applied.count('factory-centered-scroll-ci.patch'), 1)
                tracking = 'p25-phase2-rx-tracking.patch'
                self.assertEqual(applied.count(tracking), int(bool(options)))
                if options:
                    self.assertLess(applied.index('p25-simulcast.patch'), applied.index(tracking))

    def test_settings_keys_builds_on_networks(self):
        cases = ((['settings-keys'], False), (['settings-keys', 'repeaters'], True))
        for extensions, repeaters in cases:
            args = ['build_current.py', *(f'--extension={e}' for e in extensions)]
            with self.subTest(extensions=extensions), patch('sys.argv', args), \
                    patch.object(build_current, 'check_monitor_cw'), \
                    patch.object(build_current, 'prepare'), \
                    patch.object(build_current, 'out', side_effect=['eeb1b0ef', '1796523680']), \
                    patch.object(build_current, 'run') as run:
                build_current.main()
                applied = [call.args[-1].name for call in run.call_args_list
                           if call.args[:3] == ('git', 'apply', '--binary')]
                self.assertEqual(applied.count('settings-keys.patch'), 1)
                self.assertLess(applied.index('repeater-list.patch'), applied.index('settings-keys.patch'))
                self.assertLess(applied.index('settings-keys.patch'), applied.index('factory-centered-scroll-ci.patch'))
                make = [call.args for call in run.call_args_list if call.args[0] == 'make'][-1]
                self.assertIn('CONFIG_SETTINGS_KEYS=y', make)
                self.assertIn('CONFIG_DMR_NETWORKS=y', make)
                self.assertEqual('CONFIG_REPEATER_LIST=y' in make, repeaters)

    def test_settings_keys_refuses_other_families(self):
        for other in ('units', 'p25-gps'):
            args = ['build_current.py', '--extension=settings-keys', f'--extension={other}']
            with self.subTest(other=other), patch('sys.argv', args), \
                    patch.object(build_current, 'check_monitor_cw'), \
                    patch.object(build_current, 'prepare') as prepare, \
                    patch('sys.stderr'), \
                    self.assertRaises(SystemExit):
                build_current.main()
            prepare.assert_not_called()

    def test_networks_alone_leaves_settings_keys_out(self):
        args = ['build_current.py', '--extension=networks']
        with patch('sys.argv', args), patch.object(build_current, 'check_monitor_cw'), \
                patch.object(build_current, 'prepare'), \
                patch.object(build_current, 'out', side_effect=['eeb1b0ef', '1796523680']), \
                patch.object(build_current, 'run') as run:
            build_current.main()
            applied = [call.args[-1].name for call in run.call_args_list
                       if call.args[:3] == ('git', 'apply', '--binary')]
            self.assertNotIn('settings-keys.patch', applied)
            make = [call.args for call in run.call_args_list if call.args[0] == 'make'][-1]
            self.assertNotIn('CONFIG_SETTINGS_KEYS=y', make)

    def test_smartbeaconing_builds_on_settings_keys(self):
        cases = ((['smartbeaconing'], False), (['smartbeaconing', 'repeaters'], True),
                 (['smartbeaconing', 'settings-keys'], False))
        for extensions, repeaters in cases:
            args = ['build_current.py', *(f'--extension={e}' for e in extensions)]
            with self.subTest(extensions=extensions), patch('sys.argv', args), \
                    patch.object(build_current, 'check_monitor_cw'), \
                    patch.object(build_current, 'prepare'), \
                    patch.object(build_current, 'out', side_effect=['eeb1b0ef', '1796523680']), \
                    patch.object(build_current, 'run') as run:
                build_current.main()
                applied = [call.args[-1].name for call in run.call_args_list
                           if call.args[:3] == ('git', 'apply', '--binary')]
                self.assertEqual(applied.count('settings-keys.patch'), 1)
                self.assertEqual(applied.count('smartbeaconing-settings.patch'), 1)
                self.assertLess(applied.index('repeater-list.patch'), applied.index('settings-keys.patch'))
                self.assertLess(applied.index('settings-keys.patch'), applied.index('smartbeaconing-settings.patch'))
                self.assertLess(applied.index('smartbeaconing-settings.patch'),
                                applied.index('factory-centered-scroll-ci.patch'))
                make = [call.args for call in run.call_args_list if call.args[0] == 'make'][-1]
                self.assertIn('CONFIG_APRS_SMART_SETTINGS=y', make)
                self.assertIn('CONFIG_SETTINGS_KEYS=y', make)
                self.assertIn('CONFIG_DMR_NETWORKS=y', make)
                self.assertEqual('CONFIG_REPEATER_LIST=y' in make, repeaters)

    def test_smartbeaconing_refuses_other_families(self):
        for other in ('units', 'p25-gps'):
            args = ['build_current.py', '--extension=smartbeaconing', f'--extension={other}']
            with self.subTest(other=other), patch('sys.argv', args), \
                    patch.object(build_current, 'check_monitor_cw'), \
                    patch.object(build_current, 'prepare') as prepare, \
                    patch('sys.stderr'), \
                    self.assertRaises(SystemExit):
                build_current.main()
            prepare.assert_not_called()

    def test_settings_keys_alone_leaves_smartbeaconing_out(self):
        for extensions in (['settings-keys'], []):
            args = ['build_current.py', *(f'--extension={e}' for e in extensions)]
            with self.subTest(extensions=extensions), patch('sys.argv', args), \
                    patch.object(build_current, 'check_monitor_cw'), \
                    patch.object(build_current, 'prepare'), \
                    patch.object(build_current, 'out', side_effect=['eeb1b0ef', '1796523680']), \
                    patch.object(build_current, 'run') as run:
                build_current.main()
                applied = [call.args[-1].name for call in run.call_args_list
                           if call.args[:3] == ('git', 'apply', '--binary')]
                self.assertNotIn('smartbeaconing-settings.patch', applied)
                make = [call.args for call in run.call_args_list if call.args[0] == 'make'][-1]
                self.assertNotIn('CONFIG_APRS_SMART_SETTINGS=y', make)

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
