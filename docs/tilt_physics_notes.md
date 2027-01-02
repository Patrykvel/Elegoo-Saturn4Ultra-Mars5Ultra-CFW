**Language:** English *(primary)* · [Polski](tilt_physics_notes_PL.md)

# Tilt Physics v2 · Knowledge Hub & Pre-Change Protocol

Verified against `HEAD` (`v1.5.7` + Tilt Physics v2.2). When tuning thresholds or motion logic, always inspect [sgauto.h](../mods/src/sgtap/sgauto.h), [sgdl.c](../mods/src/sgtap/sgdl.c), [sgpeel.c](../mods/src/sgtap/sgpeel.c), [sgcurve.h](../mods/src/sgtap/sgcurve.h), [sgtilt.c](../mods/src/sgtap/sgtilt.c), and [sgwait.c](../mods/src/sgtap/sgwait.c).

## Tilt Physics Documentation Map (Source of Truth)

| Scope | Document | Role |
|---|---|---|
| **Active code & parameters** | [sgauto.h](../mods/src/sgtap/sgauto.h) · [dynamic_tilt.txt](dynamic_tilt.txt) · this file | Single source of truth for the active `v1.5.6` / v2.1 algorithm |
| **Tilt Physics v2.1 plan** | [plan_tilt_physics_v2.1.md](plans/plan_tilt_physics_v2.1.md) · [PL](plans/plan_tilt_physics_v2.1_PL.md) | Preset ladder, DL/Stefan/`MULTI_GATE`/chatter fixes, blooming calibration & Stage 4 validation |
| **Tilt Physics v2.2 roadmap** | [plan_tilt_physics_v2.2.md](plans/plan_tilt_physics_v2.2.md) · [PL](plans/plan_tilt_physics_v2.2_PL.md) | Completed: geometry-normalized viscosity `t_tail`, `peel_log.csv` `visc_idx` telemetry, `RAMPMODE=1` braking & M5U scaling |
| **Tilt Physics v2.3 plan** | [plan_tilt_physics_v2.3.md](plans/plan_tilt_physics_v2.3.md) · [PL](plans/plan_tilt_physics_v2.3_PL.md) | Next iteration: 2D hydraulic diameter $d_{\text{hyd}} = 4A/P$, Lookahead feed-forward, zero-overhead Z-Control v2, Partial Detachment, $\eta(T)$ profiles & adaptive post-UV rest |
| **Log case database** | [tilt_log_cases.md](tilt_log_cases.md) · [PL](tilt_log_cases_PL.md) | Labeled ground-truth layer windows and ML / simulator features |
| **Baseline v2.0 spec & patents** | [plan_tilt_physics_v2.md](plans/plan_tilt_physics_v2.md) · [PL](plans/plan_tilt_physics_v2_PL.md) | v2.0 architecture, patent citations and literature (Mrázek, Wu et al., Formlabs, Prusa) |
| **Visual guides** | [tilt_physics_v2_PL.pdf](tilt_physics_v2_PL.pdf) · [tilt_algorithm_v2_PL.pdf](tilt_algorithm_v2_PL.pdf) · [tilt_control_guide_PL.md](tilt_control_guide_PL.md) | User-facing visual guides |
| **Historical archive** | [plan_full_auto_tilt.md](plans/plan_full_auto_tilt.md) · [tilt_automation_audit.md](tilt_automation_audit.md) · [wait_test_results_20261106.txt](wait_test_results_20261106.txt) | Earlier audits and stages (not current parameter sources) |

## Mandatory Protocol Before Any Major Tilt Algorithm Change

1. **Check code and known cases:** read current C code (`sgauto.h`, `sgdl.c`, `sgpeel.c`, `sgcurve.h`, `sgwait.c`), this note, [dynamic_tilt.txt](dynamic_tilt.txt), and [tilt_log_cases.md](tilt_log_cases.md) — never tune thresholds blindly without checking `KorokDiorama`, `DD_Pumpkin`, `auto_mode_test`, and `Aaliyah`.
2. **Verify the 5 physical invariants:**
   - **Static adhesion (Wu et al. CZM):** ~75–85% of `peak_g` does not vanish simply by slowing `S1`.
   - **Stefan's law ($R^4/h^3$) & 4 leveling springs (Mrázek):** at `Z < 4–5 mm`, resistance comes from the entire build plate, not only support tips.
   - **Active vat reflow (Prusa SL1S):** excess tilt stroke past separation does not improve resin reflow.
   - **Lateral shear / twist (Formlabs):** higher `S1` requires working `chatter` detection and ramp-hold after `WORK_DROP`.
   - **Blooming:** $v_{\text{lat}} \approx \frac{R}{2hk}\left|\frac{dF}{dt}\right|$ — `dw_grad` depends on island radius $R$, not a single constant for supports and solid walls.
3. **Host & ARM tests:** add/run host C tests with ASan/UBSan (`sgautotest` S4U + M5U, `sgdltest`, `sgpeeltest`, `sgcurvetest`) and verify ARM build `s4u12k_revB`.
4. **BEFORE → AFTER check:** run **Tilt Sim Lab (A/B Test)** or `tools/analysis/log_audit.py --sim` across the full case library (`0` new `HIGH` alerts, zero regressions on `KorokDiorama` / `suction` / `Aaliyah`).
5. **Update docs:** update this file (EN primary + PL), the plan under `docs/plans/`, and (after printing) [tilt_log_cases.md](tilt_log_cases.md).

## What Does a Viscous → Normal Transition Mean While Heating 30 → 35 °C?

**The label alone does not switch motion presets.** In [Phase & Signals](../mods/src/www/js/02_chart.js), distinguish the resin class from the active slowdown warning:

| Signal | How to read it after initial learning |
|---|---|
| Class `visc_cls` | Normal → Viscous at index ≥ `1.36`, back below `1.24`. At `1.30`, previous class decides (hysteresis). |
| Flag `SGAUTO_F_VISC_SLOW` (`32`) | Release S2 scaling begins above `1.35`. At `1.30` the class may still show Viscous while this correction is already off. |
| Release S2 (peel) | At `1.45`, multiplier is `0.97`; returns to `1.00` at `1.35`. |
| Return S2 (return) | At full blend (`ret_solid_u = 1`), base speed divides by index clamped to `0.85–2.20` (floor locked to `1.0` when `last_squish_g > 1800 * sq_scale`). |
| Dynamic Wait | Post-raft viscosity scaling on window/limits ramps across `1.30–1.45`. |

## How to Interpret the Viscosity Measurement

- `visc_idx` is a dimensionless index derived from the force relaxation tail after vat return (logged per layer in `peel_log.csv` as `visc_idx` / `visc_tail_ms` and in merged session CSV as `peel_visc_idx` / `peel_visc_tail_ms`; no fixed conversion to datasheet mPa·s).
- Raft and confirmed suction cups (`suction_state >= 2`) are excluded from training. Below `5 mm`, plate proximity slows drainage; post-raft low-Z estimates cap at `1.80`. The first clean body sample blends 50/50 with the low-Z prior.
- **Geometry-independent normalization (v2.2, `sgauto_update_viscosity_ex()`):** normalizes `t_tail` (`60%`) and `r500` (`30%`) against the hydraulic drainage length `d_eff = min(chord_mm, sqrt(100 * max_isl_cm2))` via quadrature references `t_ref = sqrt(170^2 + (0.41 * d_eff^2)^2)` and `r_ref = sqrt(0.05^2 + (0.00021 * d_eff^2)^2)` (plus `10%` `wait_s`). This unifies solid monoliths and thin-walled hollow shells (`20 → 12 cm²` step drift `−0.01 / +0.02` on ECO/Hyperfine; `1.93–2.08×` [Heavy] on `s4u16k_revB` Conjure Sculpt).
- **Transient & noise guards (v2.2):** a decaying `visc_deff_env` envelope skips updates on abrupt step-down ledges (`prev_env > 1.35 * d_c`); small islands (`d_eff < 18 mm || max_isl < 5 cm²`) gate fast/noise-floor drainage so they never collapse a learned estimate into false `Thin`. EMA retains 82% prior / 18% new.
- Includes half-life linear interpolation, explicit missing `+500 ms` handling, and censored-tail detection (qualifies only from `≥ 800 ms`). Verified `cpl on` ↔ `cpl off` parity on `s4u12k_revB`.

## Temperature & UV Limits

- **Temperature vs viscosity:** log two stable segments of the same print under one ID in [resin_catalog.xlsx](resin_catalog.xlsx) (**Pomiary** sheet, see [resin_catalog.md](resin_catalog.md)) at `Z ≥ 5 mm` with comparable area/island size, no suction cup, and constant preset.
- **Bottom / Normal UV limits:** clamp power in `30–100%` (empty / `100%` = stock). Stored in the 9th resin-profile field ([exposure_edit.txt](exposure_edit.txt) · [test_resin_uv.py](../tools/test_resin_uv.py)).

## `Full Auto` vs `Manual` Defaults & Safety

- Fresh install / `Settings → Defaults` starts with all switches `OFF` (100% stock behavior). Enabling **Full Auto** starts on **`Balanced`**.
- **Per-target scaling (`SG_*`):** `lim_max` (`8.0/8.5/10.0 kg` S4U vs `5.0/5.5/6.5 kg` M5U), `sq_scale` (`1.0` S4U vs `0.625` M5U for all `last_squish_g` guards), `SG_PEEL_PEAKMIN` (`350 g` S4U vs `180 g` M5U), and unified physical reflow angle (`SG_LCD_MM_H`).
- Manual tab top bar (`#tmanload`) provides `Load Delicate / Load Balanced / Load Fast` buttons synced to the v2.1 preset ladder without overwriting existing saved user configs.
- For ~95% of prints, **`Full Auto (Balanced)`** is safer than Manual thanks to closed-loop Second Pull Guard, 4-layer Peel Recovery, live `visc_idx`, `M-peak`/`Plateau`/`Chatter` guards, FEP stretch lag, and guarded Snap-off.

## Log Case Database

Labeled real-print layer windows (*ground truth*) and ML / simulator features are maintained in [tilt_log_cases.md](tilt_log_cases.md) ([PL](tilt_log_cases_PL.md)).
