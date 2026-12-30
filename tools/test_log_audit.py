"""Layer numbering and release command regressions for log_audit."""

import tempfile
import unittest
from pathlib import Path

from tools.analysis import log_audit


class LogAuditTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.session = Path(tmp.name) / "job.csv"
        self.peel = self.session.with_suffix(".peel.csv")

    def test_merged(self):
        self.session.write_text(
            "time_utc,layer,phase,wait_s,rel_v2,peel_layer,peel_s2_cmd_ds,"
            "peel_s2_deg,peel_brake_deg,peel_snap_fired,peel_repull_g,peel_pull_guard\n"
            "a,0,exposure,11.70,,1,0,0,0,0,0,0\n"
            "b,13,lift,,136,14,50,37,48,1,122,0\n"
            "c,716,lift,,136,717,0,0,0,0,834,1\n"
        )
        meta, rows = log_audit.load_log(str(self.session))
        self.assertEqual([r["layer"] for r in rows], [1, 14, 717])
        self.assertEqual(rows[0]["wait_s"], 11.70)
        self.assertEqual((rows[1]["rel_v2"], rows[1]["s2_cmd_ds"]), (136, 50))
        self.assertEqual(rows[1]["brake_deg"], 48)
        self.assertEqual(rows[2]["repull_g"], 834)
        self.assertIn("SECOND_PULL_GUARD: 1 layers (L 717)", log_audit.analyze_session(meta, rows)["anomalies"])

    def test_pair_and_late_release_result(self):
        self.session.write_text(
            "time_utc,layer,phase,dl_peak_g,wait_s\n"
            "a,0,exposure,,12\nb,1,wait,1000,\nc,1,exposure,,17\n"
        )
        self.peel.write_text("layer,peak_g,curve_flags\n1,1000,0\n2,800,6\n")
        for path in (self.peel, self.session):
            meta, rows = log_audit.load_log(str(path))
            self.assertEqual(len(rows), 2)
            self.assertEqual(rows[0]["dl_peak_g"], rows[0]["peak_g"])
            self.assertEqual(rows[1]["wait_s"], 17)
            self.assertNotIn("s2_cmd_ds", rows[0])
            self.assertEqual(len(log_audit.analyze_session(meta, rows)["anomalies"]), 2)

    def test_standalone(self):
        self.peel.write_text("layer,peak_g\n1,2300\n2,2100\n")
        _, rows = log_audit.load_log(str(self.peel))
        self.assertEqual([r["layer"] for r in rows], [1, 2])


if __name__ == "__main__":
    unittest.main()
