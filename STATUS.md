# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.5.6` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`docs/plans/project-plan.md`](docs/plans/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,378/1,378 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **Release V1.5.6** — 2-stage tilt flattening in RAM & pause `VMAX=0` hang fix, opt-in key-only SSH server (Dropbear, PR #54) enabled across all 6 targets, streamlined Overview 3-tile Live Force strip & persistent Peel Curve, embedded per-layer peel/geometry telemetry in session CSVs, and `-Os -Wl,-z,max-page-size=4096` + dynamic glibc 2.28 Dropbear (`79 KB`, `-385 KB` total on `/customer`, OTA bundle `707 KB` < v1.5.5).
- **Opt-in key-only SSH server (Dropbear 2026.95, PR #54)** — merged PR #54, enabled `SSH=1` default across all 6 targets with `build/ssh/` caching and Python `bz2` fallback (`build_ssh.sh`), added `ssh` component to `deploy_live.py`, pure-Tcl `sgwebd.tcl` status/key count, and locked `#sshsw`/`#cloudsw` in `WRITE_SEL` while logged out. Verified live on `192.168.1.42` (`ssh root@192.168.1.42`, Ed25519 key login) and `check_www.sh` + `test_sgwebd_host.py` (16/16) passed.
- **Overview Live Force strip 3-tile polish** — merged `Live Force` + `Force` into one equal-width 3-column `.force-strip` (removed `raw`/clock clutter and unused `--force-hero-w`), aligned all tile footer baselines, widened Peel Curve `viewBox` (`360×62`), and cleaned up duplicate `Idle` / muted `No active flags` in `Phase & Signals`. `check_www.sh` passed.
- **2-stage tilt flattening (`tp_flat`), pause `VMAX=0` fix & Overview UX** — print-time `E/F/X/Y` flattening in RAM + software `t_sw` (`RL2`/`AR2`), sequential stage-2 fallback (`DLS`/`S2S`, `sp_short_s2_skip`), `rebased` immediate `R_VMAX` + `sg_tilt_pair_target` (`sgtiltpair.h`), `sg_save_mach` RAM restore (`sl_lock -> zlim_lock`), SDCP-6 Resume guard, and persistent compact Peel Curve tile. 5 host ASan/UBSan tests, `check_www.sh`, 12K Rev B `AA=1` build, and live 12K Rev B print (`curve_ok=1`, `nsw=16`, clean Pause→SDCP 6) passed.
- **Embedded peel & geometry columns in session CSV** — added 46 per-layer `peel_*` columns (geometry, islands, cavities, suction, `tilt_reason`, `stop_deg`, `brake_deg`, `cfg_reb`, `wait_bins`, etc., empty on intermediate 0.5 s rows) and header metadata (`cfw`, `tilt`, `hz`) to `sglog.c`/`sgtilt.c`/`sgcolumns.h`, updated `log_audit.py` + `test_log_audit.py`. `test_log_audit.py` (4/4), `sgpeeltest`, `sgdltest`, `sgautotest`, `sgcurvetest` (ASan+UBSan), and 12K Rev B `AA=1` ARM build passed.

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Verify the Fast (formerly Tough) tuning on a full print log, including raft exclusion, low-Z viscosity and post-raft Return S2.
2. Joint live test of Manual v2 + Resin Profile Tilt/Wait binding + Anti-Warp Calibration Zone on `s4u12k_revB`.
3. **Rebuild Windows CFW Builder `.exe` (`cfw-builder` release)** after publishing the next signed CFW release (`v1.5.5+`): run `gh workflow run build-windows-app.yml -f patches_release_tag=v<X.Y.Z>`.
