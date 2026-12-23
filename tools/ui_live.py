#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioFoundry Authors
"""The radio's UI in a window, to try by hand: the UI simulator of the firmware tree (build/current/tests/host,
uiSimAll --live: every mode, the Bubble UI the full image starts in).

  python3 tools/ui_live.py                 the DM-32UV's screen, twice the size
  python3 tools/ui_live.py --scale 3       larger
  python3 tools/ui_live.py --self-test     no window: the simulator, a few keys and a call in each mode

Nothing here is the radio: the simulator's radio is a stand-in that answers as the host tests need. The screens and
the keys are the firmware's own.

Keys: arrows, Enter (OK), Esc or Backspace (Back), 0-9, q Quick menu, m menu key, t Talk to, space PTT for a
second, Page Up / Page Down the channel knob. Shift with a key, or a right click on a button, is a long press.
"""
import argparse
import os
import subprocess
import sys
import tempfile

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HOST = os.path.join(REPO, "build", "current", "tests", "host")
GEOM = "240x320i10x5"   # the DM-32UV's screen behind its bezel

# What a setup button sends after "reset" (the simulator's codeplug starts on a DMR channel)
SETUPS = [
    ("DMR channel", ""),
    ("FM channel", "down"),
    ("P25", "dlmode:p25"),
    ("NXDN", "dlmode:nxdn"),
    ("Fusion (YSF)", "dlmode:ysf"),
    ("M17", "dlmode:m17"),
    ("D-STAR", "dstar dlmode:dstar"),
    ("VFO", "ok 4 up ok"),
]
CALL_END = "rxend p25rxend ysfrxend m17rxend nxdnrxend dstarrxend"
EVENTS = [
    ("DMR call heard", "rx:9991234,91,g"),
    ("P25 call heard", "p25rx:1234,1"),
    ("NXDN call heard", "nxdnrx:1,100"),
    ("Fusion call heard", "ysfrx:Q1ABC"),
    ("M17 call heard", "m17rx:Q1ABC,ALL,0"),
    ("D-STAR call heard", "dstarmessage:HELLO_FROM_Q1ABC"),
    ("The call ends", CALL_END),
    ("Text message", "msg:9991234,Meet_at_the_north_lot"),
]
PAD = [["quick", "up", "ctx"], ["left", "ok", "right"], ["back", "down", "mon"],
       ["1", "2", "3"], ["4", "5", "6"], ["7", "8", "9"], ["tt", "0", "ptt"], ["enc-", "", "enc+"]]
LABEL = {"quick": "Quick", "ctx": "Menu", "ok": "OK", "back": "Back", "tt": "Talk to", "ptt": "PTT",
         "enc-": "Knob -", "enc+": "Knob +", "mon": "Monitor", "up": "▲", "down": "▼", "left": "◀", "right": "▶"}
KEYSYM = {"Up": "up", "Down": "down", "Left": "left", "Right": "right", "Return": "ok", "KP_Enter": "ok",
          "Escape": "back", "BackSpace": "back", "q": "quick", "m": "ctx", "t": "tt", "space": "ptt",
          "Prior": "enc-", "Next": "enc+"}
NO_LONG = ("ptt", "enc-", "enc+")


class Sim:
    """uiSimAll --live: a line of script in, the picture file rewritten, a line of answer out"""

    def __init__(self, png, scale):
        if not os.path.isdir(HOST):
            sys.exit("no firmware tree: run python3 tools/build_current.py first")
        made = subprocess.run(["make", "-C", HOST, "uiSimAll"], capture_output=True, text=True)
        if made.returncode != 0:
            sys.exit("can't build the simulator:\n" + made.stdout[-2000:] + made.stderr[-2000:])
        cmd = [os.path.join(HOST, "uiSimAll"), "--geom", GEOM, "--scale", str(scale), "--out", png, "--live"]
        self.p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
        self.png = png
        self._ready()

    def _ready(self):
        if self.p.stdout.readline().strip() != "ready":
            sys.exit("the simulator stopped")

    def send(self, line):
        """"" when the script ran, or why it did not"""
        if not line:
            return ""
        self.p.stdin.write(line + "\n")
        self.p.stdin.flush()
        answer = self.p.stdout.readline().strip()
        self._ready()
        return "" if answer == "ok" else answer

    def close(self):
        self.p.stdin.close()
        self.p.wait(timeout=5)


def window(sim):
    import tkinter as tk

    root = tk.Tk()
    root.title("DM-32UV UI simulator")
    status = tk.StringVar(value=SETUPS[0][0])
    left = tk.Frame(root)
    left.pack(side="left", padx=8, pady=8)
    screen = tk.Label(left, bd=0)
    screen.pack()
    tk.Label(left, textvariable=status, anchor="w", wraplength=480, justify="left").pack(fill="x")
    right = tk.Frame(root)
    right.pack(side="left", padx=8, pady=8, anchor="n")
    image = [None]

    def show():
        image[0] = tk.PhotoImage(file=sim.png)
        screen.configure(image=image[0])

    def run(line, note=None):
        err = sim.send(line)
        if err:
            status.set(err)
        elif note is not None:
            status.set(note)
        show()

    def key(name, long=False):
        run("long:" + name if long and name not in NO_LONG else name, "")

    pad = tk.LabelFrame(right, text="Keys (right click: long press)")
    pad.pack(fill="x")
    for r, names in enumerate(PAD):
        for c, name in enumerate(names):
            if not name:
                continue
            b = tk.Button(pad, text=LABEL.get(name, name), width=7, command=lambda n=name: key(n))
            b.bind("<Button-3>", lambda _e, n=name: key(n, True))
            b.grid(row=r, column=c, padx=1, pady=1)
    setup = tk.LabelFrame(right, text="Channel (starts over)")
    setup.pack(fill="x", pady=(8, 0))
    for i, (text, script) in enumerate(SETUPS):
        tk.Button(setup, text=text, anchor="w", command=lambda s=script, t=text: (sim.send("reset"), run(s, t))
                  ).grid(row=i // 2, column=i % 2, sticky="ew", padx=1, pady=1)
    events = tk.LabelFrame(right, text="Things that happen")
    events.pack(fill="x", pady=(8, 0))
    for i, (text, script) in enumerate(EVENTS):
        tk.Button(events, text=text, anchor="w", command=lambda s=script, t=text: run(s, t)
                  ).grid(row=i // 2, column=i % 2, sticky="ew", padx=1, pady=1)

    def on_key(e):
        name = e.keysym if e.keysym.isdigit() and len(e.keysym) == 1 else KEYSYM.get(e.keysym) or KEYSYM.get(e.keysym.lower())
        if e.keysym.startswith("KP_") and e.keysym[3:].isdigit():
            name = e.keysym[3:]
        if name is not None:
            key(name, bool(e.state & 0x1))

    def tick():
        run("wait:100")     # the radio's clock: banners and messages time out
        root.after(100, tick)

    root.bind("<Key>", on_key)
    show()
    root.after(100, tick)
    root.mainloop()


def self_test(sim):
    """Each setup, a call heard in its mode and its end, a few keys: 0 when every line ran"""
    fails = 0
    checks = [(text, script + " expect:screen=home") for text, script in SETUPS[:7]]
    checks += [(text, setup + " " + event + " wait:500 " + CALL_END + " wait:300 expect:screen=home")
               for (text, event), setup in zip(EVENTS[:6], ("", "dlmode:p25", "dlmode:nxdn", "dlmode:ysf",
                                                            "dlmode:m17", "dstar dlmode:dstar"))]
    checks += [("menu and back", "ok expect:screen=hub back expect:screen=home"),
               ("message", EVENTS[-1][1] + " wait:300 ctx expect:shows=Meet_at_the_north_lot")]
    for text, script in checks:
        sim.send("reset")
        err = sim.send(script)
        print("%-20s %s" % (text, err or "ok"))
        fails += bool(err)
    size = os.path.getsize(sim.png) if os.path.exists(sim.png) else 0
    print("%-20s %s" % ("picture", "%d bytes" % size if size else "missing"))
    return 1 if fails or not size else 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--scale", type=int, default=2, help="screen pixels a radio pixel (default 2)")
    ap.add_argument("--self-test", action="store_true", help="no window: check the simulator answers")
    a = ap.parse_args(argv)
    with tempfile.TemporaryDirectory(prefix="ui_live.") as tmp:
        sim = Sim(os.path.join(tmp, "screen.png"), a.scale)
        try:
            if a.self_test:
                return self_test(sim)
            window(sim)
        finally:
            sim.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
