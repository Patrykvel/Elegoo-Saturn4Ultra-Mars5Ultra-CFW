# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.5.5` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`docs/plans/project-plan.md`](docs/plans/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,378/1,378 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **2-stage tilt flattening (`tp_flat`), pause `VMAX=0` fix & Overview UX** — print-time `E/F/X/Y` flattening in RAM + software `t_sw` (`RL2`/`AR2`), sequential stage-2 fallback (`DLS`/`S2S`, `sp_short_s2_skip`), `rebased` immediate `R_VMAX` + `sg_tilt_pair_target` (`sgtiltpair.h`), `sg_save_mach` RAM restore (`sl_lock -> zlim_lock`), SDCP-6 Resume guard, and persistent compact Peel Curve tile. 5 host ASan/UBSan tests, `check_www.sh`, 12K Rev B `AA=1` build, and live 12K Rev B print (`curve_ok=1`, `nsw=16`, clean Pause→SDCP 6) passed.
- **Embedded peel & geometry columns in session CSV** — added 46 per-layer `peel_*` columns (geometry, islands, cavities, suction, `tilt_reason`, `stop_deg`, `brake_deg`, `cfg_reb`, `wait_bins`, etc., empty on intermediate 0.5 s rows) and header metadata (`cfw`, `tilt`, `hz`) to `sglog.c`/`sgtilt.c`/`sgcolumns.h`, updated `log_audit.py` + `test_log_audit.py`. `test_log_audit.py` (4/4), `sgpeeltest`, `sgdltest`, `sgautotest`, `sgcurvetest` (ASan+UBSan), and 12K Rev B `AA=1` ARM build passed.
- **Release V1.5.5** — Full Auto Tilt Control (Experimental, tuned for 40 Hz), Tilt Physics v2, Anti-Warp engine & Calibration Zone, split Bottom/Normal Resin UV caps, 16K continuous heating (45 °C cap) & non-heater mixing, 16K 40 Hz opt-in + Full Auto 5 Hz guidance, and `.lumen` experimental support.
- **16K 40 Hz opt-in & Full Auto 5 Hz notice** — reverted automatic 40 Hz flashing (`build_mod.sh`, `build_release_patches.py`, `cfw_update.sh`, `sgwebd.tcl`), restored 16K gauge variants in CFW Builder with stronger 40 Hz recommendation, updated `#welcomedlg` 40 Hz banner for Full Auto, and added a 5 Hz detected modal on Full Auto enable with direct jump to `System → Diagnostics & Services → Force sensor 40 Hz mode`. `build_www.py`, `check_www.sh`, `audit_gui.py`, and `test_sgwebd_host.py` (15/15) passed.
- **Manual Balanced defaults, ETA & UX polish** — aligned Manual defaults with Balanced v2 (`4000 g` cap, Delicate `dw_min=1.0 s`, Fast `0.5 s`), moved `Load Delicate/Balanced/Fast` to top Tilt Control bar with instant 4-tab sync, removed `Auto hold window` / `Settle hold time` UI clutter (always auto `0.5 s @ 40 Hz / 1.0 s @ 5 Hz`), fixed `#dwarea` switch, muted modal `suction` popup, and hardened WebGUI ETA (`remainingMs` 30-layer trimmed mean). `sgautotest`, `sgpeeltest`, `check_www.sh`, and 12K Rev B `AA=1` build passed.

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Verify the Fast (formerly Tough) tuning on a full print log, including raft exclusion, low-Z viscosity and post-raft Return S2.
2. Joint live test of Manual v2 + Resin Profile Tilt/Wait binding + Anti-Warp Calibration Zone on `s4u12k_revB`.
3. **Rebuild Windows CFW Builder `.exe` (`cfw-builder` release)** after publishing the next signed CFW release (`v1.5.5+`): run `gh workflow run build-windows-app.yml -f patches_release_tag=v<X.Y.Z>`.
