# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.5.0` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,372/1,372 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **Release V1.5.0 published** — built and round-trip verified all 6 targets + 4× 16K gauge variants + `win_patches.zip` (`10.8 MB`) + `MD5SUMS` (`ALL 6 TARGETS VERIFIED PASS`), added 4 Midnight-theme WebGUI screenshots (`docs/img/v150_*.png`), and published GitHub Release `v1.5.0`.
- **Bed Leveling live calibration polish + Dynamic Tilt `reb_lost` & Vat Debris Guard cold-resin fixes** — verified live on `s4u12k_revB` down to `0.00 mm` 4-corner spread (`Center -0.01 mm`): upgraded `sglevel.c` to 3-stage approach (`5.0 → 2.5 → 0.10 mm/s` @ `150 g`), `100 mm` post-probe lift with instant `lg_z_idle` unlock, `-4.5 mm` `floor_z` headroom for 3 mm spacers, `lvlprobe jog` below `Z=0` (+ `sgwebd.tcl` whitelist), and high-contrast bright-LCD / dark-target 2 Hz blink; upgraded `14_leveling.js` / `12_calibration.js` with minimal-turns CW-first auto-ref (`12°` / `0.015 mm` tol), single-corner re-probe, relocated `Stop Probe`, optional 6× 3 mm spacers (`Ø8.0/6.25`) in `.goo` + FDM `Spacer .stl` generator, and `calReset()` after Force Sensor apply; fixed `sgpeel.c` `reb_lost` braking guard (+ `sgpeeltest` 15/15 PASS) and `sgvat.c` 0.70 s debounce at `1500 g` (eliminated cold-resin false debris alarms).
- **WebGUI Dynamic Tilt cleanup, chart redesigns & Manual Exposure rebuild** — removed redundant `#sphist` table & `peel_log.csv` download from Dynamic Tilt (`#spcard`), redesigned Dynamic Wait (`#wbars`) and Dynamic Lift (`#dlbars`) charts with recessed `.wchart` frames, pixel-accurate scaling, rounded bars (`sgBarPath`), and floating hover tooltips, removed duplicate `#dwon`/`#exsw` toggles (wiring `#dwstate`/`#exstate` directly), and rebuilt Manual Exposure (`#excard`) without its chart into a compact 2-column `.sg-cap-row` layout; verified `build_www.py --check`, `node --check`, and `audit_gui.py`.
- **Privacy-preserving OTA CORS proxy (`tools/ota_proxy/worker.js`)** — deployed stateless Cloudflare Worker (`cfw-ota.saturn-mars-cfw.workers.dev`) streaming `cfw_update_<target>.tar.gz` directly from GitHub Releases so OTA updates increment per-model `download_count` without logging/tracking; wired `vars.OTA_PROXY_URL` in `publish-updates.yml` and added `pages_url` fallback in `05_settings.js`.
- **Calibration Zone unification + HiDPI/4K scaling + Inline Bed Leveling Wizard (`sglevel.c`)** — added `sglevel.c` (low-force 100–600 g Center/4-corner puck probe & Low-Force 4-Paper Check with `SG_Z_STOP`, `LEVEL_CAL.txt`, 2 Hz no-UV 5-spot LCD blink via `sgdisp.c` + `sglevel_disable`), whitelisted `lvlprobe`/`lvlblink` in `sgwebd.tcl`, built unified `Calibration Zone` sub-tabs (`Exposure Calibration` | `Elephant Foot` | `Bed Leveling` | `Force Sensor`) with LTR layout (controls left, live SVG/canvas preview right), moved `#efccard` into Calibration Zone with live theme-aware SVGs, redesigned `#calstudio` (`4×2` 8X table, tactile `1X–8X`, unified nameplate panel), upgraded `#excard` to `.sg-cap-row` capsules, added `1600px`/`2200px`/`3000px` HiDPI/4K token scaling (`--fs-*`, `--ctl-h`, `--svg-max-w`, `--svg-max-h`, full-width header, compact Calibration Zone cards), and documented the HiDPI rules in `GUI_STYLE.md`; verified `build_www.py --check`, `node --check`, and `audit_gui.py`.

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Live print on `192.168.1.42` after power cycle: verify `640×360` preview, `chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, Resin Profile `UV %`.
2. Package 6-target release bundles only when explicitly requested.
