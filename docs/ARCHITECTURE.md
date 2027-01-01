# Architecture

This fork supports **6 Elegoo hardware/firmware targets across 3 printer families**:
* **Saturn 4 Ultra 16K** — `s4u16k_revA` (`V1.5.9`) & `s4u16k_revB` (`V1.5.7B`) → [`docs/printers/saturn_4_ultra_16k.md`](printers/saturn_4_ultra_16k.md)
* **Saturn 4 Ultra 12K** — `s4u12k_revA` (`V1.5.3`) & `s4u12k_revB` (`V1.5.4B`) → [`docs/printers/saturn_4_ultra_12k.md`](printers/saturn_4_ultra_12k.md)
* **Mars 5 Ultra 9K** — `m5u_revA` (`V1.4.3`) & `m5u_revB` (`V1.5.1B`) → [`docs/printers/mars_5_ultra.md`](printers/mars_5_ultra.md)

Per-target virtual addresses, structure offsets, `SG_*` hardware capability macros, and code-word signature
tables live exclusively in `mods/src/sgtap/sgaddr.h` (verified across all 6 `chitu` binaries by
`tools/analysis/check_addrs.py`, **1,312/1,312** words). Feature modules check only `SG_*` capability macros
(never model names) — see **[`docs/printers/README.md`](printers/README.md)** for the full capability matrix
and Feature Impact Map. All `chitu` binaries are ARM EABI5 hard-float, stripped, text base `0x10000` = file offset 0.

## The printer in one page
* SoC SigmaStar SSC011A (Infinity2M), Linux 4.9, BusyBox. Storage: NAND with UBI volumes `rootfs`,
  `miservice` (/config), `customer` (/customer), `appconfigs`, `parameter`; eMMC `mmcblk0p1` (machine data:
  `machine_param_ref.bin`, `ui_param_ref.bin`, print history, thumbnails, Wi-Fi), `p2` (app logs `log1`/`log2`,
  `sglog/` = everything this mod writes), `p3` (print files).
* The app starts from `/customer/app0.sh`. The mod's `app0.sh` runs the boot guard, starts
  `chitu` with `LD_PRELOAD=/customer/mod/libsgtap.so` (unless `sgtap_disable` exists), then `mod/hook.sh`.
* Ports: 22 SSH (included by default, `SSH=0` to omit; off by default, key login only; `docs/webgui_updater.txt` 3b), 23 telnet (root, password from `mod/shadow`), 80 redirect to the dashboard, 3030 the app's own web
  server (serves the whole file system read-only, SDCP v3 websocket for status / print control / uploads),
  8080 `sgwebd` (all writes of the mod), 8091 `sgcam` (fragmented MP4 relay), 554 RTSP camera.
* Strain gauge: 16K uses an external MCU board over UART (`/dev/ttyS1`, ~5 Hz); 12K and Mars 5 Ultra have no
  UART gauge board and read the CS1237 24-bit ADC directly via `/dev/cs1237_device` (`cs1237.ko`, 40 Hz, PGA 128,
  filtered in `sglog.c` with a 2-stage ramp-aware hold-off + 1-sample `25 ms` recursive `median3` filter against
  multi-sample GPIO bit-shift glitches). The display board (LCD + UV) is driven over SPI (`15120x6230` on 16K,
  `11520x5120` on 12K, `8520x4320` on Mars 5 Ultra), UV PWM is SoC `pwm0` (`hw_id=0`) on Rev A and FPGA PWM0
  (`hw_id=4`, read via `SG_DSP_PWM_GET`) on Rev B. The tilt (X) motor is a TMC5130/fq6630 driver on SPI (`140°`),
  Z is a stepper (`1/1600 mm/step`, `220 mm` on S4U, `165 mm` on Mars 5 Ultra). Vat resin heating exists only on
  16K (`SG_HAS_HEATER=1`; 12K and Mars 5 Ultra have `SG_HAS_HEATER=0` with Z-axis Resin Mixing enabled).

## Update container and what is replaced
`ChituUpgrade.bin` is a SigmaStar USB-upgrade container: a U-Boot script (<4 KB) plus chunks (payload + 8
hex chars crc32). `tools/unpack.py` splits and verifies it, `tools/pack.py` repacks it bit-identically
(`pack(unpack(stock))` = the stock md5). The mod replaces **only the `customer` UBIFS volume**, built by
`tools/build_volume.py` with the original superblock parameters (LEB 126976, min I/O 2048, fmt_version 4:
kernel 4.9 – never format 5).

## libsgtap (`mods/src/sgtap`)
`sgtap.c` is the entry: it wraps libc calls of the app (open / read / write / termios / fork) and `#include`s
the other files into one translation unit (static, no headers).

| File | Responsibility |
|---|---|
| `sgaddr.h` | per-target addresses, struct offsets, `SG_*` hardware capabilities (`16K Rev A/B`, `12K Rev A/B`, `Mars 5 Ultra Rev A/B`), signature tables |
| `sgtap.c` | LD_PRELOAD hooks (`open`/`read`/`write`/`termios`/`fork`, 64-bit `>2GB` upload fix), `/dev/ttyS1` (16K) or `/dev/cs1237_device` (12K) gauge tap, fork/vfork safety, build switches |
| `sglog.c` | per-print CSV logger, app-log follower (print phases, sessions, alerts) |
| `sgweb.c` | `live.json` feed (every 0.5 s), command intake from `sgwebd`, tare / auto-tare / k |
| `sgheat.c`, `sgheat_ctl.h` | vat resin heating (16K only, `SG_HAS_HEATER=1`, warm-up plateau guard, Viscosity Auto-Heat Boost), Z-axis resin mixing (16K & 12K), Z axis access (`sgheat_ctl.h` is pure C, host-tested) |
| `sgwait.c` | dynamic wait (3-bin 40 Hz / trimmed-OLS 5 Hz settle, `thin_supports` post-raft fast settle via `in_raft`), wait & heat, tare in the wait, settings snapshot, the 20 Hz wait thread |
| `sgexpo.c` | exposure time override per layer class (also armed before a job) |
| `sgtilt.c`, `sgdl.c`, `sgpeel.c`, `sgauto.h`, `sgcurve.h` | unified Tilt Control: custom tilt speeds (Normal + Fast mode via `T_PROFPTR`), two-stage fix, opt-in Quiet Tilt PWM (`PWM_FREQ 1→0`), Dynamic Lift (`sgdl.c`: Manual `dl_ctl_update`/`dl_ctl_geom_cav` + Full Auto `dl_ctl_update_auto`/`dl_ctl_geom_auto` with static-adhesion anti-windup), Dynamic Tilt (`sgpeel.c`: geometry gate, self-calibrating `sp_deff` braking lead via `XACTUAL` `Δx/Δt`, `long_single` `vfast` guard, 18 `tilt_reason` codes), **Full Auto Tilt Physics v2** (`sgauto.h`: non-destructive overlay, `260/400/540 g/cm² × eff_peel_cm2`, `support_neck` `SGAUTO_F_NECK_GUARD`, Auto-N raft exit, 2-stage soft return, FEP stretch lag, Squish Viscosity Index, overhang `new_area_cm2` guard, Dynamic Wait noise-floor), waveform scanner (`sgcurve.h`: `F(θ)`, `shape_r`, `work_gdeg`, wait decay tail) — `sgdl.c`, `sgpeel.c`, `sgauto.h`, `sgcurve.h` are pure C, host-tested |
| `sglayer.c`, `sglayer_cc.h` | SPI RLE layer stream tap producing live `640×360` preview and exact connected-component geometry (`cm2`, `max_island_cm2`, `cav`, `ymin`/`ymax`, `zones`, `LP_MIN_VAL=8` AA floor, 600 ms burst timeout, `sglayer_geom_ex` exact UV-latch read) |
| `sglookahead.h`, `sglookahead_rt.c` | shadow-mode lookahead geometry & 2.5D classifier for `.goo` V3.0 (detached `nice(15)` worker) and `.lumen` (single-sector & `MULTI_SECTOR` fed from `sglumen_rt.c`), reusing `sglayer_cc.h` (`live.json` `"la"`) |
| `sgcpl_fsm.h`, `sgcpl.c`, `sgzctrl.h` | Custom Print Loop + Z-Control (`SG_HAS_CPL`, opt-in `<csvdir>/CPL` & `<csvdir>/ZCTRL` default OFF): zero-`.text`-patch RAM FSM hook on `PROBE`/`LEVEL`/`STAGE1`/`STAGE2`/`STAGE3` (`P+0x50/0x60/0x90/0xa0/0xb0`), 40+ Hz Dynamic Wait (`wc_lock`), native 1/N-pass LCD+UV (`.lumen` `MULTI_SECTOR`, Multi-Expo, Anti-Warp `CPL_S2_DWELL`, EFC 2-Stage), direct `STAGE3` Tilt Peel + sequential Hybrid Z-Lift (30 s watchdog), 40 Hz closed-loop Z-Squish, and dev-only Dry-Run `PROBE`/`LEVEL` bypass (`live.json` `"cpl"`) |
| `sgfan.c` | Smart UV Fan PWM controller (25 kHz ultrasonic, OFF by default) |
| `sgzmon.c` | Z monitor: print height per layer from the Z step counter and the app's Z targets; `LEVELS.csv` (Z zero found by each job's levelling) |
| `sgmach.c` | machine settings file (live struct + app saver), Flex Plate set |
| `sgsys.c` | CPU / RAM / storage meters |
| `sgspi.c`, `sgdisp.c`, `sgmx.c`, `sgmxmask.h`, `sgefc.c`, `sgefcalg.h`, `sgaw.c`, `sgawalg.h` | display-board link (SPI tap), LCD image / fan / UV control (Rev A SoC + Rev B FPGA `SG_DSP_PWM_GET`), **Multi Exposure** (masking the layer stream per quadrant/6-zone), **Elephant Foot Compensation** (isotropic bitmask RLE 2-Stage Core+Edge, Erosion, Edge Dimming & 6-Zone Calibration for bottom + transition layers), and **Anti-Warp** (streaming 2/3-pass per-partes partial exposure for normal layers, default OFF, optional overhang history). `sgnoaa.c` holds stand-ins when built without `-DSGTAP_AA` |

### Tracing a layer through Full Auto

Start with the symptom. C files are under `mods/src/sgtap/`, dashboard code under `mods/src/www/js/`.

| Question | Where to look |
|---|---|
| Which image drove the decision? | `sglayer.c` decodes SPI runs and `sglayer_cc.h` tracks islands and cavities. Follow `sp_latch_geom` in `sgtilt.c` to `sglayer_geom_ex`. During UV it uses the latest complete frame. The fallback can combine two frames. A cavity alone does not confirm suction. Check `sp_suc_update` in `sgpeel.c`. |
| Why did the force limit or release speed change? | `sgauto.h` computes the force limit and support-neck factor. In `sgdl.c`, follow `dl_ctl_geom_auto` for geometry and `dl_ctl_update_auto` for feedback. Manual uses `dl_ctl_geom_cav` and `dl_ctl_update`. |
| Why did tilt stop there? | `sp_tilt_reason` in `sgpeel.c` explains the stop. `sp_poll` in `sgtilt.c` estimates velocity from position. Braking calibration uses travel from trigger to stop. The geometry gate can precede the trigger, so `stop_deg - gate_deg` alone cannot measure braking distance. |
| Why was UV delayed? | Trace `sgtilt_auto_wait` into `sgwait.c`. Check raft state, settle samples and `thin_supports`. For heater changes on 16K also check `sgheat_ctl.h` and `sgheat.c`. |

**Live signals.** Follow `sgtilt_auto_json` → `L.tauto` → `renderPrintSignals` in `02_chart.js`. Full Auto summaries also live in `07_expo_flex.js` and `08_layout_cal.js`. Keep descriptions in `11_cards_ux.js` aligned.

- `fl & 128` enables Neck guard. `nk` is the estimated neck area in cm² and `fn` scales the force limit.
- `tauto.aw` means the last controller update raised the minimum release speed. The separate `L.aw` object belongs to Anti-Warp.
- `deff` is the braking deceleration estimate in °/s². It starts at a default value.
- `tauto.recovery` counts clean releases still required after renewed tension, a shape change or a drop in peel work. `tauto.slow_tail` is the previous low-Z drainage weight (0–1) for the next settling window. See [Dynamic Tilt](dynamic_tilt.txt) for the thresholds.

Session CSV layers start at 0. Match session N to peel N+1. In a merged export use `peel_layer` directly for detector fields. `rel_v2` is a plan. The peel log records the first S2 motor command (`s2_cmd_ds`, `s2_deg`), final burst (`snap_fired`, `snap_cmd_ds`, `snap_deg`) and brake command (`brake_deg`). Speeds are commanded limits in °/s. A zero command means the event did not occur, a missing column means unknown. A burst can itself be the first S2 command. `repull_g` measures renewed pull before acceleration, `pull_guard` marks a confirmed hold. `reb_end` is recovery in percent, frozen before a burst. `sep_deg` is the detector decision angle. Neither proves physical separation.

These signals can coexist. The peel CSV records one `tilt_reason` per layer. Check its header in `sgtilt.c` before assuming live fields are available in replay. See the [host test map](../.agents/skills/host-tests/SKILL.md) and [log analysis guide](../.agents/skills/analyze-print-logs/SKILL.md).

### How a patch is made safe
1. A `*_sig[]` table lists code words at fixed addresses (for example `{0x7d17c, 0xeb01570b}`); the module
   switches itself off unless every word matches the running binary.
2. Values are written with aligned word/float stores into the app's own structures; the app's own next pass
   uses them (nothing is blocked, no app lock is taken, a wait can only get shorter).
3. Every module has a kill-switch file (below) and a safe default (a failed check = do nothing).

### Key structures (V1.5.9 baseline — see `sgaddr.h` for 16K Rev B and 12K Rev A/B)
* Print struct `P = *(uint32_t *)0x2eb6d8` (heap; **stays after a job** until the finished screen is dismissed):
  `+0x2ac` layer (0-based), `+0x30b` state (2 = wait after retract), `+0x30c` exposing flag, `+0x318` wait start
  (ms, CLOCK_MONOTONIC_RAW), `+0x338` exposure start, `+0x24c` exposure time (float ms), `+0x248` UV PWM (float),
  `+0x25c` wait after retract (float ms), `+0x220` / `+0x228` target Z and thickness of the current layer
  (float mm), `+0x110` / `+0x114` bottom / transition layer counts, `+0x37c` skip mask (bit 4 = level).
* Machine settings struct at `0x39fa30` (floats / doubles; Z zero at `+0x40`, I204 / I205 resin and levelling
  values), tilt profile at `0x39fb40`. Z axis struct `*(0x2fa124)`: `+0x18` mm/step, `+0x38` zero copy
  (refreshed only at a restart), `+0x50` position in steps; tilt axis `*(0x2fa124 + 4)`.
* Printer state word `0x30280c` (10 = printing; stays 10 until the print is acknowledged on the screen).

## Dashboard and helper
* Open the printer IP on port 80. The dashboard uses `:3030/customer/mod/www/` for bookmarks and reloads
  because `:3030/` lists the filesystem. Packaged builds unpack `app.gz.bin` to `/tmp/sgweb/index.html`.
  The dashboard replaces this versioned URL in browser history after loading. It polls `/tmp/sgweb/live.json`, talks
  SDCP v3 over the websocket on :3030 (status, print control, upload) and posts commands to `sgwebd` on :8080.
* `sgwebd.tcl` (Jim Tcl) validates commands against a whitelist, keeps login sessions in memory (token header
  `X-SG-Token`, password = the root password), writes settings files and hands the commands to the library.
  `machlib.tcl` / `machguard.tcl` read, write and guard `machine_param_ref.bin` (22/23-byte header + JSON + CRC).
* `stock_restore.sh` reads `/customer/mod/TARGET` (emitted by `tools/targets.py`), verifies the target-specific
  cached stock image, and arms U-Boot's own recovery (`EMMCUpgradeEnable`).

## Settings and data files (`/media/mmcblk0p2/sglog/`)
See the table at the end of `docs/user_manual.html` (WAIT, SETTINGS, profiles/, K, PLATE, CAL_SKIP, TILTCUSTOM, DYNLIFT, SMARTPEEL,
TILTAUTO, QUIETTILT, FAN, GSYNC, MULTIEXPO, layertilt/, UISLEEP, machine_backups/, mod_backup/, LEVELS.csv, peel_log.csv,
the job CSVs ...). Live backups of replaced files go to `live_backup_<date>/` by convention.

## Kill switches
Active Anti-Warp (`sgaw.c`, AA only, default OFF) and optional diagnostics (`/customer/mod/sgaw_probe` at startup) are disabled by `/customer/mod/sgaw_disable` or `/customer/mod/sgefc_disable`. See [plan and notes](plans/plan_anti_warp.md).

`touch /customer/mod/<name>` then restart / power-cycle: `sgtap_disable` (whole library), `sgwebd_disable`,
`sgcam_disable`, `sgheat_disable`, `sgheat_range_disable` (16K print restart hysteresis only), `sgwait_disable`, `sgexpo_disable`, `sgzmon_disable`, `sgvat_disable`, `sgdet_disable`, `sglevel_disable`, `zguard_disable`, `sgmx_disable`, `sgefc_disable`, `sgaw_disable`,
`sgtilt_disable`, `sgpeel_disable`, `sgauto_disable`, `sgmach_disable`, `sgfan_disable`, `sglayer_disable`, `sgla_disable`, `sgcpl_disable`, `sgzctrl_disable`, `sglumen_disable`, `machguard_disable`, `sguisleep_disable`.
Job logging off: `touch /media/mmcblk0p2/sglog/DISABLE`.
Screen-only dry run (AA variant, no UV for one job, e.g. stream capture with the vat out): `touch /media/mmcblk0p2/sglog/DRYRUN` before the print; deleted ~5 s after the job ends (`sgmx.c`, `live.json` `mx.dry`).

## Documentation Index (`docs/`)
| File | Topic |
|---|---|
| `docs/ARCHITECTURE.md` | High-level system architecture, `libsgtap` modules, key structs, kill switches |
| `docs/BUILDING.md` | Toolchain setup, 6-target unpacking/building, flashing, stock recovery |
| `docs/printers/README.md` | **6-target hardware capability matrix (`SG_*`), Feature Impact Map & porting guide** |
| `docs/printers/saturn_4_ultra_16k.md` | Saturn 4 Ultra 16K (`Rev A V1.5.9` & `Rev B V1.5.7B`) hardware & binary reference |
| `docs/printers/saturn_4_ultra_12k.md` | Saturn 4 Ultra 12K (`Rev A V1.5.3` & `Rev B V1.5.4B`) hardware & binary reference |
| `docs/printers/mars_5_ultra.md` | Mars 5 Ultra 9K (`Rev A V1.4.3` & `Rev B V1.5.1B`) hardware & binary reference |
| `docs/port_12k.txt` | Historical 12K & Rev B RE notes (superseded by `docs/printers/`) |
| `docs/board_compat.txt` | Hardware revision compatibility matrix and volunteer board-report checklist |
| `docs/stock_checksums.txt` | Verified MD5/SHA-256/size table for all 4 stock firmware images |
| `docs/dynamic_tilt.txt` | Unified Tilt Control, Dynamic Lift, Dynamic Tilt, Option A peel detector & `peel_log.csv` |
| `docs/tilt_physics_notes_PL.md` | **Current Tilt Physics source of truth**, doc map, mandatory pre-change checklist & runtime notes |
| `docs/tilt_log_cases_PL.md` | Labeled real-print ground-truth windows & Tilt v2 / ML simulator feature journal |
| `docs/plans/plan_tilt_physics_v2.md` | Full Auto Tilt Physics v2.0 architecture, 4+1 pillars, calibration & bilingual Polish twin (`_PL.md`) |
| `docs/plans/plan_tilt_physics_v2.1_PL.md` | Tilt Physics v2.1 plan: preset ladder, DL/Stefan/`MULTI_GATE`/chatter fixes & blooming calibration protocol |
| `tools/analysis/log_audit.py` | One-shot print log auditor, Physics v2 simulator (`--sim`) & 2D/3D HTML visualizer (`--html`) |
| `docs/layer_preview.txt` | Live SPI RLE layer preview (`sglayer.c`), `/tmp/sgweb/layer.pgm` & Geometry Gate metrics |
| `docs/smart_uv_fan.txt` | Manual / Smart UV cooling fan 25 kHz ultrasonic PWM controller (`sgfan.c`) |
| `docs/webgui_updater.txt` | WebGUI Wi-Fi CFW updater (`cfw_update.sh`), opt-in Telnet & multi-target release tooling |
| `docs/tilt_motor.txt` | TMC5130 / fq6630 tilt motor RE, registers, MSLUT & fork updates |
| `docs/tilt_best_settings.txt` | Tilt motor acoustic tuning log (12K Rev B Quiet Tilt `PWM_FREQ 1→0` & 16K MSLUT notes) |
| `docs/tilt_motor_lab.patch` | Archived experimental Tilt Motor Lab patch from 12K Rev B acoustic testing |
| `docs/strain_gauge_protocol.txt` | 16K `/dev/ttyS1` UART gauge protocol, calibration, latency & 12K CS1237 notes |
| `docs/strain_gauge_board_fw.txt` | 16K external strain-gauge MCU board firmware RE |
| `docs/dynamic_wait.txt` | Dynamic Wait, Wait & Heat, CTB v5 heap scan & 12K Wait Times Testing updates |
| `docs/wait_test_results_20261106.txt` | Historical Wait Times Testing benchmark notes |
| `docs/dl_body_test.txt` | Historical Dynamic Lift body-print test notes |
| `docs/exposure_lcd_pipeline.txt` | LCD/FPGA SPI pipeline, UV/fan PWM, Multi Exposure & 12K/Rev B updates |
| `docs/exposure_edit.txt` | Per-layer manual exposure override RE |
| `docs/tank_heating.txt` | 16K vat resin heating RE & 12K no-heater / Resin Mixing notes |
| `docs/foreign_matter_guard.txt` | Levelling / foreign-matter guard state machine & 12K threshold range |
| `docs/cpu_saturation.txt` | Stock `chitu` busy-loop RE & 4-target `patch_cpu.py` summary |
| `docs/live_system.txt` | On-printer OS, partitions, ports, U-Boot env & fork runtime additions |
| `docs/uboot_usb_upgrade.txt` | U-Boot `ChituUpgrade.bin` USB/eMMC upgrade flow |
| `docs/untouched_firmware.txt` | Stock firmware partition & boot-safety invariants |
| `docs/printer_menu.txt` | Stock touchscreen UI menu notes |
| `docs/board_report_howto.txt` | How to collect a read-only board report (`board_report.sh` / HTTP) |
| `docs/tilt_control_guide.md` | User & tuning guide for Dynamic Lift / Dynamic Tilt (`_PL.md`, `.html`) |
| `docs/plans/project-plan.md` | Master CFW project plan, completed feature inventory & roadmap |
| `docs/plans/plan_full_auto_tilt.md` | Historical v1 Full Auto Tilt Control plan (implemented in v1.5.x; superseded by `tilt_physics_notes_PL.md` / `plan_tilt_physics_v2.1_PL.md`) |
| `docs/plans/plan_lumen_format.md` | Future implementation plan for LUMEN (`v1.0`) print format support |
| `docs/custom_print_loop.md`, `docs/custom_print_loop_PL.md` | Custom Print Loop (CPL), 8-layer lookahead, and Z-Control documentation (EN + PL): what changed, why, safety invariants, commands, telemetry, and verification |
| `docs/plans/plan_custom_print_loop_PL.md` | Architectural plan (PL): `.goo`/`.ctb` lookahead, closed-loop Z-Squish & Hybrid Z-Lift, and Custom Print Loop on `chitu` HAL |
| `docs/user_manual.html` | End-user dashboard manual (built from `docs/manual_src.html`) |

## Facts that cost time to find
* The print struct `P = *(0x2eb6d8)` **stays after a job** until the finished screen is dismissed — use the logger's
  session, not `P == 0`, as "job over". `P+0x248` is a float.
* Plan per-layer work at the **start of the exposure** (waits can be 50 ms; a 20 Hz watcher misses them).
* Layer numbers are 0-based in the app, 1-based on the dashboard.
* The app daemonizes (`fork`+`setsid`) and runs commands with `vfork`; start threads only from the writer tick.
* A new `libsgtap.so` loads only after a **power cycle** (a soft reboot gives a false strain-gauge self-check error).
  Printer BusyBox has no `timeout`/`pkill`/`stat`, and `tar -C` applies globally.
