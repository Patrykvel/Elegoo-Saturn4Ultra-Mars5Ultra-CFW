# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `feat/anti-warp-integration` (+ `main` `16176a2` & `feat/full-auto-tilt`) | **Mod version:** `RELEASE V1.5.4` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`docs/plans/project-plan.md`](docs/plans/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,372/1,372 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **Merged `feat/full-auto-tilt` into `feat/anti-warp-integration` (base `main` `16176a2`)** — combined Full Auto Tilt / Waveform / audit fixes with Anti-Warp streaming SPI engine and Calibration Zone UI for joint live testing.
- **Calibration Zone / Anti-Warp UI overhaul & procedural `.goo` generator (`05_files_sys.html`, `07_anti_warp.js`, `12_calibration.js`, `03_api.js`, `11_cards_ux.js`)** — matched Elephant Foot sizing/OrbitOS frosted glass style (`sg-cap-row`, `620×306` cross-section + sequence SVG + interactive `.dw-steps`, `620×340` build plate + breakaway support profile SVG) and replaced raw STL with ready-to-print A/B supported `.goo` sliced from active Resin Profile (RLE & checksums verified across 12K/16K/M5U).
- **Anti-Warp streaming SPI engine & live DRYRUN (`sgaw.c`, `sgawalg.h`, `sgawprobe.c`, `sgefc.c`, `sgwait.c`, `sgweb.c`, `sgnoaa.c`, `sgwebd.tcl`)** — deployed & power cycled on `s4u12k_revB`; two vat-less UV-off `DRYRUN` prints passed with 0 skips/fails (`1000 µm`: 41/41 OK; `300 µm`: 21/21 OK, `t:[1.85,1.85,1.85] s`, EFC 14/14 both, `pwm0:0`).
- **Full Auto Tilt Control & Audit Fixes (`sgauto.h`, `sgcurve.h`, `sgtilt.c`, `sgpeel.c`, `sgdl.c`)** — [audit](docs/tilt_automation_audit.md), Manual/Full Auto overlay, Delicate/Balanced/Tough, adaptive wait, 18 decision codes, Wait/Squish waveform, job-bound Auto-Pause.
- **LUMEN v1.0 Format Support (`main` `16176a2`)** — streaming pure-C LUMEN codec (`sglumen`), virtual `.goo` in RAM, burst-synced `sglumen_rt.c` SPI injection + `MULTI_SECTOR`, `/api/lumen/*`, and WebGUI integration.
## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Joint live test of Full Auto Tilt + Anti-Warp Calibration Zone on `s4u12k_revB` (and physical resin coupon trials: A/B, 2-pass vs 3-pass).
2. Package 6-target release bundles only when explicitly requested.
3. **Rebuild Windows CFW Builder `.exe` (`cfw-builder` release)** after publishing the next signed CFW release (`v1.5.5+`): run `gh workflow run build-windows-app.yml -f patches_release_tag=v<X.Y.Z>`.
