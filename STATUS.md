# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.4.5` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,360/1,360 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **Tooltips (Tilt Control, Nameplate Tab, Quick Features) & EFC guide rewrite (`04_force.html`, `05_files_sys.html`, `07_expo_flex.js`, `08_layout_cal.js`, `11_cards_ux.js`):** added `#sgtip` tooltips for all Tilt Control settings/tabs/buttons, replaced native `title` on `#callbl` with `FEATURE_TIPS` (+ `#callblsz`), added `label[for]` hover binding, added delegated `data-tip-t`/`data-tip-d` tooltips for all Quick Features modes/switches/notes, and rewrote `EFC_GUIDES[0]` (`Stage 1` / `Stage 2` copy) (`node --check`, `build_www.py --check` OK).
- **Overview force smoothing & CS1237 glitch label (`01_core.js`, `11_cards_ux.js`):** added adaptive ≤10-sample (0.6 s window) display averaging + `±0.2 g` zero deadband for `#g` (snaps instantly on ramps/peels; raw/chart/CSV untouched) and renamed `CRC err` → `Glitch rej` with `%` rate on CS1237 targets (12K/M5U); updated `#gdiagpill` tooltip (`node --check`, `build_www.py --check` OK).
- **Fix Jim Tcl `file delete -force` bug (`sgwebd.tcl`, `05_settings.js`):** replaced all 9 `file delete -force` calls with `file delete` (Jim Tcl 0.80 treated `delete` as a filename and silently failed via `catch`, leaving `cloud_enable`/`telnet_enable`/`CAL_SKIP` on disk), added flag-removal verification in `cloud_set`/`telnet_set`, and noted restart-to-drop-sessions in the Cloud toast (`build_www.py --check` OK).
- **Release V1.4.5 (`v1.4.5`):** bumped `VERSION`, added `docs/img/telemetry_inspector.png`, built & verified all 6 `RELEASE=1` WebGUI update bundles (`s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B`) + `MD5SUMS`, published GitHub Release and Pages OTA mirror.
- **Telemetry `Duration` = print time (`13_telemetry.js`):** added `printDurationInfo()`/`updateDurKpi()` (live + replay) so `Duration` measures from layer 0 start to final non-`settle` row (matching Overview `ELAPSED`; full session span shown in tooltip); verified A/B logs (`20261220_183332` vs `20261220_213641`) confirming DW overhaul removed premature L20/L23 stops and tightened L15–L43 residual drift (`10.8 → 8.1 g/s`).
- **EFC boot persistence fix (`sgefc.c`):** gated `efc_load()` on `csvdir_ready()` with `efc_loaded` retry in `sgefc_tick()` (and marked loaded on `efc` commands) so Elephant Foot Compensation stays enabled across printer reboots/power cycles once `/media/mmcblk0p2` mounts (`s4u12k_revB` `AA=1` 0 warnings).
- **Shared `SGChartFx` renderer + persisted chart toggle pills & active tab (`02_chart.js`, `08_layout_cal.js`, `13_telemetry.js`, `04_force.html`, `05_files_sys.html`, `02_cards.css`, `11_cards_ux.js`):** extracted single-source-of-truth canvas effects, renamed `DL max`/`DL limit` → `Peel Limit` (synced `#cdl`/`#teldl`), added synced `Force Fill` (`#cfill`/`#telfill`) and Telemetry-only `Markers` (`#telmm`, off by default), styled `.hsw.stgsw` as capsule pills with `:has(input:checked)` highlight, persisted all Telemetry bar toggles and active nav tab (`localStorage` `sgTab`, with Telemetry auto-init on boot) + `#sgtip` tooltips (`node --check`, `build_www.py --check`, `audit_gui.py` OK).
- **Dynamic Wait algorithm & `#dwcard` overhaul (`sgwait.c`, `sgwebd.tcl`, `04_force.html`, `04_heat_wait.js`, `11_cards_ux.js`):** fixed `wc.wrote` restore/saved bug, `wlock` sync, `settle_diff()` underflow, and `0.5` validation floor; upgraded `settle_grad()` to 3-subwindow drift + `2.25×` apex curvature (with trimmed-RMS fallback) + 2-tick debounce, area-jump `min_eff` guard, EMA+area-jump Wait & Heat trigger, noise-floor tracking (`nf`), and net `saved` vs slicer; exposed `#dwon` + live progress/cooling strip + noise-floor warning + `g/s` readout + `Fast/Balanced/Thick` presets + stepped early/normal ceiling line + `#sgtip` tooltips (`s4u12k_revB` `AA=1` 0 warnings, `build_www.py --check` + `audit_gui.py` OK).

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `~860 KB` free (was `776 KB`); `cfw_update.sh` checks `(delta + max_file)/1024 + 128 KB`. If packaged `index.html` (currently `604 KB` minified) or any bundle grows near the limit, **notify the user first** with the best fix (e.g. moving static WebGUI assets to `/media/mmcblk0p2/sgweb/`, `214 MB` free).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Live print on `192.168.1.42` after power cycle: verify `640×360` preview, `chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, Resin Profile `UV %`.
2. Package 6-target release bundles only when explicitly requested.
