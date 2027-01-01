# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.5.7` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`, key-only SSH `s4u12k` → `root@192.168.1.42`)
**Plan:** [`docs/plans/project-plan.md`](docs/plans/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Tilt Physics / resin / UV:** [Findings and validation notes (EN)](docs/tilt_physics_notes.md) · [PL](docs/tilt_physics_notes_PL.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,378/1,378 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **Tilt Physics v2.2 Stage 1 — Per-layer viscosity telemetry** — appended `visc_idx` / `visc_tail_ms` to `peel_log.csv` and merged session CSV (`peel_visc_idx`, `peel_visc_tail_ms`, `TCSV_PEEL_COLS=48` in `sgtilt.c`/`sglog.c`/`sgcolumns.h`), added optional `Viscosity` trace (`ag: visc`, in `wait` preset) & Layer Inspector readout in Telemetry Studio (`13_telemetry.js`), and updated `log_audit.py` + Tilt Sim Lab (`replay_cal.py`); verified `s4u12k_revB` ARM `AA=1`, `check_www.sh`, `test_log_audit.py` (5/5), and Tilt Sim Lab `make test`.
- **Roadmap sync** — recorded Tilt Physics v2.1 validation on 12K Rev B, linked the v2.2 draft and separated pending hardware tests in [the project plan](docs/plans/project-plan.md).
- **Tilt Physics v2.1 Stage 4 complete (`DD_Pumpkin_Lychee`, `s4u12k_revB`) + v2.2 roadmap** — 1:1 print passed physical inspection (`318.3` vs `344.7 min`, `~−32.6 min` / `−9.5%` expo-normalized, `WAIT_MAX 8→0`, `LOW_Z_FAST_RETURN 11→0`, `pull_guard=0`, `brake_dist=1.90°`); recalibrated Tilt Sim Lab (`7` sessions / `12,124` rows, `0` `EARLY_STOP`/`OVERLOAD_RUN`); implemented final C polish (`sgcurve.h` symmetric `chatter` `2*min(|df1|,|df2|)`, `sgauto.h` `visc_idx 60/30/10` + M5U `sq_scale=0.625` incl. viscosity `500/200 g` gates, `sgpeel.c` `SP_BRAKE_DEFF_INIT=1400`), passed host ASan/UBSan (S4U + M5U), `s4u12k_revB` ARM `AA=1` build & Tilt Sim Lab, and added EN primary docs (`plan_tilt_physics_v2.1.md`, `plan_tilt_physics_v2.2.md`, `tilt_physics_notes.md`, `tilt_log_cases.md`).
- **Manual Auto-N fix for Dynamic Tilt-only & Wait preview (Discussion #10)** — fixed `dl_observe()` in `mods/src/sgtap/sgtilt.c` to call `man_prepare_layer(layer1, 0)` when Full Auto and Slow Layers are off (so Auto-N sets `SGAUTO_F_RAFT` / protects base layers even when Dynamic Lift is disabled), and fixed `sgtilt_man_wait()` to return `man_prepare_layer(l1, 1)`'s `in_raft` directly without mutating `man_st` in preview mode; verified host ASan/UBSan (`sgautotest`, `sgdltest`, `sgpeeltest`, `sgcurvetest`) and `s4u12k_revB` ARM `AA=1` build.
- **Unified Physical Reflow Angle & Next-Layer Lookahead (PR #57)** — shared physical gap model in Manual and Full Auto, synchronized geometry reads, UI and docs. Host suites, WebGUI, ARM and Tilt Sim Lab passed. See [v2.1 §3.8](docs/plans/plan_tilt_physics_v2.1_PL.md).
- **RTSP FD-leak guard & 16K heater safety/accuracy** — fixed `sgcam.c` timelapse hammering wedged stock `chitu` RTSP worker (`TL_MAX_CONSEC_FAIL=5` circuit breaker + `CHITU_FD_LIMIT=512` `/proc/<pid>/fd` guard for timelapse and live `/cam`), added `sgheat_emergency_off()` (`H_SETSTATE(0)` + verified `SG_DSP_PWM(4, 0)`) on `power_detect` log lines (`sglog.c`) and `__attribute__((destructor))` (`sgheat.c`), added `peel_phase` (`lift`) 144 W PSU guard in `sgheat_ctl.h` + `sgwait.c`, and centered print-heat hysteresis (`ON <= target - 0.2 C`, `OFF >= target + 0.3 C`, `range2 = 0` during active pulse; `sgheattest` 11/11 suites passed).

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Joint live test of Manual v2 + Resin Profile Tilt/Wait binding + Anti-Warp Calibration Zone on `s4u12k_revB`.
2. **Rebuild Windows CFW Builder `.exe` (`cfw-builder` release)** after publishing the next signed CFW release (`v1.5.5+`): run `gh workflow run build-windows-app.yml -f patches_release_tag=v<X.Y.Z>`.
