---
name: analyze-print-logs
description: Pull and analyze printer logs (sglog/, peel_log.csv, LEVELS.csv, chitu logs, /api/diag bundles, FPGADUMP captures) to debug peel, lift, wait, vat guard, leveling, CS1237 glitches, LCD/RLE, or UV fan behavior.
---

# Print Log & Telemetry Diagnostics

Pull logs from the printer (read-only) or inspect a user-submitted `/api/diag` bundle, and analyze them with the scripts in `tools/analysis/`.

## Step 1 — Obtain Logs

### A. Pull from Local Test Printer (Requires User Approval)

Never store `TPW` in any file. Pull `/media/mmcblk0p2/sglog/` via `tools/pull_sglog.sh` (outside sandbox, needs LAN access):

```bash
TPW=<pw> tools/pull_sglog.sh 192.168.1.42
```

- Pass `-c` only if raw captures (`sgcap/`, several MB) are needed.
- Output is verified by MD5 and extracted into `backups/sglog/sglog/` (git-ignored).
- To inspect `chitu` app logs (`/media/mmcblk0p2/log`, `log1`, `log2`) or current mod state:
  ```bash
  TPW=<pw> python3 tools/tsh.py 192.168.1.42 'tail -n 120 /media/mmcblk0p2/log; ls -lt /media/mmcblk0p2/sglog/ | head -15'
  ```

### B. User-Submitted `/api/diag` Bundle (GitHub Issues / Remote Triage)

Users can download a redacted diagnostic bundle directly from the WebGUI (`GET /api/diag`). Inspect its `live.json`, `TARGET`, `VERSION`, settings files, `LEVELS.csv`, `peel_log.csv`, and redacted `chitu` app logs before asking for further captures. If adding fields to `/api/diag`, verify redaction with `python3 -m unittest tools/test_diag_redaction.py`.

## Step 2 — Run Targeted Analysis Scripts (Sandboxed)

Use the existing Python tools in `tools/analysis/` before writing ad-hoc scripts:

- **Dynamic Tilt / Peel (`sgpeel.c`, `sgtilt.c`):**
  - Inspect `peel_log.csv` and run `python3 tools/analysis/peel_report.py <csv>`.
  - Check: `peak_min` vs submerged-plate buoyancy floor (`base_g`), `sec_pull` triggers (viscous drag spikes from `vfast`), `reb_lost` rebound-loss braking hold, `chord_mm` / `mono`, release angle (`≥20°` past peak, `≥15%` rebound), and geometry gate (`cm2`, `ymin`, `ymax`, `zones`).
- **Dynamic Lift (`sgdl.c`):**
  - Run `python3 tools/analysis/dl_report.py <csv>`.
  - Verify negative peel axis limits, `vfast` drag spike isolation, and lift height adaptation.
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
2. Root cause mapped to the specific C module and function (`sgpeel.c`, `sgwait.c`, `sgdl.c`, `sgvat.c`, `sglevel.c`, `sglog.c`, `sgfan.c`, `sgefc.c`).
3. Recommended parameter or code change, plus whether a host unit test (`sgpeeltest.c`, `sgdltest.c`, `sgefctest.c`, `sgxytest.c`) can reproduce it before deploying via `live-deploy`.
