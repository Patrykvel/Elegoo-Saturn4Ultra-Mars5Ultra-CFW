# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.5.4` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`docs/plans/project-plan.md`](docs/plans/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,372/1,372 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **Merged `feat/full-auto-tilt` & `feat/anti-warp-integration` into `main`** — combined Continuous Print Heating, Full Auto Tilt / Waveform / audit fixes, and Anti-Warp streaming SPI engine + Calibration Zone UI on `main`.
- **Simplified Continuous Print Heating, Warm-Up Plateau Guard, Per-Resin `#heat`, 45 °C Cap & Frosted-Glass UI (`sgaddr.h`, `sgheat_ctl.h`, `sgheattest.c`, `sglog.c`, `sgheat.c`, `sgwait.c`, `sgexpo.c`, `sgwebd.tcl`, `sgcolumns.h`, `mods/src/www/`, `docs/tank_heating.txt`, `docs/printers/saturn_4_ultra_16k.md`)** — pure-C host-tested `sgheat_ctl.h` (`sgheattest` 7/7), 16K Warm-Up Plateau Guard (`wup_step()`), optional per-resin `#heat <0|1> <20..45>` in Resin Profiles (auto-applies Auto-heat & target temp on 16K, ignored on 12K/M5U), 45 °C cap, 120 s stall watchdog, 12 min runaway guard, UV readback off-guard, unified target + 2 instant switches (`Auto-heat for prints`, `Pre-heat now`).
- **Anti-Warp streaming SPI engine, Calibration Zone UI & procedural `.goo` generator (`sgaw.c`, `sgawalg.h`, `sgawprobe.c`, `sgefc.c`, `07_anti_warp.js`, `12_calibration.js`, `05_files_sys.html`)** — 2/3-pass partial exposure with overhang history, OrbitOS frosted-glass UI, A/B supported `.goo` slicer across 12K/16K/M5U; live vat-less `DRYRUN` passed on `s4u12k_revB` (`1000 µm` 41/41, `300 µm` 21/21, 0 skips/fails).
- **Full Auto Tilt Control, release/wait waveforms & audit fixes (`sgauto.h`, `sgcurve.h`, `sgtilt.c`, `sgpeel.c`, `sgdl.c`, `sgwait.c`)** — [audit](docs/tilt_automation_audit.md), Manual/Full Auto overlay, Delicate/Balanced/Tough, adaptive wait, 18 decision codes, Wait/Squish waveform, job-bound Auto-Pause.
- **LUMEN v1.0 Format Support (`mods/src/sgtap/sglumen/`, `sglumen_rt.c`, `sgtap.c`, `sglayer.c`, `sgcam.c`, `sgwebd.tcl`, `09_files_hist.js`, `05_files_sys.html`)** — streaming pure-C LUMEN codec (`sglumen`, 66 KB stripped, glibc 2.28 safe), virtual `.goo` in RAM (`/tmp/sgweb/vgoo/`), burst-synced `sglumen_rt.c` SPI injection + `MULTI_SECTOR`, `/api/lumen/*`, and WebGUI integration.
## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Joint live test of Full Auto Tilt + Anti-Warp Calibration Zone on `s4u12k_revB` (and physical resin coupon trials: A/B, 2-pass vs 3-pass).
2. Package 6-target release bundles only when explicitly requested.
3. **Rebuild Windows CFW Builder `.exe` (`cfw-builder` release)** after publishing the next signed CFW release (`v1.5.5+`): run `gh workflow run build-windows-app.yml -f patches_release_tag=v<X.Y.Z>`.
