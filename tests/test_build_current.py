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
                applied = [call.args[3] for call in run.call_args_list
                           if call.args[:3] == ('git', 'apply', '--binary')]
                self.assertEqual(applied.count(build_current.PATCH_DIR / 'weak-uhf-rx.patch'), int(enabled))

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
