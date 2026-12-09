# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.12` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, `HAS_HEATER=0`, FPGA UV `hw_id=4`)
**Project plan:** [`openspec/project-plan.md`](openspec/project-plan.md) *(sole high-level plan; do not create OpenSpec change folders)*

## Supported Targets (4/4 Complete)
- `s4u12k_revB` (`V1.5.4B`, `3ds006s`, FPGA UV `hw_id=4`, no heater) — **active test build** (`VARIANT=normal`)
- `s4u12k_revA` (`V1.5.3`, `3ds006`, SoC UV `hw_id=0`, no heater) — supported
- `s4u16k_revA` (`V1.5.9`, `3dbs009`, SoC UV `hw_id=0`, heater) — supported (`CPU_PATCH=1`, `MULTIEXPO=1`)
- `s4u16k_revB` (`V1.5.7B`, `3dbs009s`, FPGA UV `hw_id=4`, heater) — supported (`CPU_PATCH=1`, `MULTIEXPO=1`)

## Recently Completed *(keep last 3–5; full history in git log)*
- **Release `v1.12` — Unified Option A Peel Detector, `peel_log.csv`, Quiet Tilt PWM, & UV Fan Post-Print Fix:**
  - Unified Dynamic Lift & Dynamic Tilt onto a single separation detector (`sgpeel.c`/`sgtilt.c`/`sgwebd.tcl`/`index.html`): `Peel rebound (10–80%, default 35%)`, `Follow-through (0–40°, default 12°)`, `reb_hold >= NRISE`, buoyancy-proof `vfast_gate` + follow-through guard (`> 150 g` deeper), and 12K `SP_DL_PEAKMIN = 350 g`. **Suitable live-verified settings for 12K are now established** (`min 45°`, `base 110–140°`, `follow 12°`, `rebound 35%`).
  - Added per-layer `/media/mmcblk0p2/sglog/peel_log.csv` logger (with live config snapshot + dashboard download button) and `Peak`/`Sep°` columns in `#sphist`.
  - Added opt-in **Quiet Tilt PWM** (`PWM_FREQ 1 → 0`, `~31 kHz` StealthChop, `quiettilt 0|1`, `sglog/QUIETTILT`, OFF by default; `docs/tilt_best_settings.txt` & `docs/tilt_motor_lab.patch`).
  - Fixed `sgfan.c` to track `s_active` instead of `SG_PSTATE == 10` so the UV fan turns off immediately on Print Finished.
- **Fixed Wait Times Testing (`sgwtest.c`), Machine Settings (`sgmach.c`/`machlib.tcl`/`index.html`), & Resin Mixing (`sgheat.c`) on 12K:** Relaxed `I205 A` check (`< wt_park`), raised `sg_leveing_ths`/`sg_foregin_triger_ths` upper bounds to `100000`, fixed `H_GUARD_LIM`, added `wt_zlim_lower`/`restore`, shortened short-Z `fb` margin (`0.5 s`), and added live-Z-position fallback to `sgheat_tick()`.
- **Unified `docs/` Knowledge Base & `AGENTS.md` Policy:** Updated `docs/ARCHITECTURE.md`, `docs/BUILDING.md`, `docs/stock_checksums.txt`, `docs/board_compat.txt`, and `docs/port_12k.txt` for all 4 targets.

## Known Gaps
- **12K (`HAS_HEATER=0`):** Dashboard still shows unused vat heater cards.

## Next Steps
1. **12K Dashboard Cleanup:** Hide unused vat heater cards when `HAS_HEATER=0`.
2. **Optional Final Live Check of `v1.12`:** Deploy latest `libsgtap.so` (`350 g` 12K `no-peel` + buoyancy-proof `vfast_gate`) after current print to confirm smooth `L171–L273` pass.
