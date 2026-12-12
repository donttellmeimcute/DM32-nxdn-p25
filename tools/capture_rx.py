#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Record DM-32UV receiver state over a programming cable, one JSON object per line."""
import argparse
import json
from pathlib import Path
import re
import sys
import time


SECTIONS = {
    "dmr": ["core", "channel", "dmr", "dmr_call", "dmr_stats"],
    "t3": ["core", "channel", "dmr", "dmr_stats", "t3", "t3_roam"],
    "p25": ["core", "channel", "air", "p25", "p25_trunk"],
    "ysf": ["core", "channel", "ysf"],
    "fm": ["core", "channel"],
}
# Publish only RF and link counters. The same views also contain contact names, IDs and GPS.
FIELDS = frozenset("""
ms state rssi_dbm noise ch.mode ch.rx_hz ch.tx_hz dmr.built dmr.active dmr.cc dmr.ts
dmr.rmo dmr.repeater_up dmr.tx_error dmr.rx_cc dmr.rx_ts dmr.phase dmr.state dmr.hear_all dmr.codec dmr.modem_stalls
dmr.modem_stuck call.rx_ts_dropped call.rx_cc_dropped call.rx_crc_rejected
call.rx_calls call.rx_calls_played call.rx_voice_bursts call.rx_late_entries
call.rx_end_term call.rx_end_sync call.rx_end_fade call.rx_lost_frames call.tx_denied
call.tx_calls call.rx_in_tx call.rx_bs_in_tx call.tx_rpt_drops call.tx_wake_lost
dmr.underruns call.tx_underruns voice.tx_mic_peak voice.tx_mic_blocks
p25.begins p25.begin_fails p25.rx_calls p25.units p25.voice p25.voice_bad p25.voice_bits
p25.rx_chunks p25.lc_fail p25.es_fail p25v.frames p25v.in
airp.open airp.records airp.synced airp.halves airp.overruns airp.chunks airp.copy_restarts
p25t.state p25t.cc_hz p25t.voice_hz p25t.tdma_clock p25t.grants p25t.follows
p25t.enc_skip p25t.tdma p25t.no_iden p25t.cc_lost p25t.voice_lost p25t.untuned
voice.rx_in voice.rx_frames voice.rx_concealed voice.rx_lost voice.rx_silence
call.rx_enc_dropped call.rx_dup_dropped call.evq_overflows
t3.built t3.on t3.state t3.reg t3.confirmed t3.tscc_lcn t3.rx_hz t3.slot t3.cc
t3.header_cc t3.header_hw_ok t3.header_syndrome t3.last_rx_op t3.last_rx_slot t3.last_rx_age_ms t3.ticks t3.csbk t3.crc_bad t3.grants
t3.followed t3.unmapped t3.hunts t3.foreign t3.learned ysf.built ysf.dt ysf.dgid ysf.tx ysf.deny ysf.tx_dgid
ysf.tx_calls ysf.rx_calls ysf.frames ysf.tx_filler ysf.tx_underruns ysf.tx_syms
ysf.tx_pcm_fails ysf.begins ysf.begin_fails ysf.rx_chunks
""".split())


# Fixed-format counter lines in hrc_dmr_stats_line. Discard all other diagnostic text.
MODEM_LINES = (
    re.compile(r"b(?P<bursts>\d+)/(?P<ends>\d+) rx(?P<rf_rx>\d+) [RTAB-] L(?P<late>\d+)/(?P<last_late_us>\d+)"),
    re.compile(r"up w(?P<wake_max_us>\d+) u(?P<up_min_us>\d+)\.\.(?P<up_max_us>\d+) "
               r"g(?P<grid_max_us>\d+)/(?P<regridded>\d+) f(?P<first_retimed_us>\d+)"),
    re.compile(r"DMR (?:on|off)(?:\+cb)? tk(?P<ticks>\d+)"),
    re.compile(r"V(?P<voice>\d+) H(?P<headers>\d+) T(?P<terminators>\d+) I(?P<idle>\d+)"),
    re.compile(r"C(?P<csbk>\d+) D(?P<data>\d+) crc(?P<crc_errors>\d+) u(?P<unusable>\d+)/(?P<unlocked>\d+)"),
)


def modem_counters(lines):
    counters = {}
    for line in lines:
        for pattern in MODEM_LINES:
            match = pattern.fullmatch(line)
            if match:
                counters.update({name: int(value) for name, value in match.groupdict().items()})
                break
    return counters


def write_record(stream, record):
    stream.write(json.dumps(record) + "\n")
    stream.flush()


def record(link, mode, samples, stream, pause=time.sleep):
    version = link.version()
    if version.get("board") != "DM-32UV":
        raise ValueError("Expected a DM-32UV")
    head = {k: version[k] for k in ("board", "git", "git_time", "proto") if k in version}
    _, lines = link.diag()
    for line in lines:
        setup = re.search(r"\brf ([AB-])$", line)
        if setup:
            head["rf_setup"] = setup[1]
            polarity = re.search(r"\biqinv ([01])\b", line)
            if polarity:
                head["rx_iq_inverted"] = int(polarity[1])
            break
    if mode in ("dmr", "t3"):
        for line in lines:
            source = re.search(r"\bcal (factory|copy|none) iqinv [01] rf [AB-]$", line)
            if source:
                head["calibration"] = source[1]
            mod = re.fullmatch(r"txc \d+ mod ([0-9A-F]{4}) ([0-9A-F]{4})", line)
            if mod:
                head["mod_145"], head["mod_435"] = mod.groups()
    write_record(stream, {"device": head, "mode": mode})
    for i in range(samples):
        view = link.view(SECTIONS[mode])
        sample = {key: value for key, value in view.items() if key in FIELDS}
        # The raw chip counters distinguish no deframe from higher-level call filtering.
        # Only poll the longer diagnostic page at the boundaries of a capture.
        if mode in ("dmr", "t3", "fm") and (i == 0 or i == samples - 1):
            if i:
                _, lines = link.diag()
            if mode == "fm":
                for line in lines:
                    raw = re.fullmatch(r"rssi (\d+) nz (\d+) fm (\d+)", line)
                    if raw:
                        sample["rf"] = dict(zip(("rssi_raw", "noise_raw", "fm_noise"), map(int, raw.groups())))
                        break
            else:
                sample["modem"] = modem_counters(lines)
        write_record(stream, sample)
        if i + 1 < samples:
            pause(1)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=SECTIONS)
    parser.add_argument("output", type=Path)
    parser.add_argument("--port", required=True)
    parser.add_argument("--samples", type=int, default=60)
    parser.add_argument("--client-dir", type=Path)
    args = parser.parse_args()
    if args.samples < 1:
        parser.error("--samples must be positive")
    local = Path(__file__).resolve().parent
    origin = args.client_dir or (local if (local / "rfoundry_debug.py").is_file() else local.parent / "build/current/tools")
    sys.path.insert(0, str(origin))
    from rfoundry_debug import DebugLink, DebugLinkError
    try:
        with DebugLink(port=args.port) as link, args.output.open("x", encoding="utf-8") as stream:
            record(link, args.mode, args.samples, stream)
    except (DebugLinkError, OSError, ValueError) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
