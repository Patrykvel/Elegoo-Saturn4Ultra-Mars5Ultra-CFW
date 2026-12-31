# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.5.6` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`docs/plans/project-plan.md`](docs/plans/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Tilt Physics / resin / UV:** [Findings and validation notes (PL)](docs/tilt_physics_notes_PL.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,378/1,378 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **RTSP FD-leak guard & 16K heater safety/accuracy** — fixed `sgcam.c` timelapse hammering wedged stock `chitu` RTSP worker (`TL_MAX_CONSEC_FAIL=5` circuit breaker + `CHITU_FD_LIMIT=512` `/proc/<pid>/fd` guard for timelapse and live `/cam`), added `sgheat_emergency_off()` (`H_SETSTATE(0)` + verified `SG_DSP_PWM(4, 0)`) on `power_detect` log lines (`sglog.c`) and `__attribute__((destructor))` (`sgheat.c`), added `peel_phase` (`lift`) 144 W PSU guard in `sgheat_ctl.h` + `sgwait.c`, and centered print-heat hysteresis (`ON <= target - 0.2 C`, `OFF >= target + 0.3 C`, `range2 = 0` during active pulse; `sgheattest` 11/11 suites passed).
- **Full Auto WebGUI** — synchronized layer labels, release speeds, peel travel, stock comparison and Wait/Lift/Tilt diagrams. Live layers and Last require manual selection. Simulated 4-tab Node replay + Manual return and check_www passed. Live print pending.
- **Tilt log cases** — added `docs/tilt_log_cases_PL.md` with labeled ground-truth windows and Tilt v2 / ML features from `KorokDiorama-figures`.
- **Tilt Physics docs & v2.1 plan** — reorganized `docs/tilt_physics_notes_PL.md` as source-of-truth hub with mandatory pre-change checklist (wired into `AGENTS.md` and `sgtap-module-safety`), added `docs/plans/plan_tilt_physics_v2.1_PL.md` (preset ladder, DL/Stefan/`MULTI_GATE`/chatter fixes, 20-min blooming test), logged cases #2–#4 in `docs/tilt_log_cases_PL.md`, and cross-linked existing Tilt docs.
- **Full Auto guide** — manual §11a, README and GitHub Pages explain Manual preset loading, per-layer tuning and model-specific force limits.
- **Tilt Physics notes** — checked viscosity hysteresis, S2 scaling and wait changes against `85423d7`, linked the resin measurement workflow and split UV limits.
- **Parallel SSH builds (PR #55)** — merged `flock` before the shared Dropbear cache check. CI passed. Three concurrent callers with a simulated compiler triggered 1/0/1 builds for empty/warm/stale caches.
- **Layer log parsing (PR #56)** — merged time-lapse fix and required at least one decimal digit before the colon. Host ASan/UBSan parser checks (13/13) and 12K Rev B `AA=1` ARM build passed.
- **Release V1.5.6** — 2-stage tilt flattening in RAM & pause `VMAX=0` hang fix, opt-in key-only SSH server (Dropbear, PR #54) enabled across all 6 targets, streamlined Overview 3-tile Live Force strip & persistent Peel Curve, embedded per-layer peel/geometry telemetry in session CSVs, and `-Os -Wl,-z,max-page-size=4096` + dynamic glibc 2.28 Dropbear (`79 KB`, `-385 KB` total on `/customer`, OTA bundle `707 KB` < v1.5.5).

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Run the 20-min blooming threshold calibration test + pull full `DD_Pumpkin_Lychee` log, then validate Tilt Physics v2.1 changes (`docs/plans/plan_tilt_physics_v2.1_PL.md`) in Tilt Sim Lab A/B & host tests before live deploy.
2. Joint live test of Manual v2 + Resin Profile Tilt/Wait binding + Anti-Warp Calibration Zone on `s4u12k_revB`.
3. **Rebuild Windows CFW Builder `.exe` (`cfw-builder` release)** after publishing the next signed CFW release (`v1.5.5+`): run `gh workflow run build-windows-app.yml -f patches_release_tag=v<X.Y.Z>`.
