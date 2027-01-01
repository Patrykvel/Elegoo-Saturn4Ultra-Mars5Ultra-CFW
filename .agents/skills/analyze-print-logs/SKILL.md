---
name: analyze-print-logs
description: Pull and analyze printer logs (sglog/, peel_log.csv, LEVELS.csv, chitu logs, /api/diag bundles, FPGADUMP captures) to debug peel, lift, wait, vat guard, leveling, CS1237 glitches, LCD/RLE, or UV fan behavior.
---

# Print Log & Telemetry Diagnostics

Pull logs from the printer (read-only) or inspect a user-submitted `/api/diag` bundle, and analyze them with the scripts in `tools/analysis/`.

## Step 1 — Obtain Logs

### A. Pull from Local Test Printer (Requires User Approval)

- **Key-only SSH alias (`s4u12k` → `root@192.168.1.42`, passwordless, preferred for single-file pulls):** stream files with `ssh s4u12k 'cat /media/mmcblk0p2/sglog/<file>' > local_file` (never use `scp` — Dropbear/BusyBox on the printer has no `sftp-server`/`scp`).
- **Full directory sync over telnet (`tools/pull_sglog.sh`, outside sandbox):** never store `TPW` in any file.

```bash
TPW=<pw> tools/pull_sglog.sh 192.168.1.42
```

- Pass `-c` only if raw captures (`sgcap/`, several MB) are needed.
- Output is verified by MD5 and extracted into `backups/sglog/sglog/` (git-ignored).
- **Power-loss split logs:** if a print resumed after a power cut (`boot<N>_<name>`), pull both chronological chunks, stitch them in layer order before calibrating, and note any missing layer gap.
- To inspect `chitu` app logs (`/media/mmcblk0p2/log`, `log1`, `log2`) or current mod state:
  ```bash
  ssh s4u12k 'tail -n 120 /media/mmcblk0p2/log; ls -lt /media/mmcblk0p2/sglog/ | head -15'
  ```

### B. User-Submitted `/api/diag` Bundle (GitHub Issues / Remote Triage)

Users can download a redacted diagnostic bundle directly from the WebGUI (`GET /api/diag`). Inspect its `live.json`, `TARGET`, `VERSION`, settings files, `LEVELS.csv`, `peel_log.csv`, and redacted `chitu` app logs before asking for further captures. If adding fields to `/api/diag`, verify redaction with `python3 -m unittest tools/test_diag_redaction.py`.

## Step 2 — Run Targeted Analysis Scripts (Sandboxed)

**Always start with the one-shot automatic log auditor** (token-efficient ~35-line digest covering thermal, wait, squish/viscosity decay `t½` & `r500`, peel/DL/tilt, Z-bands, anomalies, and multi-log comparison):

```bash
python3 tools/analysis/log_audit.py <session.csv[.gz] | peel_log.csv[.gz]> [log2 ...]
# Zoom into a specific layer range when an alert fires:
python3 tools/analysis/log_audit.py --layers 1:50 <session.csv>
# Simulate Full Auto v1 -> Physics v2 across one or more logs (preset 0=Delicate, 1=Balanced, 2=Tough):
python3 tools/analysis/log_audit.py --sim --preset 1 <log1.csv[.gz]> [log2 ...]
# Generate self-contained interactive 2D + 3D waterfall HTML report:
python3 tools/analysis/log_audit.py --html backups/audit.html --sim <session.csv[.gz]>
```

- **Tilt Sim Lab (`/home/patryk/tilt-sim-lab/`):** for closed-loop A/B audits across physics scenarios (`calibrated`, `thin`, `std`, `viscous_cold`, `stretched_fep`, `slow_gauge`) use `sim.audit` / `sim.comparison`; for ML retraining/tests use `/home/patryk/tilt-sim-lab/.venv/bin/python` (system `python3` has no `numpy`). Note that CSV-only `sim.audit` lacks 3D `sealed_cav_cm2` (`.goo` slices have it), and `ml_virtual_12k_40hz` can predict speed-independent low-Z forces — always judge regressions against the 6 physics plant scenarios.

Then drill down with specialized scripts in `tools/analysis/` only if needed:

- **Dynamic Tilt / Peel (`sgpeel.c`, `sgtilt.c`, `sgauto.h`):**
  - Inspect `peel_log.csv` and run `python3 tools/analysis/peel_report.py <csv>`.
  - Check: `peak_min` vs submerged-plate buoyancy floor (`base_g`), `sec_pull` triggers (viscous drag spikes from `vfast`), `reb_lost` rebound-loss braking hold, travel beyond the gate (`stop_deg - gate_deg`, interpret with `tilt_reason`), `long_single` `vfast` guard, `support_neck` (`SGAUTO_F_NECK_GUARD`), 18 `tilt_reason` codes, and geometry gate (`cm2`, `max_island_cm2`, `ymin`, `ymax`, `zones`).
- **Dynamic Lift (`sgdl.c`):**
  - Run `python3 tools/analysis/dl_report.py <csv>`.
  - Check the CSV header first. Match session N to peel N+1. Read `reb_end` as a percentage and `rel_v2` as the planned limit. Check `s2_cmd_ds`, `snap_fired`, `repull_g` and `pull_guard` when available. Measure brake travel only from a positive `brake_deg` to `stop_deg` on a shortened stroke. See [Full Auto tracing](../../../docs/ARCHITECTURE.md#tracing-a-layer-through-full-auto).
  - Verify negative peel axis limits, `vfast` drag spike isolation, static-adhesion anti-windup (`aw_active`), and Full Auto (`dl_ctl_update_auto`/`dl_ctl_geom_auto`) vs Manual (`dl_ctl_update`/`dl_ctl_geom_cav`) behavior.
- **Dynamic Wait & Settling (`sgwait.c`):**
  - Run `python3 tools/analysis/settle_rules_cmp.py` / `waitrec.py` / `waituntil.py` or inspect per-layer wait columns in the session CSV.
  - Check whether OLS + `rms_rate` settled cleanly or hit `Max wait`.
- **CS1237 Strain Gauge & 16K 40 Hz (`sgtap.c`, `sglog.c`, `cs1237_fix.ko`):**
  - On 12K/M5U: check whether `cs1237_fix.ko` (IRQ-safe driver patch) is loaded, whether `cs1237_raw_mode` is active, and look for single/multi-sample spikes (`|delta| > 200000` raw ADC counts) against the 2-stage ramp-aware hold-off + recursive `median3` filter.
  - On 16K: check stock 5 Hz vs `GAUGE40` 40 Hz sampling cadence and UART framing.
- **Z-Axis, Vat Debris Guard & Bed Leveling (`sgzmon.c`, `sgvat.c`, `sglevel.c`):**
  - Inspect `LEVELS.csv` (`zero_machine` vs learned `Z_base` median) and `LEVEL_CAL.txt` for corner deltas, Flex Plate offset (`3 mm` vs `6 mm`), false trips during 16K pre-print `HEAT` phase, or `lvlprobe` abort codes.
- **LCD / SPI / RLE (`sgspi.c`, `sgmx.c`, `sgefc.c`, `sglayer.c`):**
  - For dry-run captures (`DRYRUN` + `FPGATRACE`/`FPGADUMP`), inspect with `python3 tools/analysis/fpga_trace.py` and `python3 tools/analysis/fpga_layer_dump.py` (see `rle-display-pipeline`).
- **UV Fan / Post-Print Behavior (`sgfan.c`, `sglog.c`):**
  - Cross-check `last layer` / `print complete` / `rtm_machine_status_unregister` timestamps in `chitu` app logs against fan PWM state.

## Step 3 — Report Findings & Map to Code

Summarize concisely for the user:
1. Exact print session / layer range and observed symptom (with numbers: grams, ms, mm, deg).
2. Root cause mapped to the specific C module and function (`sgauto.h`, `sgpeel.c`, `sgwait.c`, `sgdl.c`, `sgcurve.h`, `sgheat_ctl.h`, `sgvat.c`, `sglevel.c`, `sglog.c`, `sgfan.c`, `sgefc.c`, `sglayer.c`).
3. Recommended parameter or code change, plus whether a host unit test (`sgautotest.c`, `sgpeeltest.c`, `sgdltest.c`, `sgcurvetest.c`, `sgheattest.c`, `sglayertest.c`, `sgefctest.c`, `sgxytest.c`) can reproduce it before deploying via `live-deploy`.
