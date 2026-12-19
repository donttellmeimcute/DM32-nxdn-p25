# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 lyra XE1POC
"""File-only checks for DVFILE. Run from ports/ic705 after make test build/p2-relay."""
import argparse
import concurrent.futures
import json
import os
from pathlib import Path
import re
import subprocess

os.environ["OPENBLAS_NUM_THREADS"] = "1"
import numpy as np
from scipy import linalg, signal
from scipy.io import wavfile


def pulse_matrix():
    # Invert the four-phase H-CPM pulse on the *actual* 8 kHz file samples.
    # Known slot boundaries and scaling make this a noiseless bench test.
    taps = [[0, 460, 3068, 460], [-24, 1177, 2784, 63],
            [-49, 2054, 2054, -49], [63, 2784, 1177, -24]]
    a = np.zeros((240, 168))
    for k in range(240):
        i, phase = divmod(3*k, 4)
        for t, gain in enumerate(taps[phase]):
            j = i - 4 - t
            if 0 <= j < 168:
                a[k, j] = gain
    return a


A = pulse_matrix()
INV = linalg.solve(A.T@A, A.T, assume_a='pos')
LEVELS = np.array([1, 3, -1, -3])
RAMP = [0, 9597, 32768, 55938]
ENV = np.array([0]*4 + RAMP + [65535]*225 + RAMP[:0:-1] + [0]*4)


def recover(x, env):
    slots = x.reshape(-1, 240)
    power = env.reshape(-1, 240)
    idx = np.flatnonzero(power.any(axis=1))
    assert len(idx) and len(slots) <= 255
    assert np.all(power[idx] == ENV) and np.all(slots[~power.any(axis=1)] == 0)
    estimates = slots[idx] @ INV.T
    dibits = np.argmin(abs(estimates[:, :, None]-LEVELS), axis=2)
    assert np.array_equal(LEVELS[dibits] @ A.T, slots[idx]), "H-CPM waveform mismatch"
    return np.column_stack([idx, dibits]).astype('u1').tobytes()


def read_bb(path):
    samples = np.fromfile(path, dtype='<i2').reshape(-1, 2)
    return samples[:, 0].astype(float), samples[:, 1].view('<u2')


def relay(src, path, slot):
    x, env = read_bb(path)
    frame_file = out/(path.stem+'.amb')
    cmd = [str(Path('build/p2-relay').resolve()), str(slot), str(frame_file)]
    cp = subprocess.run(cmd, input=recover(x, env), capture_output=True, timeout=10)
    if cp.returncode:
        raise RuntimeError(path.name + ' ' + cp.stderr.decode())
    got = frame_file.read_bytes()
    assert got[:len(src)] == src and len(got)-len(src) in (0, 9, 18, 27)
    assert got[len(src):] == bytes.fromhex('b9e881526173002a6b')*((len(got)-len(src))//9)
    frame_file.with_suffix('.log').write_bytes(cp.stderr)
    return np.repeat(LEVELS[np.frombuffer(cp.stdout, dtype='u1')], 8).astype(float), len(got)//9


def run_cli(exe, out, key, data, options, channel=0):
    folder = out/key
    folder.mkdir(exist_ok=True, parents=True)
    for name in ['frames.log', 'events.log']:
        (folder/name).unlink(missing_ok=True)
    pcm = np.rint(data*20000/max(abs(data))).astype('<i2')
    wavfile.write(folder/'input.wav', 48000, pcm)
    args = [*options.split(), '-i', 'input.wav', '-o', 'null', '-J', 'events.log',
            '--frame-log', 'frames.log']
    (folder/'args.txt').write_text('dsd-neo '+' '.join(args)+'\n')
    result = subprocess.run([exe, *args], cwd=folder, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, timeout=30, check=True)
    log = re.sub(r'\x1b\[[0-9;]*[mK]', '', result.stdout.decode('utf-8', 'replace'))
    (folder/'decoder.log').write_text(log)
    frames = (folder/'frames.log').read_text()
    got = re.findall(r'FRAME AMBE slot='+str(channel+1)+r' data=([\dA-Fa-f]+)', frames)
    return got, log, (folder/'events.log').read_text()


P2 = '-f2 -X BEE003A5293 -mc -l'
SIZES = [1, 12, 18, 60, 73, 180]


def test_file(job):
    mode, slot, size = job
    stem = f'{mode}-{slot}-{size}'
    path = bb/(stem+'.bb')
    start = 0 if size == 60 else 60
    expected = words[start:start+size]
    x, env = read_bb(path)
    y = signal.resample_poly(x, 6, 1)
    row = dict(name=stem, words=size)
    if mode == 'P2':
        raw = source[start*9:(start+size)*9]
        stream, total = relay(raw, path, slot)
        row['hcpm_exact'] = size
        if not args.dsd:
            return row
        direct, msg, _ = run_cli(exe, out, stem+'-direct', y, P2, slot)
        row['direct_ambe'] = len(direct)
        row['direct_sync'] = msg.count('Sync: +P25p2')
        got, log, events = run_cli(exe, out, stem+'-relay', stream, P2, slot)
        assert 'Slot '+str(slot+1)+';' in events and 'DUID ERR' not in log, stem
        assert 'MAC_PTT' in log and 'MAC_END_PTT' in log
        row['via'] = 'site relay'
    else:
        if mode == 'DMR':
            total = ((size+6+17)//18)*18-6
            assert not np.any(env.reshape(-1,480)[:,240:])
        else:
            total = ((size+3)//4)*4
            assert np.all(env == 65535)
        if not args.dsd:
            return row
        # The final short guard lets the decoder finish the terminator.
        y = np.pad(y,(0,2400))
        opts = {'DMR':'-fr -l','N48':'-fi -l','N96':'-fn -m4 -l'}[mode]
        got, log, events = run_cli(exe, out, stem, y, opts)
        if mode == 'DMR':
            assert 'CC: 01' in events and 'TLC' in log, stem
        else:
            assert 'RAN: 01' in events and 'TX_REL' in log, stem
        if mode == 'N96':
            auto, _, ae = run_cli(exe, out, stem+'-auto', y, '-fa -l')
            assert auto == got and '00004321' in ae and '00001234' in ae
            row['auto_exact'] = size
            if size == 60:
                forced, _, _ = run_cli(exe, out, stem+'-fn-only', y, '-fn -l')
                row['fn_only_ambe'] = len(forced)
        row['via'] = 'direct'
    assert '00004321' in events and '00001234' in events, stem
    assert 'Total audio errors: 0' in log and 'Total header errors: 0' in log, stem
    assert got == expected + [words[-1]]*(total-size), (stem,len(got),total)
    row.update(exact=size, pad=total-size)
    return row


def downlink():
    y = signal.resample_poly(np.fromfile(bb/'p2down.s16',dtype='<i2').astype(float),6,1)
    # Symmetric smoothing of the discriminator WAV for DSD-neo only.
    # No bit edits, clock changes or filtering in the ICAP receiver.
    z = signal.convolve(y,[0.25,0,0.5,0,0.25],mode='same')
    ref = (bb/'p2down.txt').read_text().splitlines()
    base, _, _ = run_cli(exe,out,'P2-down-control',y,P2)
    got, log, events = run_cli(exe,out,'P2-down',z,P2)
    # Count only the first call on LCH 0. The other channel has its own PTT.
    active = log.split('LCH 0  MAC_PTT', 1)[1].split('LCH 0  MAC_END_PTT', 1)[0]
    in_call = sum(int(n) for n in re.findall(r'LCH 0  ([24])V', active))
    assert in_call==len(ref)==80 and got[:in_call]==ref
    assert '00001001' in events and '00001234' in events and 'MAC_END_PTT' in log
    assert 'Total audio errors: 0' in log
    return dict(name='P2-down',words=len(ref),exact=len(ref),additional=len(got)-len(ref),
                control_exact=sum(a==b for a,b in zip(base,ref)))


if __name__ == '__main__':
    if not __debug__:
        raise SystemExit('Run without -O to enable all checks')
    parser = argparse.ArgumentParser()
    parser.add_argument('--dsd', type=Path, help='path to dsd-neo, omit for local waveform tests')
    parser.add_argument('--bb', type=Path, default=Path('build'))
    parser.add_argument('--out', type=Path, default=Path('build/interop'))
    args = parser.parse_args()
    exe = args.dsd.resolve(strict=True) if args.dsd else None
    bb, out = args.bb, args.out
    out.mkdir(exist_ok=True, parents=True)
    words = (bb/'words.txt').read_text().splitlines()
    source = (bb/'input.amb').read_bytes()
    assert len(words)==241 and len(source)==240*9
    jobs = [(m, k, n) for m,k in [('DMR',0),('N48',0),('N96',0),('P2',0),('P2',1)] for n in SIZES]
    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
        rows = list(pool.map(test_file, jobs))
    if exe:
        rows.append(downlink())
    (out/'results.json').write_text(json.dumps(rows, indent=2)+'\n')
    for row in rows:
        print(row)
