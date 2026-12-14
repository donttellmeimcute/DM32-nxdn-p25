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
                for patch_name in ('freq-copy-hal-hardening.patch', 'freq-copy-engine.patch',
                                   'freq-copy-ui-vfo.patch'):
                    self.assertEqual(applied.count(patch_name), 1)
                self.assertLess(applied.index('freq-copy-hal-hardening.patch'),
                                applied.index('freq-copy-engine.patch'))
                self.assertLess(applied.index('freq-copy-engine.patch'),
                                applied.index('freq-copy-ui-vfo.patch'))
                p2_guard = 'freq-copy-p25-phase2-guard.patch'
                self.assertEqual(applied.count(p2_guard), int(bool(options)))
                if options:
                    self.assertLess(applied.index('freq-copy-ui-vfo.patch'), applied.index(p2_guard))
                tracking = 'p25-phase2-rx-tracking.patch'
                self.assertEqual(applied.count(tracking), int(bool(options)))
                if options:
                    self.assertLess(applied.index('p25-simulcast.patch'), applied.index(tracking))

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
