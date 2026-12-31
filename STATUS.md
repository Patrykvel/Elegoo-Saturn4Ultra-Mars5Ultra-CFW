# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.5.6` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`docs/plans/project-plan.md`](docs/plans/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Tilt Physics / resin / UV:** [Findings and validation notes (PL)](docs/tilt_physics_notes_PL.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,378/1,378 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **Force view on the touch screen (opt-in, Mars 5 Ultra Rev B)** — `sgscreen.c`: "Force chart" button on the print page, chart of the last ~4 layers. Default OFF. [`docs/screen_force.txt`](docs/screen_force.txt).
- **Boot mark (opt-in, `BOOTMARK=1`, Mars 5 Ultra)** — `tools/boot_mark.py` adds "with OrbitOS" to the 36 stock boot frames at build time; no Elegoo image in the repo. Seen on a Mars 5 Ultra Rev B with the frames copied directly; the built image was only checked in an emulator.
- **Tilt Physics notes** — checked viscosity hysteresis, S2 scaling and wait changes against `85423d7`, linked the resin measurement workflow and split UV limits.
- **Parallel SSH builds (PR #55)** — merged `flock` before the shared Dropbear cache check. CI passed. Three concurrent callers with a simulated compiler triggered 1/0/1 builds for empty/warm/stale caches.
- **Layer log parsing (PR #56)** — merged time-lapse fix and required at least one decimal digit before the colon. Host ASan/UBSan parser checks (13/13) and 12K Rev B `AA=1` ARM build passed.
- **Release V1.5.6** — 2-stage tilt flattening in RAM & pause `VMAX=0` hang fix, opt-in key-only SSH server (Dropbear, PR #54) enabled across all 6 targets, streamlined Overview 3-tile Live Force strip & persistent Peel Curve, embedded per-layer peel/geometry telemetry in session CSVs, and `-Os -Wl,-z,max-page-size=4096` + dynamic glibc 2.28 Dropbear (`79 KB`, `-385 KB` total on `/customer`, OTA bundle `707 KB` < v1.5.5).
- **Opt-in key-only SSH server (Dropbear 2026.95, PR #54)** — merged PR #54, enabled `SSH=1` default across all 6 targets with `build/ssh/` caching and Python `bz2` fallback (`build_ssh.sh`), added `ssh` component to `deploy_live.py`, pure-Tcl `sgwebd.tcl` status/key count, and locked `#sshsw`/`#cloudsw` in `WRITE_SEL` while logged out. Verified live on `192.168.1.42` (`ssh root@192.168.1.42`, Ed25519 key login) and `check_www.sh` + `test_sgwebd_host.py` (16/16) passed.

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Verify the Fast (formerly Tough) tuning on a full print log, including raft exclusion, low-Z viscosity and post-raft Return S2.
2. Joint live test of Manual v2 + Resin Profile Tilt/Wait binding + Anti-Warp Calibration Zone on `s4u12k_revB`.
3. **Rebuild Windows CFW Builder `.exe` (`cfw-builder` release)** after publishing the next signed CFW release (`v1.5.5+`): run `gh workflow run build-windows-app.yml -f patches_release_tag=v<X.Y.Z>`.
