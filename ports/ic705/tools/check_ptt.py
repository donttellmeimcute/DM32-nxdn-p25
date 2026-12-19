# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 lyra XE1POC
"""Verify ONLY the simulated ICAP TX callback recordings, not RF."""
import argparse
from pathlib import Path
import re

from interop import np, run_cli, signal

if not __debug__:
    raise SystemExit("Run without -O to enable all checks")
p=argparse.ArgumentParser()
p.add_argument('--dsd',type=Path,required=True)
p.add_argument('--bench',type=Path,default=Path('build'))
p.add_argument('--out',type=Path,default=Path('build/ptt-check'))
args=p.parse_args()
ref=(args.bench/'words.txt').read_text().splitlines()[:60]
full={}
for name,opts in [('DN','-fy'),('N48','-fi'),('N96','-fn -m4'),('VW','-fy'),('P1','-f1')]:
    data=np.fromfile(args.bench/('gated-'+name+'.s16'),dtype='<i2')
    assert len(data) and 0<np.max(abs(data.astype(float)))<32768
    y=signal.resample_poly(data.astype(float),6,1)
    out,log,events=run_cli(args.dsd.resolve(strict=True),args.out,name,np.pad(y,(0,2400)),opts+' -l')
    if name in ('DN','VW'):
        assert 'XE1POC' in events
    else:
        assert '00004321' in events and '00001234' in events
    if name in ('P1','VW'):
        frames=(args.out/name/'frames.log').read_text()
        voice=re.findall(r'FRAME IMBE slot=1 data=([\dA-Fa-f]+)',frames)
        full[name]=[int(w,16)>>1 for w in voice[:36]]
        assert len(voice)==(36 if name=='P1' else 40)
        print(name,len(voice),'IMBE words, including padding')
    else:
        assert out==ref, (name,len(out))
        print(name,len(out),'matching AMBE words')
assert full['P1']==full['VW']
print('P1 and VW agree on the 36 source words after removing the P1 sync bit')
