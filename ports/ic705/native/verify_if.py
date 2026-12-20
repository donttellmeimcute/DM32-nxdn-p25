# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 lyra XE1POC
"""Measure Open705 complex IF in the native harness. Never opens a sound device."""
import argparse
from pathlib import Path
import re
import subprocess
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from interop import A, LEVELS, P2, linalg, np, run_cli, signal

if not __debug__:
    raise SystemExit("Checks need Python assertions")
ap=argparse.ArgumentParser()
ap.add_argument("--dsd",type=Path)
args=ap.parse_args()
exe=args.dsd.resolve(strict=True) if args.dsd else None
d=Path("build/if")
reference=(d/"voice.txt").read_text().splitlines()
full=(d/"full.txt").read_text().splitlines()
assert len(reference)==len(full)==150

def discriminator(name,channel):
    # The SHARC conjugates Q for the radio's inverted transmit IF.
    z=np.fromfile(d/f"{name}-{channel}.iq",dtype="<c8").conj().astype(complex)
    prev=np.roll(z,1)
    y=np.angle(z*prev.conj())*48000/(2*np.pi)
    y[(abs(z)<.00001)|(abs(prev)<.00001)]=0
    assert np.isfinite(y).all() and np.max(abs(y))<6000
    return y

def decode(name,mode,y,channel=0):
    words,log,ev=run_cli(exe,d,name,np.pad(y,(0,4800)),mode,channel)
    assert "Total irrecoverable header errors: 0" in log
    assert "Total audio errors: 0" in log
    headers=int(re.search(r"Total header errors: (\d+)",log)[1])
    assert headers<=(1 if name=="P1" else 0)
    if name in ("P1","VW"):
        imbe=re.findall(r"FRAME IMBE slot=1 data=([A-Fa-f0-9]+)",(d/name/"frames.log").read_text())
        # P25 inserts the alternating synchronization bit after encoding.
        assert [int(w,16)>>1 for w in imbe[:150]]==[int(w,16)>>1 for w in full]
    else:
        assert words[:150]==reference, name
    if name in ("DN","VW"): assert "XE1POC" in ev
    if name=="P1": assert "NAC: 293" in ev and "TDU" in log
    if name=="DMR": assert "CC: 01" in ev and "TLC" in log
    if name in ("N48","N96"): assert "RAN: 01" in ev and "TX_REL" in log
    if name in ("N48","N96","DMR","P1"): assert "00000099" in ev
    print(f"{name}: 150/150 source frames; header counter {headers}; 0 irrecoverable, 0 audio")

if exe:
    for name,mode in (("DN","-fy"),("VW","-fy"),("N48","-fi"),("N96","-fn -m4"),("DMR","-fr"),("P1","-f1")):
        decode(name,mode+" -l",discriminator(name,0))
    for n in (0,0x293):
        symbols=np.fromfile(d/f"tdu-{n}.bin",dtype="u1")
        audio=np.repeat(LEVELS[symbols],10).astype(float)
        _,log,_=run_cli(exe,d,f"clean-{n}",np.pad(audio,(0,1800)),"-f1 -l")
        assert log.count("TDU")==8
        print(f"Clean P1 TDU control NAC {n:03X},",re.search('Total header errors: [0-9]+',log)[0])

# Recover subscriber bursts from IF alone, with known slot edges and the
# physical interpolation filter. No access to the transmitted data words.
h=6*signal.firwin(95,3600,fs=48000,window="blackman")
times=np.arange(42,1393,3)
matrix=signal.upfirdn(h,A,up=6,axis=0)[times+47]/4
inv=linalg.solve(matrix.T@matrix,matrix.T,assume_a="pos")
for ch in (0,1):
    y=discriminator("P2",ch)
    if exe:
        _,log,_=run_cli(exe,d,f"P2-{ch}-direct",y,P2,ch)
        print(f"P2 channel {ch}, direct DSD-neo sync count",log.count("Sync: +P25p2"))
    slots=np.pad(y[48:],(0,48)).reshape(-1,1440)
    assert not slots[:2].any()
    slots=slots[2:] # the encoder pre-roll
    idx=np.where(np.any(slots,axis=1))[0]
    levels=slots[idx][:,times]@inv.T
    dibits=np.argmin(abs(levels[:,:,None]-LEVELS),axis=2)
    assert np.max(abs(LEVELS[dibits]-levels))<0.05
    path=d/f"recovered{ch}.amb"
    cp=subprocess.run(["build/p2-relay",str(ch),str(path),"--open705-loop"],
        input=np.column_stack([idx,dibits]).astype("u1").tobytes(),stdout=subprocess.PIPE,check=True)
    got=path.read_bytes()
    assert got[:150*9]==(d/"mic.amb").read_bytes()
    print(f"Internal H-CPM channel {ch}: 150/150 full AMBE codewords from IF")
    if exe:
        stream=np.repeat(LEVELS[np.frombuffer(cp.stdout,dtype="u1")],8).astype(float)
        decode(f"P2-{ch}-simulated-site",P2,stream,ch)

# Independent test of the grant-driven scheduler output in RAM. The relay
# only sees the recovered dibits and slot indices, never microphone input.
from interop import read_bb, recover
for ch in (0,1):
    x,env=read_bb(d/f"granted-{ch}.bb")
    dest=d/f"granted-{ch}.amb"
    cp=subprocess.run(["build/p2-relay",str(ch),str(dest),"--granted"],
        input=recover(x,env),stdout=subprocess.PIPE,check=True)
    assert dest.read_bytes()==(d/"mic.amb").read_bytes()[:36*9]
    print(f"P2 granted {ch}: 36/36 full AMBE codewords from scheduled H-CPM")
    if exe:
        stream=np.repeat(LEVELS[np.frombuffer(cp.stdout,dtype="u1")],8).astype(float)
        words,log,events=run_cli(exe,d,f"granted-{ch}-site",stream,P2,ch)
        assert words[:36]==reference[:36] and "Total audio errors: 0" in log
        assert "Total irrecoverable header errors: 0" in log
        print(f"P2 granted {ch}: DSD-neo simulated site downlink 36/36, no audio errors")

# Check *after* variable delivery times, the 16-bit timer and 48 kHz IF.
# The input words of the PTT session never enter the demodulator.
for ch in (0,1):
    x,env=read_bb(d/f"granted-{ch}.bb")
    s=discriminator("timed",ch).reshape(-1,1440)
    idx=np.flatnonzero(env.reshape(-1,240).any(axis=1))
    assert np.array_equal(idx,np.flatnonzero(np.any(abs(s)>0.001,axis=1)))
    levels=s[idx][:,times]@inv.T
    dibits=np.argmin(abs(levels[:,:,None]-LEVELS),axis=2)
    assert np.max(abs(LEVELS[dibits]-levels))<0.05
    data=np.column_stack([idx,dibits]).astype("u1").tobytes()
    assert data==recover(x,env)
    dest=d/f"timed-{ch}.amb"
    cp=subprocess.run(["build/p2-relay",str(ch),str(dest),"--granted"],
        input=data,stdout=subprocess.PIPE,check=True)
    assert dest.read_bytes()==(d/"mic.amb").read_bytes()[:36*9]
    print(f"Timed P2 channel {ch}: 15 bursts at assigned positions, 36/36 recovered from IF")
    if exe:
        stream=np.repeat(LEVELS[np.frombuffer(cp.stdout,dtype="u1")],8).astype(float)
        words,log,events=run_cli(exe,d,f"timed-{ch}-site",stream,P2,ch)
        assert words==reference[:36] and "Total audio errors: 0" in log
        assert "Total header errors: 0" in log and "Total irrecoverable header errors: 0" in log
        assert f"Slot {ch+1}" in events
        print(f"Timed P2 channel {ch}: DSD-neo simulated site downlink 36/36, zero header and audio errors")
