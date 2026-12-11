# SPDX-License-Identifier: GPL-3.0-or-later
from contextlib import redirect_stderr
from io import StringIO
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).parents[1] / 'tools'))
import build_current


class Phase2Profiles(unittest.TestCase):
    def test_build_profiles(self):
        for kind, expected_gain in (('missing', None), ('default', 100), ('override', 200), ('empty', None)):
            with self.subTest(kind=kind), TemporaryDirectory() as tmp:
                root = Path(tmp)
                board = root / 'tree' / 'boards' / 'dm32'
                board.mkdir(parents=True)
                output = board / 'p2_tx_profiles.inc'
                output.write_text('no profile\n', encoding='utf-8')
                profiles = root / 'targets' / 'dm32-p25-phase2-tx.json'
                profiles.parent.mkdir()
                test_profile = dict(low_hz=440000000, high_hz=440000000, power=0,
                                    gain_q12=100, drive=[0, 1, 2, 3, 4])
                if kind != 'missing':
                    profiles.write_text(json.dumps({'dm32': [] if kind == 'empty' else [test_profile]}), encoding='utf-8')
                args = ['build_current.py', '--tree', str(root / 'tree'), '--p25-phase2']
                if kind == 'override':
                    override = root / 'local.json'
                    override.write_text(json.dumps({'dm32': [dict(test_profile, gain_q12=200)]}), encoding='utf-8')
                    args.extend(['--p25-phase2-calibration', str(override)])
                with (patch.object(build_current, 'ROOT', root), patch.object(sys, 'argv', args),
                      patch.object(build_current, 'prepare'), patch.object(build_current, 'check_monitor_cw'),
                      patch.object(build_current, 'run'), patch.object(build_current, 'out', return_value='12345678')):
                    if kind == 'empty':
                        with redirect_stderr(StringIO()) as stderr, self.assertRaises(SystemExit):
                            build_current.main()
                        self.assertIn('at least one measured P25 Phase 2 profile', stderr.getvalue())
                    else:
                        build_current.main()
                rendered = output.read_text(encoding='utf-8')
                if expected_gain is None:
                    self.assertEqual(rendered, 'no profile\n')
                else:
                    self.assertIn(f'.gain_q12 = {expected_gain},', rendered)


if __name__ == '__main__':
    unittest.main()
