# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.4.6` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,360/1,360 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **Fix EFC 6-zone calibration `.goo` bug (#12) & shared Resin Profile `bot`/`trans` layers (`sgexpo.c`, `sgwebd.tcl`, `12_calibration.js`, `07_expo_flex.js`, `03_tuning.html`, `11_cards_ux.js`):** fixed double `/ 1000` and missing `row.um` → `row.t` in `efcResolveParams()`/`buildEfcCalibrationGOO()`, split bottom vs normal wait, extended Resin Profile rows with optional `bot_layers`/`trans_layers` (backwards-compatible 8-col format, blank defaults `4`/`6`) shared by Exposure Calibration Studio & EFC 6-zone generator, and added EFC `#efccalbot`/`#efccaltrans` steppers, live `#efccalrp` profile/fallback banner, and fallback confirmation dialog (`s4u12k_revB` `AA=1` 0 warnings, `build_www.py --check`, `audit_gui.py`, 6/6 unit tests OK).
- **16K 5 Hz ↔ 40 Hz WebGUI toggle & stock-restore guard (`V1.4.6`, `gauge_mode.sh`, `stock_restore.sh`, `sgwebd.tcl`, `05_files_sys.html`, `05_settings.js`, `03_api.js`, `10_mach_ui.js`, `11_cards_ux.js`, `build_mod.sh`):** bundled 16K-only `gauge_5hz.bin`/`gauge_40hz.bin` templates (`~32 KB`), added password-confirmed `#gmodesw` toggle with monotonic header version + date auto-bumping (`GAUGE_VER` high-water mark), audited & hardened `stock_restore.sh` (hard-blocks stock restore with dedicated popup if 40 Hz is active on disk or live sensor is still ≥ 12 Hz pending power cycle; allows `"heat":null` on heater printers & ±1 s clock skew), verified host tests + `build_www.py --check` + `audit_gui.py`, and built `out/v146_16k_revB_normal/cfw_update_s4u16k_revB.tar.gz`.
- **Dynamic Wait presets & Balanced defaults (`04_heat_wait.js`, `04_force.html`, `sgwait.c`):** rescaled `DW_PRESETS` to real 40 Hz CS1237 behavior (`Fast`: `3.50 g / 0.5 s = 7.00 g/s`, `0.5–30 s`, early `15`: `7.00 g`, `1.5–20 s`; `Balanced` [default]: `3.50 g / 1.0 s = 3.50 g/s`, `1.0–45 s`, early `20`: `7.00 g`, `2.0–25 s`; `Thick`: `3.50 g / 1.5 s = 2.33 g/s`, `2.0–60 s`, early `25`: `7.50 g`, `3.0–35 s`), synced C/JS defaults to `Balanced`, and prevented `#dwgrate` wrapping (`node --check`, `build_www.py --check`, `s4u12k_revB` `AA=1` 0 warnings OK).
- **Tooltips (Tilt Control, Nameplate Tab, Quick Features) & EFC guide rewrite (`04_force.html`, `05_files_sys.html`, `07_expo_flex.js`, `08_layout_cal.js`, `11_cards_ux.js`):** added `#sgtip` tooltips for all Tilt Control settings/tabs/buttons, replaced native `title` on `#callbl` with `FEATURE_TIPS` (+ `#callblsz`), added `label[for]` hover binding, added delegated `data-tip-t`/`data-tip-d` tooltips for all Quick Features modes/switches/notes, and rewrote `EFC_GUIDES[0]` (`Stage 1` / `Stage 2` copy) (`node --check`, `build_www.py --check` OK).
- **Overview force smoothing & CS1237 glitch label (`01_core.js`, `11_cards_ux.js`):** added adaptive ≤10-sample (0.6 s window) display averaging + `±0.2 g` zero deadband for `#g` (snaps instantly on ramps/peels; raw/chart/CSV untouched) and renamed `CRC err` → `Glitch rej` with `%` rate on CS1237 targets (12K/M5U); updated `#gdiagpill` tooltip (`node --check`, `build_www.py --check` OK).

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `~860 KB` free (was `776 KB`); `cfw_update.sh` checks `(delta + max_file)/1024 + 128 KB`. If packaged `index.html` (currently `604 KB` minified) or any bundle grows near the limit, **notify the user first** with the best fix (e.g. moving static WebGUI assets to `/media/mmcblk0p2/sgweb/`, `214 MB` free).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Live print on `192.168.1.42` after power cycle: verify `640×360` preview, `chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, Resin Profile `UV %`.
2. Package 6-target release bundles only when explicitly requested.
