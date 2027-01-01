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

    def test_embedded_session_peel_columns(self):
        self.session.write_text(
            "time_utc,t_s,layer,phase,g,wait_s,wait_end,z_ret_mm,z_step_um,rel_v1,rel_v2,ret_v2,"
            "peel_layer,peel_active,peel_shortened,peel_kind,peel_peak_g,peel_peak_deg,peel_reb_end,"
            "peel_sep_deg,peel_geom_deg,peel_gate_deg,peel_stop_deg,peel_saved_deg,peel_brake_deg,"
            "peel_cfg_reb,peel_cfg_pmin,peel_cm2,peel_isl_cnt,peel_max_isl_cm2,peel_ymin,peel_ymax,"
            "peel_zones,peel_chord_mm,peel_mono,peel_max_cav_cm2,peel_tot_cav_cm2,peel_cav_cnt,"
            "peel_suction,peel_squish_g,peel_det_st,peel_peak_band_cm2,peel_new_area_cm2,"
            "peel_lim_eff,peel_auto_flags,peel_work_gdeg,peel_shape_r,peel_chatter_g,peel_curve_flags,"
            "peel_tilt_reason,peel_s2_cmd_ds,peel_s2_deg,peel_snap_fired,peel_snap_cmd_ds,"
            "peel_snap_deg,peel_repull_g,peel_pull_guard,peel_wait_bins\n"
            '"Wall-clock time of the row (printer clock) [3ds006s; 218.9x122.9mm; h=0; cs=1; cfw=V1.5.5; tilt=auto:Balanced; hz=40]",'
            + ",".join(['"desc"'] * 57) + "\n"
            # Intermediate 0.5 s row: peel_* columns all empty
            "2026-12-30 12:00:00.000,10.000,0,exposure,-5.0,1.2,settled,0.05,50,,,"
            + "," * 46 + "\n"
            # Peel summary row for layer 1 (0-based 0)
            "2026-12-30 12:00:05.000,15.000,0,drop,-120.0,,,,,30.0,136.0,60.0,"
            "1,1,1,sep,1450.0,22.5,35.0,31.0,28.0,45.0,56.0,84.0,52.0,35.0,350.0,"
            "18.50,3,11.20,0.12,0.78,255,42.5,0.61,2.40,3.10,2,2,980.0,0,8.20,1.50,"
            "2800,1,32000,92,15.0,0,SHORT_OK,90.0,32.0,1,136.0,46.0,0.0,0,980:700:450:280:160:90:50\n"
        )
        meta, rows = log_audit.load_log(str(self.session))
        self.assertEqual(meta["format"], "merged_session")
        self.assertIn("cfw=V1.5.5", meta["header_info"])
        self.assertIn("tilt=auto:Balanced", meta["header_info"])
        self.assertIn("hz=40", meta["header_info"])
        self.assertEqual(len(rows), 1)
        r = rows[0]
        self.assertEqual(r["layer"], 1)
        self.assertEqual(r["cm2"], 18.50)
        self.assertEqual(r["isl_cnt"], 3)
        self.assertEqual(r["max_isl_cm2"], 11.20)
        self.assertEqual(r["ymin"], 0.12)
        self.assertEqual(r["ymax"], 0.78)
        self.assertEqual(r["max_cav_cm2"], 2.40)
        self.assertEqual(r["tot_cav_cm2"], 3.10)
        self.assertEqual(r["cav_cnt"], 2)
        self.assertEqual(r["suction"], 2)
        self.assertEqual(r["tilt_reason"], "SHORT_OK")
        self.assertEqual(r["stop_deg"], 56.0)
        self.assertEqual(r["brake_deg"], 52.0)
        self.assertEqual(r["cfg_reb"], 35.0)
        self.assertIn("wb_stats", r)
        rep = log_audit.analyze_session(meta, rows)
        self.assertEqual(rep["peel"]["reasons"], {"SHORT_OK": 1})
        self.assertIn("SUCTION_CUP: 1 layers (L 1)", rep["anomalies"])

    def test_visc_columns_optional_and_parsed(self):
        self.peel.write_text(
            "layer,peak_g,cm2,visc_idx,visc_tail_ms\n"
            "1,2300,12.0,0.00,0\n"
            "2,2100,12.0,1.18,265\n"
        )
        _, rows = log_audit.load_log(str(self.peel))
        self.assertEqual(len(rows), 2)
        self.assertAlmostEqual(rows[0]["visc_idx"], 0.0)
        self.assertEqual(rows[0]["visc_tail_ms"], 0.0)
        self.assertAlmostEqual(rows[1]["visc_idx"], 1.18)
        self.assertEqual(rows[1]["visc_tail_ms"], 265.0)


if __name__ == "__main__":
    unittest.main()
