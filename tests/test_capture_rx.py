# SPDX-License-Identifier: GPL-3.0-or-later
import io
import json
import unittest
from tools.capture_rx import record


class Link:
    def version(self):
        return {"board": "DM-32UV", "git": "cafe", "serial": "private"}

    def diag(self):
        return 10, ["flash 852018 cal factory iqinv 0 rf B", "txc 128 mod 6B6B 4D4D", "txc 128 mod 0000 0000 private",
                    "DMR on+cb tk8", "C3 D2 crc7 u1/0", "private diagnostic"]

    def view(self, sections):
        assert "dmr_stats" in sections
        return {"ms": 25, "call.rx_calls": 2, "call.src_name": "private", "call.gps_lat": "private"}


class CaptureTest(unittest.TestCase):
    def test_rf_revision_and_selected_counters_only(self):
        stream = io.StringIO()
        delays = []
        record(Link(), "dmr", 2, stream, delays.append)
        head, first, second = map(json.loads, stream.getvalue().splitlines())
        self.assertEqual(head["device"], {"board": "DM-32UV", "git": "cafe", "rf_setup": "B", "rx_iq_inverted": 0,
                                          "calibration": "factory", "mod_145": "6B6B", "mod_435": "4D4D"})
        self.assertEqual(first, {"ms": 25, "call.rx_calls": 2, "modem": {
            "ticks": 8, "csbk": 3, "data": 2, "crc_errors": 7, "unusable": 1, "unlocked": 0}})
        self.assertEqual(first, second)
        self.assertEqual(delays, [1])

    def test_tx_timing_and_p25_do_not_publish_station_identity(self):
        class TimingLink(Link):
            def diag(self):
                return 1, ["b16/16 rx48 R L2/4", "up w10 u15..20 g8/2 f0", "b123/11 rx1 R L0/1 private"]

            def view(self, sections):
                if "p25" in sections:
                    assert "air" in sections and "p25_trunk" in sections
                    return {"p25.begin_fails": 1, "p25t.tdma_clock": 0, "p25t.src": "private"}
                return {"call.tx_underruns": 5, "voice.tx_mic_peak": 12, "dmr.tx_alias": "private"}

        for mode in ("p25", "dmr"):
            data = io.StringIO()
            record(TimingLink(), mode, 1, data)
            self.assertNotIn("private", data.getvalue())
            item = json.loads(data.getvalue().splitlines()[1])
            if mode == "dmr":
                self.assertEqual(item["modem"]["bursts"], 16)
                self.assertEqual(item["modem"]["regridded"], 2)
                self.assertEqual(item["call.tx_underruns"], 5)
            else:
                self.assertEqual(item, {"p25.begin_fails": 1, "p25t.tdma_clock": 0})

    def test_tier3_filters_station_identity_and_payloads(self):
        class Tier3Link(Link):
            def view(self, sections):
                assert "t3" in sections and "t3_roam" in sections
                return {"t3.header_hw_ok": "1", "t3.header_cc": "11", "t3.header_syndrome": "42405", "t3.state": "hunt", "t3.csbk": "0", "t3.own_id": "private",
                        "t3.last_tx": "private", "t3.crc_bad": "9"}

        out = io.StringIO()
        record(Tier3Link(), "t3", 1, out)
        sample = json.loads(out.getvalue().splitlines()[1])
        self.assertEqual(sample["t3.crc_bad"], "9")
        self.assertEqual(sample["t3.header_syndrome"], "42405")
        self.assertNotIn("private", out.getvalue())
