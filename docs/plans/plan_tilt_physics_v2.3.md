**Language:** English *(primary)* · [Polski](plan_tilt_physics_v2.3_PL.md)

# Tilt Physics v2.3 & Closed-Loop v2 · Design Plan

> **Baseline:** `v1.5.7` + Tilt Physics v2.2 (geometry-normalized viscosity, 16K `RAMPMODE=1` braking, 40 Hz event-driven gauge wakeup, Custom Print Loop `STAGE2` + 8-layer Lookahead 2.5D, per-layer `wait_ms/expo_ms/peel_ms/ret_ms` breakdown).
> **Related docs:** [Tilt Physics Notes](../tilt_physics_notes.md) · [v2.2 Plan](plan_tilt_physics_v2.2.md) · [Custom Print Loop](../custom_print_loop.md) · [Log Cases](../tilt_log_cases.md).
> **Status:** Planning (not yet implemented in code).

---

## 1. Motivation & Audit Findings Driving v2.3

The v2.2 audit and live 12K/16K/M5U prints confirmed that the core Tilt Physics engine and CPL `STAGE2` are stable, while surfacing six clear physics and cycle-time bottlenecks:

1. **1D X-Scanline Anisotropy of `chord_mm`:** `sglayer.c` / `sglookahead.h` compute `chord_mm` strictly along the X scanline. Rotating a `100 × 5 mm` (`5 cm²`) wall by 90° shifts `chord_mm` from `5 mm` to `100 mm`, inflating `d_eff = min(chord_mm, sqrt(100 * max_isl))` from `5.0 mm` to `22.4 mm` (`t_ref` +57%, bypassing the small-island gate and under-estimating `visc_idx` by ~30%).
2. **Unused Lookahead 2.5D Signals:** `sglookahead.h` already computes `SGLA_F_OVERHANG_AHEAD`, `SGLA_F_AREA_JUMP_AHEAD`, `next_new_area_cm2`, and `next_max_isl_cm2`, but `sgauto.h`, `sgdl.c`, and `sgwait.c` only consume `la_raft_exit` and `SGLA_F_NECK_AHEAD`.
3. **`+4.5 s/layer` Overhead in Z-Control (`Z-Squish` / `Hybrid Z-Lift`):** Full serialization of Tilt Return and Z Descent (`SG_Z_STOP(0)` on `STAGE1 ENTER`), mandatory stop-and-go at `z_target + 0.50 mm`, and an over-broad `hybrid_force_g = 3500 g` threshold (triggering on 84% of normal large prints) prevent enabling Z-Control by default.
4. **Partial Detachment Blind Spot:** `sp_det_fail_update()` catches full-plate detachment, whereas `SGCURVE_F_WORK_DROP` and `SGCURVE_F_SHAPE_SHIFT` in `sgcurve.h` currently only pause `dl_ctl` ramp-up for 4 layers.
5. **Cold-Start Viscosity on Layers 1–20:** Every new print starts at `visc_idx = 1.0×` until `visc_body_n` warms up at `Z >= 5 mm`, even when printing the same resin at the same temperature.
6. **Zero Dark Relaxation After UV on Heavy Overhangs:** Thin bridges and overhangs enter peel immediately after UV OFF with lower green strength than after a short `0.3–0.8 s` dark polymerization rest.

---

## 2. Planned Stages & Features

### Stage 1 — Rotation-Invariant 2D Hydraulic Drainage Diameter ($d_{\text{hyd}} = 4A / P$)
- **Files:** `mods/src/sgtap/sglayer_cc.h`, `mods/src/sgtap/sglayer.c`, `mods/src/sgtap/sglookahead.h`, `mods/src/sgtap/sgauto.h`, `sglayertest.c`, `sgautotest.c`
- **Design:**
  - Accumulate exact 2D perimeter $P$ per connected component inside `sglayer_cc.h` during the existing scanline Union-Find pass: horizontal run endpoints contribute $2 \cdot N_{\text{runs}} \cdot \Delta y$, and vertical boundary transitions between row $y-1$ and row $y$ contribute the symmetric-difference interval length $\times \Delta x$ (pure integer math, zero extra heap/BSS).
  - Derive per-island hydraulic diameter $d_{\text{hyd}} = 4 A_{\text{max\_isl}} / P_{\text{max\_isl}}$ (mm) and feed it into `sgauto_update_viscosity_ex()` in place of X-only `chord_mm` (keeping `chord_mm` logged for backwards compatibility).
- **Acceptance:** Rotating any synthetic thin wall or hollow shell by 90° in `sglayertest` / `sgautotest` changes $d_{\text{hyd}}$ and `visc_idx` by `< 1%`.

### Stage 2 — Predictive Lookahead Feed-Forward (`N+1..N+3`)
- **Files:** `mods/src/sgtap/sgauto.h`, `mods/src/sgtap/sgdl.c`, `mods/src/sgtap/sgtilt.c`, `mods/src/sgtap/sgwait.c`
- **Design:**
  - **Overhang pre-conditioning (`SGLA_F_OVERHANG_AHEAD`, `next_new_area_cm2 >= 2.0 cm²`):** soften Return S2 landing speed and extend `ret_ang` on the return stroke *into* the overhang layer so fresh unsupported resin is not blasted by a high-speed hydraulic wave.
  - **Surgical 1-layer Auto-Slow (`SGLA_F_AREA_JUMP_AHEAD`):** when Lookahead confirms a single-layer bridge/floor jump at `N+1` that stabilizes at `N+2`, apply an exact 1-layer pre-slowdown instead of a reactive 3-layer `as_rem = 3`, saving 1–2 unnecessary slow layers per transition.
  - **Pre-release reflow gating (`next_max_isl_cm2`):** feed `next_max_isl_cm2` into `sp_auto_gate` before release starts (even before SPI uploads `N+1`), guaranteeing sufficient resin reflow gap for sudden wide islands.
- **Acceptance:** Zero new `HIGH` alerts in Tilt Sim Lab A/B replay; reduced peak spikes on sudden bridge layers and shorter transition time on `KorokDiorama` / `DD_Pumpkin`.

### Stage 3 — Zero-Overhead Closed-Loop Z-Control v2
- **Files:** `mods/src/sgtap/sgzctrl.h`, `mods/src/sgtap/sgcpl.c`, `mods/src/sgtap/sgzctrltest.c`
- **Design:**
  - **Parallel Approach above `z_target + 1.0 mm`:** allow stock Z descent to overlap with Tilt Return down to `z_target + 1.0 mm` (strictly above `SGZC_TILT_INTERLOCK_MM` and prior cured layer) instead of calling `SG_Z_STOP(0)` at `+3.0 mm` — recovers `~1.5 s/layer`.
  - **Reactive Force Clamp without mandatory stop at `z_cushion`:** let normal layers cruise continuously to `z_target`; trigger 40 Hz reactive brake (`sgzc_reactive_brake`) only when live `force_comp_g` or predicted Stefan impulse (`visc_idx * d_hyd^4`) exceeds `0.65 * f_cap_g` — targets `0.0 s` overhead on light/medium layers.
  - **Strict Suction-Only Hybrid Z-Lift:** trigger Hybrid Z-Lift *only* when pure Tilt is demonstrably struggling: `(suction_state == 2 && cav_persist)` OR `(reb_lost / plateau_deg >= 40° && peak_g >= 0.90 * lim_max)` — drops `DD_Pumpkin` trigger rate from `84%` to `< 2%`.
- **Acceptance:** Live `layer_time_breakdown` (`wait_ms/expo_ms/peel_ms/ret_ms`) shows `< 0.2 s/layer` overhead on non-suction prints while retaining `>= 60%` squish reduction on true suction cups.

### Stage 4 — 2-Tier Partial Detachment Detector
- **Files:** `mods/src/sgtap/sgcurve.h`, `mods/src/sgtap/sgpeel.c`, `mods/src/sgtap/sgtilt.c`, `sgcurvetest.c`, `sgpeeltest.c`
- **Design:**
  - Combine `SGCURVE_F_WORK_DROP` (`work_gdeg / cm2 < 0.55 * ema`) + `SGCURVE_F_SHAPE_SHIFT` (`shape_r < 72%`) over 3 consecutive layers **only when** Lookahead confirms stable geometry (`overlap_ratio > 0.85` and `|Δcm2| < 10%`) and `Z` is outside the `10–15 mm` plate-emergence window.
  - Emit a non-pausing Tier-1 warning (`partial_detach`) in `live.json` / Telemetry Studio when 1 of N parts on a multi-part plate detaches.

### Stage 5 — Resin Viscosity Memory ($\eta(T)$) & Adaptive Post-UV Cure Rest
- **Files:** `mods/src/sgtap/sgauto.h`, `mods/src/sgtap/sgexpo.c`, `mods/src/sgtap/sgcpl.c`, `mods/customer/mod/sgwebd.tcl`
- **Design:**
  - Persist learned steady-state `visc_idx` (and reference `tank_c` on 16K) per Resin Profile so layers `1..20` start from the resin's known viscosity prior instead of `1.0×`.
  - Optional short `wait_after_cure` (`0.3–0.8 s`) in `CPL STAGE3` strictly gated to high-shrinkage overhang/neck layers (`new_area_cm2 >= 2.0` or `f_neck < 0.75`) to boost green strength before peel without slowing normal layers.

### Stage 6 — `/customer` UBIFS OTA Headroom Optimization
- **Files:** `mods/customer/mod/cfw_update.sh`, `tools/minify_www.py`
- **Design:**
  - Because `cfw_update.sh` already creates and `gzip -t`-verifies a full backup archive (`mod_<ts>.tar.gz`) on `/media/mmcblk0p2` before modifying `/customer`, investigate safely freeing old large static assets (`app.gz.bin`) before writing the replacement when UBIFS free space is tight, plus `zopfli` packaging in release builds to maintain `>= 350 KB` OTA headroom on 12K/M5U.

---

## 3. Mandatory Verification Gate (Per `tilt_physics_notes.md`)

1. Host C ASan/UBSan tests (`sgautotest` S4U + M5U, `sgdltest`, `sgpeeltest`, `sgcurvetest`, `sglayertest`, `sglookaheadtest`, `sgcpltest`, `sgzctrltest`).
2. Tilt Sim Lab A/B replay across all cases (`KorokDiorama`, `DD_Pumpkin`, `auto_mode_test`, `Aaliyah`, `suction`): `0` new `HIGH` alerts, `0` `EARLY_STOP` / `OVERLOAD_RUN`.
3. `peel_log.csv` `wait_ms/expo_ms/peel_ms/ret_ms` comparison on real resin prints before promoting any Z-Control v2 option to WebGUI.
