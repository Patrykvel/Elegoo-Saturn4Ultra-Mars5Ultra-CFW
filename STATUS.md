# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.4.0` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,360/1,360 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **Dynamic Wait bugfixes & cleanup (`sgwait.c`, `sgwebd.tcl`, `04_heat_wait.js`):** added explicit `wc.wrote` flag (fixes restoring `P+W_WAIT` and `wstat.saved` when `wc.written == 0`), guarded `wset`/`wearly`/`w_bot`/`w_bot_file`/`w_prev_s` under `wlock`, fixed `settle_diff()` `uint64_t` underflow, raised `settle_grad()` floor to `max(3, 3*win)` with trimmed RMS (drops single largest outlier for `n>=6`) + 2-tick (100 ms) settle debounce, aligned `valid_wait` min to `0.5` in `sgwebd.tcl`/`sgwait_min2_cmd`, removed dead `if (wc.ovd && !wov.on)` branch, and switched `dirtyW`/`dwapply` to `parseDec`+`Number.isFinite` (`s4u12k_revB` `AA=1` 0 warnings, `build_www.py --check` + `node --check` OK).
- **Telemetry 4-state DL/Auto-Slow, 4K PNG, Y-axis tooltips, `t_ms` layer timing & `deploy_live.py` pacing:** replaced binary `SLOWED`/`ACTIVE` with 4 color-coded states (`SLOWING ↓`/`HOLDING`/`RAMPING ↑`/`FULL SPEED`) and cut-only anomalies, added 4K UHD `Export PNG` with legends/descriptions, `#sgtip` Y-axis scale hover tooltips + axis highlight, renamed `SP Stop`/`Sep Angle` → `Stop Angle`/`Peel Angle`, added 1 ms `t_ms` hardware tilt-start timestamp to `peel_log.csv`/`.peel.csv` (`sgtilt.c` + `13_telemetry.js`, `s4u12k_revB` `AA=1` 0 warnings), and fixed `deploy_live.py` PTY pacing.
- **Telemetry Live 4 Hz / 40 Hz polish + EFC L0 pre-swap guard:** fixed `11_cards_ux.js` TDZ boot crash (`tipTarget` before init), wired Telemetry Live to 4 Hz `live.json` + 40 Hz RAM overlay (`<=6 min`), fixed `peel_log.csv` 1-based pairing & live refresh, quantized live X-axis (zero flicker), fixed `Stages` shading `ph` shadow bug, added hover-glow legends, carry-forward step curves, `Light Peel` vs `No-Peel Alert` (`>=1.5 cm²`), and moved `sgefc.c` `W_WAIT` guard before `efc_prepare_frame()` with Stage 2 fallback for L0 (`s4u12k_revB` `AA=1` built with 0 warnings; 278-layer live print verified).
- **Touchscreen Confirm dialog sync & remote dismiss:** added `GET /api/popup` (`/dev/fb0` single-button green Confirm modal check) and `POST /api/popup/dismiss` (`/dev/input/event0` touch tap, 260 ms hold > `U_DEF_PRINT`) in `sgwebd.tcl`, plus `#alertdlg` / `#popbar` UI with **Confirm & dismiss on printer** button and `#sgtip` tooltips in WebGUI; verified live on `192.168.1.42` (`Stop printing` dialog).
- **EFC inside-out 2-Stage + Files & Exposure cross-column DnD:** switched 2-Stage EFC (`sgefc.c`) to Core-first → Edge-second (pre-swaps eroded core during Wait Before Print with short-wait `W_WAIT` guard, restores unmodified SPI stream for Stage 2), updated WebGUI guide/tooltip, and unlocked cross-column card drag-and-drop with `sgCols` persistence in Files & Exposure (`11_cards_ux.js`, `03_layout.css`).

## Known Gaps
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Live print on `192.168.1.42` after power cycle: verify `640×360` preview, `chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, Resin Profile `UV %`.
2. Package 6-target release bundles only when explicitly requested.
