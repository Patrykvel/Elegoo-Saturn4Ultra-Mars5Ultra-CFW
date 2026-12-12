# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.12` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, `HAS_HEATER=0`, FPGA UV `hw_id=4`)
**Project plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs:** [`docs/printers/README.md`](docs/printers/README.md)

## Supported Targets (6/6 Complete)
- `s4u12k_revB` (`V1.5.4B`, `3ds006s`, `11520×5120`, FPGA UV `hw_id=4`, no heater) — **active test build** (`VARIANT=normal`)
- `s4u12k_revA` (`V1.5.3`, `3ds006`, `11520×5120`, SoC UV `hw_id=0`, no heater) — supported
- `s4u16k_revA` (`V1.5.9`, `3dbs009`, `15120×6230`, SoC UV `hw_id=0`, heater) — supported
- `s4u16k_revB` (`V1.5.7B`, `3dbs009s`, `15120×6230`, FPGA UV `hw_id=4`, heater) — supported
- `m5u_revA` (`V1.4.3`, `3ds006`, `8520×4320`, SoC UV `hw_id=0`, no heater) — supported (`203/203` sigs, cross-built)
- `m5u_revB` (`V1.5.1B`, `3ds006s`, `8520×4320`, FPGA UV `hw_id=4`, no heater) — supported (`203/203` sigs, cross-built)

## Recently Completed *(keep last 3–5; full history in git log)*
- **Mars 5 Ultra (Rev A `V1.4.3` & Rev B `V1.5.1B`) Port, `SG_*` Capability Abstraction & `docs/printers/` Suite:**
  - Replaced all `#ifdef SGTAP_12K` / model checks outside `sgaddr.h` with explicit `SG_*` hardware capability macros (`SG_HAS_HEATER`, `SG_GAUGE_CS1237`, `SG_UV_PWM_FPGA`, `SG_SPI_RAW_STREAM`, `SG_LCD_*`, `SG_RLE_MAXRUN`, `SG_Z_MAX_MM`, `SG_PEEL_PEAKMIN`, `SG_FX_*`) and compile-time RLE half-row derivation in `sglayer.c` & `sgmxmask.h`.
  - Added `m5u_revA` (`V1.4.3`, `3ds006`) and `m5u_revB` (`V1.5.1B`, `3ds006s`) to `sgaddr.h`, `tools/targets.py`, `tools/patch_cpu.py`, and `tools/analysis/check_addrs.py`; verified **1,312/1,312** signature words across all 6 binaries and 12 zero-warning ARM `glibc 2.28` cross-builds (`AA=1` & `AA=0`).
  - Created `docs/printers/` (`README.md` capability matrix & Feature Impact Map + `saturn_4_ultra_16k.md`, `saturn_4_ultra_12k.md`, `mars_5_ultra.md`) and unified `AGENTS.md`, `CLAUDE.md`, `ARCHITECTURE.md`, `BUILDING.md`, `README.md`, and `openspec/project-plan.md`.
- **Unified `docs/` Knowledge Base (New Subsystems & Cross-References):** Added `docs/dynamic_tilt.txt`, `docs/layer_preview.txt`, `docs/smart_uv_fan.txt`, and `docs/webgui_updater.txt`; appended `FORK UPDATE` sections to 8 existing `docs/*.txt` files and added a complete Documentation Index in `docs/ARCHITECTURE.md`.
- **Release `v1.12` — Unified Option A Peel Detector, `peel_log.csv`, Quiet Tilt PWM, & UV Fan Post-Print Fix:**
  - Unified Dynamic Lift & Dynamic Tilt onto a single separation detector (`sgpeel.c`/`sgtilt.c`/`sgwebd.tcl`/`index.html`): `Peel rebound (10–80%, default 35%)`, `Follow-through (0–40°, default 12°)`, `reb_hold >= NRISE`, buoyancy-proof `vfast_gate` + follow-through guard (`> 150 g` deeper), and 12K `350 g` peak floor. Live-verified 12K settings: `min 45°`, `base 110–140°`, `follow 12°`, `rebound 35%`.
  - Added `/media/mmcblk0p2/sglog/peel_log.csv`, opt-in **Quiet Tilt PWM** (`PWM_FREQ 1 → 0`, `~31 kHz`), and fixed `sgfan.c` post-print turn-off.
- **Fixed Wait Times Testing (`sgwtest.c`), Machine Settings (`sgmach.c`/`machlib.tcl`/`index.html`), & Resin Mixing (`sgheat.c`) on 12K:** Relaxed `I205 A` check (`< wt_park`), raised `sg_leveing_ths`/`sg_foregin_triger_ths` bounds to `100000`, fixed `H_GUARD_LIM`, added `wt_zlim_lower`/`restore`, and added live-Z fallback to `sgheat_tick()`.

## Known Gaps
- **Heater-less targets (`HAS_HEATER=0`: 12K & Mars 5 Ultra):** Dashboard still shows unused vat heater cards.
- **Mars 5 Ultra (`m5u_revA` / `m5u_revB`):** First live print check pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. **Heater-less Dashboard Cleanup:** Hide unused vat heater cards in `index.html` when `heat.has_heater == 0` (applies automatically to both 12K and Mars 5 Ultra).
2. **Mars 5 Ultra Test Images:** Build full `ChituUpgrade.bin` / `cfw_update_m5u_*.tar.gz` bundles when a physical Mars 5 Ultra unit is ready for testing.
