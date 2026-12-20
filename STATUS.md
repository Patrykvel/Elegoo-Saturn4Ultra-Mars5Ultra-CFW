# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.4.0` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,360/1,360 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **Shared `SGChartFx` renderer + persisted chart toggle pills & active tab (`02_chart.js`, `08_layout_cal.js`, `13_telemetry.js`, `04_force.html`, `05_files_sys.html`, `02_cards.css`, `11_cards_ux.js`):** extracted single-source-of-truth canvas effects, renamed `DL max`/`DL limit` → `Peel Limit` (synced `#cdl`/`#teldl`), added synced `Force Fill` (`#cfill`/`#telfill`) and Telemetry-only `Markers` (`#telmm`, off by default), styled `.hsw.stgsw` as capsule pills with `:has(input:checked)` highlight, persisted all Telemetry bar toggles and active nav tab (`localStorage` `sgTab`, with Telemetry auto-init on boot) + `#sgtip` tooltips (`node --check`, `build_www.py --check`, `audit_gui.py` OK).
- **Dynamic Wait algorithm & `#dwcard` overhaul (`sgwait.c`, `sgwebd.tcl`, `04_force.html`, `04_heat_wait.js`, `11_cards_ux.js`):** fixed `wc.wrote` restore/saved bug, `wlock` sync, `settle_diff()` underflow, and `0.5` validation floor; upgraded `settle_grad()` to 3-subwindow drift + `2.25×` apex curvature (with trimmed-RMS fallback) + 2-tick debounce, area-jump `min_eff` guard, EMA+area-jump Wait & Heat trigger, noise-floor tracking (`nf`), and net `saved` vs slicer; exposed `#dwon` + live progress/cooling strip + noise-floor warning + `g/s` readout + `Fast/Balanced/Thick` presets + stepped early/normal ceiling line + `#sgtip` tooltips (`s4u12k_revB` `AA=1` 0 warnings, `build_www.py --check` + `audit_gui.py` OK).
- **Strain-gauge calibration wizard polish (`08_layout_cal.js`):** replaced raw mean/`sd` with 15% trimmed mean + MAD robust σ (CS1237 spike resistant), scaled stability threshold by `|k|` (`1.5 g`, clamped 80–400 raw), switched weight input parsing to `parseDec`, rejected any duplicate weight pair, and added dry-plate reminder in Step 2 (`build_www.py --check` + `node --check` OK).
- **Telemetry 4-state DL/Auto-Slow, 4K PNG, Y-axis tooltips, `t_ms` layer timing & `deploy_live.py` pacing:** replaced binary `SLOWED`/`ACTIVE` with 4 color-coded states (`SLOWING ↓`/`HOLDING`/`RAMPING ↑`/`FULL SPEED`) and cut-only anomalies, added 4K UHD `Export PNG` with legends/descriptions, `#sgtip` Y-axis scale hover tooltips + axis highlight, renamed `SP Stop`/`Sep Angle` → `Stop Angle`/`Peel Angle`, added 1 ms `t_ms` hardware tilt-start timestamp to `peel_log.csv`/`.peel.csv` (`sgtilt.c` + `13_telemetry.js`, `s4u12k_revB` `AA=1` 0 warnings), and fixed `deploy_live.py` PTY pacing.
- **Telemetry Live 4 Hz / 40 Hz polish + EFC L0 pre-swap guard:** fixed `11_cards_ux.js` TDZ boot crash (`tipTarget` before init), wired Telemetry Live to 4 Hz `live.json` + 40 Hz RAM overlay (`<=6 min`), fixed `peel_log.csv` 1-based pairing & live refresh, quantized live X-axis (zero flicker), fixed `Stages` shading `ph` shadow bug, added hover-glow legends, carry-forward step curves, `Light Peel` vs `No-Peel Alert` (`>=1.5 cm²`), and moved `sgefc.c` `W_WAIT` guard before `efc_prepare_frame()` with Stage 2 fallback for L0 (`s4u12k_revB` `AA=1` built with 0 warnings; 278-layer live print verified).

## Known Gaps
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Live print on `192.168.1.42` after power cycle: verify `640×360` preview, `chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, Resin Profile `UV %`.
2. Package 6-target release bundles only when explicitly requested.
