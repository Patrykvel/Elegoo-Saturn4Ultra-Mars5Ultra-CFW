# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.4.6` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,360/1,360 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **`BUNDLE_ONLY=1` lightweight WebGUI bundle mode (`tools/build_mod.sh`, `.agents/skills/release-fleet/SKILL.md`):** added `BUNDLE_ONLY=1` to build only `cfw_update_<target>.tar.gz` + `MD5SUMS` (skips `fakeroot`, UBIFS, `ChituUpgrade.bin`, and unpack verify; refuses `GAUGE40!=0`; verified 100% `FILES.md5` and tar mode/path parity on `s4u16k_revA`).
- **Telemetry print-complete stop, tail trim, cohesive file picker, Delete button & drop Z Retract (`sglog.c`, `05_files_sys.html`, `03_layout.css`, `13_telemetry.js`, `11_cards_ux.js`):** closed CSV logging session immediately on `"print complete"`, trimmed trailing post-print `settle` tails (>10 s) on replay logs, removed duplicate `zret` (`Z Retract`) series from Telemetry chart/preset, restyled `#teljob` inside a cohesive `.tel-srcbar` toolbar with theme-aware CSS chevron and added `#teldel` (`POST /api/logdel` with confirm dialog + tooltips) (`s4u12k_revB` `AA=1` 0 warnings, `build_www.py --check`, `audit_gui.py`, `node --check` OK).
- **Exposure Calibration multi-file naming, 8X Saturn mode & crisp thumbnails (`sgmxmask.h`, `sgmx.c`, `sgmxtest.c`, `sgdisp.c`, `sgwebd.tcl`, `05_files_sys.html`, `12_calibration.js`, `11_cards_ux.js`):** removed single `_cfw_calibration.goo` limit with descriptive auto-deduplicated filenames (`CAL_<N>X_<expo>_<lh>um_UV<pct>[_<resin>].goo`), added 8-zone (4×2) RLE masking/Multi Exposure (`mx set8`) & Spot Clean (`lcdclean 8`) gated to Saturn (`mmW >= 200`, hidden on Mars), fixed `layerIdx`/`botWaitS` bug in `buildCalibrationGOO()`, and added aspect-ratio-preserving square `290×290`/`116×116` `.goo` thumbnails + redesigned `#calcv` preview (`sgmxtest` 16K/12K host OK, `s4u12k_revB` `AA=1` 0 warnings, `build_www.py --check`, `audit_gui.py`, `node --check` OK).
- **Global Resin Profile `bot_layers`/`trans_layers` & per-resin EFC settings (`sgexpo.c`, `sgwait.c`, `sgefc.c`, `sgzlift.c`, `sgwebd.tcl`, `07_expo_flex.js`, `12_calibration.js`, `03_tuning.html`, `03_api.js`, `11_cards_ux.js`):** parsed optional cols 7–8 (`bl`/`tl`, `-` = blank) and optional `#efc mode inset_um edge_pct dim_pct taper` line in `rp_load()`/`POST /api/resin`; applied `bl`/`tl` globally during prints (`sgexpo_eff_layers()`/`sgexpo_rp_bot()` — exposure, linear transitions, wait, EFC Auto, Z-lift; blank falls back to print file) and auto-synced to Exposure Calibration Studio (including `.goo`/`.ctb` override, fallback to file when blank; fixed `transN = 0`) & EFC 6-zone calibration; applied per-resin EFC override in `sgefc.c` (`sgexpo_rp_efc()`) with `#rpcard` EFC controls and `#efcsaverp` one-click save (`s4u12k_revB` `AA=1` 0 warnings, `build_www.py --check`, `audit_gui.py`, `node --check` OK).
- **Auto-recover from top-of-Z `sg_trig` deadlock (`sglog.c`, `sgheat.c`):** detect false `sg_trig 1/2` within 5 s of `index 0 max stop:` or 8 s of `sg_calibrate done` (and `sg_calibrate sg_trigered failed` / `sg_calibrate_err -2`), clear `SG_Z_ARMED` (guarded by `h_ok`, `pos >= SG_Z_MAX_MM - 50`, and `/customer/mod/zguard_disable`) and emit a WebGUI alert so the next homing finishes and `chitu` re-calibrates & re-arms before descending to the vat (`s4u12k_revB` `AA=1` 0 warnings).

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `~860 KB` free (was `776 KB`); `cfw_update.sh` checks `(delta + max_file)/1024 + 128 KB`. If packaged `index.html` (currently `604 KB` minified) or any bundle grows near the limit, **notify the user first** with the best fix (e.g. moving static WebGUI assets to `/media/mmcblk0p2/sgweb/`, `214 MB` free).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Live print on `192.168.1.42` after power cycle: verify `640×360` preview, `chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, Resin Profile `UV %`.
2. Package 6-target release bundles only when explicitly requested.
