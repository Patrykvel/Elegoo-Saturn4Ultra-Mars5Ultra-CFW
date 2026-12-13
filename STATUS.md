# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.20` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, `HAS_HEATER=0`, FPGA UV `hw_id=4`)
**Project plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs:** [`docs/printers/README.md`](docs/printers/README.md)

## Supported Targets (6/6 Complete)
- `s4u12k_revB` (`V1.5.4B`, `3ds006s`, `11520×5120`, FPGA UV `hw_id=4`, no heater) — **active test build** (`VARIANT=normal`)
- `s4u12k_revA` (`V1.5.3`, `3ds006`, `11520×5120`, SoC UV `hw_id=0`, no heater) — supported
- `s4u16k_revA` (`V1.5.9`, `3dbs009`, `15120×6230`, SoC UV `hw_id=0`, heater) — supported
- `s4u16k_revB` (`V1.5.7B`, `3dbs009s`, `15120×6230`, FPGA UV `hw_id=4`, heater) — supported
- `m5u_revA` (`V1.4.3`, `3ds006`, `8520×4320`, SoC UV `hw_id=0`, no heater) — supported (`203/203` sigs, cross-built)
- `m5u_revB` (`V1.5.1B`, `3ds006s`, `8520×4320`, FPGA UV `hw_id=4`, no heater) — supported (`203/203` sigs, cross-built)

## Recently Completed *(keep last 3–5; full history in git log)*
- **Dashboard UI fixes (`index.html`):** Fixed clipped 4–5 digit stepper values (`.sv` widths in `ch` + `@supports (field-sizing: content)` auto-sizing) and restored the 3-tab Tilt Control layout (`Tilt Speed` / `Dynamic Lift` / `Dynamic Tilt`) while keeping the shared `Layer switch (N)` header and simplified v1.20 controls.
- **Dynamic Wait (Variant B), Unified Single-Card Tilt Control & Shared `Layer switch (N)`:**
  - **Dynamic Wait (`sgwait.c`, `sglog.c`, `sgwebd.tcl`, `index.html`):** Expanded `HIST` to `16384` samples (`~410 s` at 40 Hz) on CS1237 targets (`12K` & `M5U`), added `150 ms` motor-stop guard + residual RMS curvature check (`max(|slope|, 2 × rms_resid / win)`) to reject false settling at squeeze-wave peaks, replaced hidden 15-min ceiling with explicit `Max wait (2–300 s, default 45 s)`, and added Variant B **Early layers (`1..N`, `0 = off`)** override (`sglog/WAITEARLY`: `Early threshold`, `Early min wait`, `Early max wait`) so multi-part rafts never stall at 45 s/layer.
  - **Unified Tilt Control + Dynamic Lift/Tilt Refactor (`sgdl.c`, `sgpeel.c`, `sgtilt.c`, `index.html`):** Merged `Tilt Speed`, `Dynamic Lift`, and `Dynamic Tilt` into one card with a single two-way synced **`Layer switch (N)` (`0–999`)**; simplified Dynamic Lift to 1 field (`Max peel force`) with `[0.75..1.0] × limit` steady deadband, 1-layer proportional cut, `nopeel` speed cap, and `cm²` jump feed-forward; replaced 3-mode Geometry Gate + scale slider with an **On/Off Geometry Gate** that protects multi-part plates and rear-hinge supports without slowing single-part layers (`zones == 1`), and suppressed short `vfast` bursts within `22°` of Dynamic Tilt braking. Verified across all 6 `AA=1` ARM `glibc 2.28` builds.
- **5-Step Strain-Gauge & Build-Plate Calibration Wizard + First-Run GUI Prompt:**
  - 5-step wizard (`index.html`, `sgwebd.tcl`, `sgweb.c`, `sgpeel.c`, `sgtilt.c`) persisting `sglog/PLATE` and `sglog/K`, deriving `peak_min = clamp(0.27 × plate_g, 80, 800)` with first-run prompt and `POST /api/calskip`.
- **Mars 5 Ultra (Rev A `V1.4.3` & Rev B `V1.5.1B`) Port, `SG_*` Capability Abstraction & `docs/printers/` Suite:**
  - Abstracted all hardware differences behind `SG_*` macros in `sgaddr.h`, added `m5u_revA` & `m5u_revB` (`1,312/1,312` sig words across 6 binaries), and created `docs/printers/*.md`.
- **Release `v1.12` — Unified Option A Peel Detector, `peel_log.csv`, Quiet Tilt PWM, & UV Fan Post-Print Fix:**
  - Unified separation detector (`Peel rebound %`, `Follow-through °`), `peel_log.csv`, opt-in Quiet Tilt PWM (`PWM_FREQ 1 → 0`), and `sgfan.c` post-print turn-off.

## Known Gaps
- **Heater-less targets (`HAS_HEATER=0`: 12K & Mars 5 Ultra):** Dashboard still shows unused vat heater cards.
- **Mars 5 Ultra (`m5u_revA` / `m5u_revB`):** First live print check pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. **Heater-less Dashboard Cleanup:** Hide unused vat heater cards in `index.html` when `heat.has_heater == 0` (applies automatically to both 12K and Mars 5 Ultra).
2. **Mars 5 Ultra Test Images:** Build full `ChituUpgrade.bin` / `cfw_update_m5u_*.tar.gz` bundles when a physical Mars 5 Ultra unit is ready for testing.
