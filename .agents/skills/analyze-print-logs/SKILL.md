---
name: analyze-print-logs
description: >-
  Pull and diagnose strain-gauge CSV logs, peel_log.csv, LEVELS.csv, and chitu
  application logs from the printer (/media/mmcblk0p2/sglog/ and log1/log2) to
  troubleshoot Dynamic Tilt, Dynamic Lift, Dynamic Wait, CS1237 glitches, or UV
  fan behavior. Use when the user asks to inspect print logs, tune peel/wait
  parameters, or debug an anomaly from a real print.
---

# Print Log & Telemetry Diagnostics

Pull logs from the printer (read-only) and analyze them with the scripts in `tools/analysis/`.

## Step 1 — Pull Logs from Printer (Requires User Approval)

Never store `TPW` in any file. Pull `/media/mmcblk0p2/sglog/` via `tools/pull_sglog.sh` (`BypassSandbox: true`):

```bash
TPW=<pw> tools/pull_sglog.sh 192.168.1.42
```

- Pass `-c` only if raw captures (`sgcap/`, several MB) are needed.
- Output is verified by MD5 and extracted into `backups/sglog/sglog/` (git-ignored).
- To inspect `chitu` app logs (`/media/mmcblk0p2/log`, `log1`, `log2`) or current mod state:
  ```bash
  TPW=<pw> python3 tools/tsh.py 192.168.1.42 'tail -n 120 /media/mmcblk0p2/log; ls -lt /media/mmcblk0p2/sglog/ | head -15'
  ```

## Step 2 — Run Targeted Analysis Scripts (Sandboxed)

Use the existing Python tools in `tools/analysis/` before writing ad-hoc scripts:

- **Dynamic Tilt / Peel (`sgpeel.c`, `sgtilt.c`):**
  - Inspect `peel_log.csv` and run `python3 tools/analysis/peel_report.py <csv>`.
  - Check: `peak_min` vs submerged-plate buoyancy floor (`base_g`), `sec_pull` triggers (viscous drag spikes from `vfast`), release angle (`≥20°` past peak, `≥15%` rebound), and geometry gate (`cm2`, `ymin`, `ymax`, `zones`).
- **Dynamic Lift (`sgdl.c`):**
  - Run `python3 tools/analysis/dl_report.py <csv>`.
  - Verify negative peel axis limits and lift height adaptation.
- **Dynamic Wait & Settling (`sgwait.c`):**
  - Run `python3 tools/analysis/settle_rules_cmp.py` / `waitrec.py` / `waituntil.py` or inspect per-layer wait columns in the session CSV.
  - Check whether OLS + `rms_rate` settled cleanly or hit `Max wait`.
- **CS1237 Strain Gauge Glitches (12K / M5U, `sgtap.c` / `sglog.c`):**
  - Look for single-sample or multi-sample spikes (`|delta| > 200000` raw ADC counts) and verify the 2-stage ramp-aware hold-off + recursive `median3` filter behavior.
- **Z-Axis & Leveling (`sgzmon.c`):**
  - Inspect `LEVELS.csv` for drift, Flex Plate offset (`3 mm` vs `6 mm`), or unexpected Z stops.
- **UV Fan / Post-Print Behavior (`sgfan.c`, `sglog.c`):**
  - Cross-check `last layer` / `print complete` / `rtm_machine_status_unregister` timestamps in `chitu` app logs against fan PWM state.

## Step 3 — Report Findings & Map to Code

Summarize concisely for the user:
1. Exact print session / layer range and observed symptom (with numbers: grams, ms, mm, deg).
2. Root cause mapped to the specific C module and function (`sgpeel.c`, `sgwait.c`, `sgdl.c`, `sglog.c`, `sgfan.c`).
3. Recommended parameter or code change, plus whether a host unit test (`sgpeeltest.c` / `sgdltest.c`) can reproduce it before deploying via `live-deploy`.
