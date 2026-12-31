**Language:** English *(primary)* · [Polski](plan_tilt_physics_v2.1_PL.md) | [Docs map & change protocol](../tilt_physics_notes.md) | [Baseline v2.0 plan](plan_tilt_physics_v2.md) | [Log case database](../tilt_log_cases.md)

# Tilt Physics v2.1 — Improvements, Preset Ladder & Blooming Calibration

**Status:** Complete (Stages 0–4 verified live on `s4u12k_revB` + final C polish verified with ASan/UBSan & Tilt Sim Lab)  
**Targets:** 6/6 (`s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B`)  
**Related docs:** [`../tilt_physics_notes_PL.md`](../tilt_physics_notes_PL.md) · [`plan_tilt_physics_v2_PL.md`](plan_tilt_physics_v2_PL.md) · [`../tilt_log_cases_PL.md`](../tilt_log_cases_PL.md) · [`../dynamic_tilt.txt`](../dynamic_tilt.txt) · [`../dynamic_wait.txt`](../dynamic_wait.txt)  
**Target C modules:** [`sgauto.h`](../../mods/src/sgtap/sgauto.h), [`sgdl.c`](../../mods/src/sgtap/sgdl.c), [`sgpeel.c`](../../mods/src/sgtap/sgpeel.c), [`sgcurve.h`](../../mods/src/sgtap/sgcurve.h), [`sgtilt.c`](../../mods/src/sgtap/sgtilt.c), [`sgwait.c`](../../mods/src/sgtap/sgwait.c)

> **Primary rule:** before every algorithm change, follow the [pre-change protocol](../tilt_physics_notes_PL.md#obowiązkowy-protokół-przed-każdą-większą-zmianą-algorytmu-tilt). No threshold change enters `v1.5.x` without host ASan/UBSan tests and a `BEFORE → AFTER` check in **Tilt Sim Lab (A/B Test)** / `log_audit.py --sim`.

---

## 1. Goal of v2.1 & Diagnosis from Real Prints (`v1.5.4–v1.5.6`)

Analysis of 26 `peel.csv` sessions (including `auto_mode_test` 28/29/30.12, `DD_Pumpkin_Lychee` `L1–L1037` / full `L1–L3728`, `KorokDiorama-figures`, and community `Aaliyah_and_Oliver_Plate_1`) plus the literature/patents in [`plan_tilt_physics_v2_PL.md`](plan_tilt_physics_v2_PL.md#51-co-mówi-literatura-naukowa-i-inżynieria-branżowa) highlighted five concrete issues in `v2.0`:

### 1.1 Preset Ladder vs Stock (`72°/s` Normal / `144°/s` Fast)
- Stock Saturn 4 Ultra has no speed below `72°/s` (Normal), while Fast runs a constant `144°/s` through the full `140°` stroke with no strain-gauge protection.
- `v2.0` `Delicate` (`50°/s`) was artificially slower than stock Normal on light layers despite closed-loop 40 Hz control.
- `v2.0` `Fast` (`100°/s`, `lim_max = 8000 g`, `min_deg = 44°`, `DW = 0.5 s / 0.5 s`) was too close to `Balanced` (`80°/s`, `8000 g`, `44°`, `0.5 s / 0.5 s`).

### 1.2 Static Adhesion (Wu et al. 2017 CZM) & Two Dynamic Lift Stalls
- Cohesive zone modeling (CZM) for tilting vats and real printer logs show **~75–85% of peel force is static adhesion $F_{\text{static}}$**:
  - `auto_mode_test` (`28.12` vs `29.12`, both worn FEP, `n=721`): raising `S1` from `60.8 → 100°/s` increased `peak_g` by only `+22.5%` (exponent $\alpha \approx 0.40$).
  - Mid-print profile switch (`29.12`, `L1150–1170`): jumping `50 → 100°/s` added only ~`+10%` to the peak.
- **Stall #1 — Post-raft climb stall (`DD_Pumpkin L16–L158`):** on pure supports (`8.2 cm²`, Anycubic Standard), `S1` got stuck at **`22–29°/s` for over 140 layers** — below its own `static_floor = 40°/s` (`Fast`). Cause: anti-windup in [`sgdl.c:511-522`](../../mods/src/sgtap/sgdl.c#L511-L522) only trained the baseline from `c->f >= 0.85` when slowing down from high speed, not when climbing up from `10°/s` after the raft.
- **Stall #2 — Deadband stall (`DD_Pumpkin L351–L463`):** deadband `band_lo = (c->f < 0.70 ? 0.95 : 0.82) * lim` ([`sgdl.c:472`](../../mods/src/sgtap/sgdl.c#L472)) froze `Fast` at **`78.5°/s` for 113 layers** at `6.6–7.1 kg` (more than `1 kg` below the `8.0 kg` limit, `chatter = 0–2 g`).

### 1.3 Stefan's Law ($F \propto \eta R^4 / h^3$) & 4 Leveling Springs (Mrázek)
- **`LOW_Z_FAST_RETURN` appeared on all 3 recent prints:** `KorokDiorama L38–48`, `auto_mode_test L39–53`, `DD_Pumpkin L44–56`. When `Z < 4 mm`, the effective radius $R$ in Stefan's squeeze-film equation is **the entire build plate**, not the tiny support tips (`0.1 cm²`). An overly fast `Return S2` compresses the 4 leveling springs (`squish 3.5–4.8 kg`), and `Dynamic Wait` pays for it with `10–45 s/layer` pauses (`13.1 min` in `DD_Pumpkin L16–50`, 8× `Max wait = 45 s`).
- **Opposite issue in clean body layers (`Z >= 5 mm`, `squish < 400 g`):** non-exposure time is dominated by `Dynamic Wait` (`34.9 min` on `auto_mode_test`, 61% of body layers sitting on the `≤0.75 s` floor despite `t_tail = 140 ms`) and `Return S2` (`14.6 min`, braking from `20–30°`), rather than `Release S1` (`22.4 min`).

### 1.4 Progressive Peel & Active Reflow (Prusa SL1S + Wu et al.) vs `staggered_multi` Bug
- A tilting vat actively stirs resin during motion, so excess stroke past separation does not improve reflow (median `stop_deg - sep_deg` was `27–29°`).
- **Threshold bug in [`sgpeel.c:704`](../../mods/src/sgtap/sgpeel.c#L704):** `staggered_multi` (`max_island_ymax < ymax - 0.08`) forced **`MULTI_GATE = 74°` for 466 layers (`L200–666`)** on `DD_Pumpkin` because a few tiny supports sat at `y = 0.97` behind a `13.3 cm²` main shell (`y = 0.89`). At `L666 → L667`, a `~0.1 mm` shift dropped `stop_deg` from **`75.6°` to `50.3°`** (`MIN_ANGLE`), after which the next **370 layers** peeled cleanly (`chatter 0–1 g`, `pull_guard = 0`).

### 1.5 Lateral Shear & Twist (Formlabs `US 10,201,963`, `10,926,457`, `11,590,689` + `KorokDiorama`)
- The main downside of a tilting vat is **asymmetric lateral shear / bending moment** on slender parts and thin supports.
- **Safety prerequisite** before raising `S1` to `100–128°/s`:
  1. Calibrate the dead `SGCURVE_F_CHATTER` threshold (previously `max(90 g, 0.12 * peak_g) = 264 g`, which missed 102 layers of `11–36 g` oscillation in `KorokDiorama`).
  2. Hold `c->f *= ramp` in `sgdl.c` after `WORK_DROP` / `SHAPE_SHIFT` on stable `cm2`, so partial detachment never speeds up peeling.

---

## 2. Blooming Physics & `Dynamic Wait` Calibration Protocol (Stage 0)

Previously `dw_grad` (g/s) was a conservative estimate. Calibration is anchored on the lateral outflow from decompressing build-plate springs:

### 2.1 Lateral Outflow Velocity Model
$$v_{\text{lat}} \approx \frac{R}{2\,h} \cdot \frac{1}{k}\left|\frac{dF}{dt}\right|$$

where $R$ is island radius, $h$ is layer height, $k \approx 20\text{–}50\text{ g/µm}$ is effective frame/spring stiffness, and $\left|\frac{dF}{dt}\right|$ is the live `squish` decay rate.

- For `h = 35 µm` and a solid pumpkin wall (`R ≈ 20 mm`): multiplier $\frac{R}{2h} \approx \mathbf{285}$ — even `1 µm` of settling during UV pushes resin laterally by ~`0.28 mm` (`12–15 px`, visible blooming).
- For pure supports (`R ≈ 1 mm`): multiplier $\frac{R}{2h} \approx \mathbf{14}$ (**20× smaller**), and supports are removed after printing.

### 2.2 Raw `wait_bins` (`100 ms` bins) from `DD_Pumpkin_Lychee`

| Layer | Geometry | `squish_g` | Observation from raw `wait_bins` / CSV | Takeaway |
|---|---|---:|---|---|
| **`L25`** | supports `isl = 0.1 cm²`, `Z = 0.88 mm` | `4934 g` | Real decay: `@5s +1289 g (−252 g/s)` → `@15s +409 g (−35 g/s)` → `@30s +90 g (−13 g/s)`, ended **`38.9 s`** | Force decayed continuously, but waiting down to `4–8 g/s` for pure supports was unnecessary |
| **`L100`** | supports `isl = 0.1 cm²`, `Z = 3.5 mm` | `873 g` | `873 → 195 → 3 → 0 g` — flat after **`0.2 s`** | Remaining wait up to `0.7 s` was strictly the `dw_min / dw_win = 0.5 s` floor |
| **`L250`** | wall `18.9 cm²` (`isl = 11.4`) | `710 g` | Still `+14 g` (`−20 g/s`) at `+3.2 s`, ended **`4.58 s`** | Real outflow; requires calibrated $C_{\text{bloom}}$ |
| **`L500`** | wall `17.6 cm²` (`isl = 14.6`) | `431 g` | `@0.5s +43 g (−100 g/s)` → `@1.0s +16 g` → `@1.5s +1 g`, ended **`1.95 s`** | Real outflow during the first `1.0–1.5 s` |
| **`L750`** | wall `15.0 cm²` (`isl = 12.9`) | `245 g` | `+1 g` by **`0.8 s`** | Fast settling in warmer resin |
| **`L920`** | wall `21.6 cm²` (`isl = 12.4`) | `418 g` | `@0.5s +90 g (−150 g/s)` → `@1.0s +46 g` → `@1.5s +16 g` → `@2.2s +2 g`, ended **`2.75 s`** | Candidate for ~`40%` reduction when blooming threshold is `15–30 g/s` |

### 2.3 Blooming Threshold Calibration Result (Stage 0 — Completed 2026-12-31)
- **Generator / automation:** `python3 tools/gen_blooming_test.py` → [`out/blooming_test/blooming_cal_45x45x16mm.stl`](../../out/blooming_test/blooming_cal_45x45x16mm.stl) (`45×45×16.0 mm`, `458` layers @ `35 µm`, solid cross-section `~20 cm²`, `1 mm` bottom chamfer, 5 marker notches at `L50/131/211/291/371`), automated via [`tools/blooming_auto.py`](../../tools/blooming_auto.py).
- **Conditions (*worst-case*):** `s4u12k_revB` (40 Hz), **`Anycubic ECO UV Resin`** *(high-viscosity test resin)*, new FEP, log `20261231_121923_8c249512_blooming_cal_45x45x16mm.lumen.csv.gz`.

![Blooming calibration — 5 dw_grad bands](../images/blooming_cal_45x45x16mm_annotated.svg)

| Band (notch) | Threshold | `wait` med | `squish` | `exp_g0` | Real `dF/dt` | Visual wall assessment |
|---|---|---:|---:|---:|---:|---|
| `L1–49` *(base + chamfer)* | `5 g/s` | `25.45 s` | `4142 g` | `593 g` | `6.4 g/s` | Clean base, no distortion |
| **Band 1:** `L50–130` | **`5 g/s`** | `22.82 s` | `2080 g` | `349 g` | **`6.3 g/s`** | **Reference — 100% uniform matte** |
| **Band 2:** `L131–210` | **`15 g/s`** | `10.93 s` | `1737 g` | `206 g` | **`16.5 g/s`** | **Zero blooming** (minimal light-reflection shift; `wait` **−52%**) |
| **Band 3:** `L211–290` | **`30 g/s`** | `6.53 s` | `1534 g` | `355 g` | **`32.9 g/s`** | Smooth wall without overrun, slight sheen shift (`wait` **−71%**) |
| **Band 4:** `L291–370` | **`60 g/s`** | `3.80 s` | `1329 g` | `456 g` | **`73.2 g/s`** | Glossier edge, near limit, still no foam (`wait` **−83%**) |
| **Band 5:** `L371–457` | **`DW OFF`** | `0.06 s` | — | `3125 g` | *(no wait)* | **Severe blooming** — rough, gelatinous overrun across full wall |

- **Calibration takeaway ($C_{\text{bloom}}$):** on a solid `45×45 mm` block in high-viscosity resin, physical blooming appears only **above `60 g/s`**, while **`15 g/s`** (Band 2) is completely clean. This sets a safe solid-wall ladder (`40 Hz`): **`Delicate` `4.2–6.0 g/s`** (Band 1), **`Balanced` `7.0–10.0 g/s`** (Band 1–2), **`Fast` `11.2–15.0 g/s`** (Band 2).

### 2.4 *Geometry-Aware Wait* Rule (Implemented in Stage 2)
- **Raft (`in_raft`):** unchanged, full strictness (`dw_min = 2.0 s`, `dw_max = 60 s`).
- **Pure supports outside raft (`!in_raft && max_isl_cm2 < 0.5`):** `dw_grad` **`2.5–3×` looser** (smooth blend across `0.5..1.5 cm²` with a safety clamp) — eliminates 35–45 s pauses on `L16–30`.
- **Solid walls (`max_isl_cm2 >= 1.5`):** `Delicate` `2.5→3.6 g` / `0.6 s` (`4.2–6.0 g/s`), `Balanced` `3.5→5.0 g` / `0.5 s` (`7.0–10.0 g/s`), `Fast` `4.5→6.0 g` / `0.4 s` (`11.2–15.0 g/s`) + on `Fast @ 40 Hz`: `dw_win = 0.4 s / dw_min = 0.4 s`.

---

## 3. Tilt Physics v2.1 Algorithm Summary (6 Modules)

### 3.1 Preset Ladder

| Parameter | `v2.0 (v1.5.6)` Bal / Fast | **v2.1 Delicate (`0`)** | **v2.1 Balanced (`1`)** | **v2.1 Fast (`2`)** |
|---|---:|---:|---:|---:|
| **`Release S1`** *(base)* | `80 / 100°/s` | **`72°/s`** | **`100°/s`** | **`128°/s`** |
| **`Release S2`** *(vfast)* | `136 / 144°/s` | **`120°/s`** | **`140°/s`** | **`144°/s`** |
| **`stress_g`** | `400 / 540 g/cm²` | **`320 g/cm²`** | **`480 g/cm²`** | **`640 g/cm²`** |
| **`lim_max` ceiling (S4U / M5U)** | `8.0 / 5.0 kg` | `8.0 / 5.0 kg` | **`8.5 / 5.5 kg`** | **`10.0 / 6.5 kg`** |
| **DL `band_lo` (`f >= 0.7`)** | `0.82 × lim` | `0.82 × lim` | **`0.86 × lim`** | **`0.90 × lim`** |
| **DL `step_up`** | `1.08` | `1.06` | `1.08` | **`1.12`** |
| **`Return S2` (light → solid)** | `96→50 / 120→56°/s` | **`72→42°/s`** | **`108→56°/s`** | **`128→68°/s`** |
| **`DW` 40 Hz (`win / min / grad`)** | `0.5 / 0.5 / 2.5–4.0 g` | **`0.6 / 0.7 / 2.5→3.6 g`** | **`0.5 / 0.5 / 3.5→5.0 g`** | **`0.4 / 0.4 / 4.5→6.0 g`** |
| **`DW` 5 Hz (`win / min`)** | `1.0 / 1.0 s` | `1.2 / 1.2 s` | `1.0 / 1.0 s` | `1.0 / 1.0 s` |

**Synced C files:** [`sgauto.h`](../../mods/src/sgtap/sgauto.h) (presets, `lim_max`, DW), [`sgdl.c`](../../mods/src/sgtap/sgdl.c) (`band_lo`, `step_up`), [`sgtilt.c`](../../mods/src/sgtap/sgtilt.c) (including `base_r1_preset` in `dl_ctl_update_auto_ex2` and `man_cfg` / WebGUI `Load *`).

### 3.2 Dynamic Lift ([`sgdl.c`](../../mods/src/sgtap/sgdl.c) + [`sgtilt.c`](../../mods/src/sgtap/sgtilt.c))
- Per-preset `band_lo` (for `f >= 0.70`) and `step_up` (`1.06 / 1.08 / 1.12`).
- **Post-raft anti-windup recovery:** when speed sits below `static_floor = 40%` of preset, `clean_aw == 1` (`chatter == 0`, no `OVERHANG`/`SUC_GUARD`), and `peak_g <= 1.08 * lim_eff`, allow climbing up to `static_floor` (eliminates the 140-layer `L16–158` stall).
- **Damage ramp-hold:** on stable `cm2`, hold `c->f *= ramp` when `sgcurve.h` flags `WORK_DROP`, `SHAPE_SHIFT`, or `CHATTER` (`dl_ctl_hold_ramp`, 4 / 4 / 2 layers).

### 3.3 Support Twist & Chatter Protection ([`sgcurve.h`](../../mods/src/sgtap/sgcurve.h) + [`sgauto.h`](../../mods/src/sgtap/sgauto.h))
- Calibrated `SGCURVE_F_CHATTER`: replaced fixed `max(90 g, 0.12 * peak_g)` with a threshold relative to `chatter_ema` (floor `max(14 g, 0.8% peak_g)` + `4.5× chatter_ema` after 4 clean layers, reset on large geometry jumps).
- Predictive feature `support_stretch` (`d(sep_deg)/dL > 0` while `d(peak_g)/dL < 0` on constant `cm2`) — queued for ML / v2.2.

### 3.4 Stefan-Law `Return S2` Split ([`sgauto.h`](../../mods/src/sgtap/sgauto.h))
- **Root cause in `v1.5.6`:** `(5 - z_mm) / 4` attenuated protection down to `0.375` by `Z = 3.5 mm`, `last_squish_g` guard started only at `3500 g`, and thin resin (`visc_idx < 1.0`) let `v_clamped >= 0.85` accelerate `Return S2`.
- **Low-Z (`Z < 4.0 mm`):** full weight `z_w = clamp(5 - z_mm, 0, 1)` (`1.0` for `Z ≤ 4.0 mm`), `sq_u = clamp((last_squish_g - 1400) / 1000, 0, 1)`, block acceleration `v_clamped < 1.0` when `last_squish_g > 1800 g`, and smooth braking threshold `sq_thr = 3500 - 1300 * clamp(5 - z_mm, 0, 1)` (`2200 g` for `Z ≤ 4.0 mm` → `3500 g` at `Z = 5.0 mm`) **regardless of `max_isl_cm2`**.
- **Clean body (`Z >= 5.0 mm && last_squish_g < 400 g`):** lower `ret_ang` from `20–30°` to **`16–18°`** with the faster `Return S2` ladder from Section 3.1.

### 3.5 `staggered_multi` / `MULTI_GATE` Fix ([`sgpeel.c:704`](../../mods/src/sgtap/sgpeel.c#L704))
- Exception for a single dominant island with a minor tail of trailing supports: when `max_island_cm2 >= 0.65 * cm2` and `((cm2 - max_island_cm2) < 1.5 cm² || ((cm2 - max_island_cm2) < 2.5 cm² && (ymax - max_island_ymax) <= 0.16))`, compute the gate from the dominant island instead of forcing `MULTI_GATE = 74–75°` for a stray support at `y = 0.97`.

### 3.6 `Dark Cure` (`Wait After Cure`, Prusa SL1S / Mrázek)
- Default **`OFF`** (~`8–10 min` penalty per `1600` layers). Revisit as an option only if `128°/s` prints show green-layer tearing.

### 3.7 `visc_idx` Weights (`60/30/10` vs `50/25/25`)
- **Offline comparison complete** across `DD_Pumpkin v2.0`, `DD_Pumpkin v2.1`, and `auto_mode_test`:
  - Body medians are nearly identical (`0.941/0.941`, `0.855/0.853`, `0.807/0.800`);
  - `MidZ (5–15 mm)` thick-resin responsiveness is slightly sharper (`+0.018`: `1.311→1.329`, `1.245→1.263`);
  - final reading shows slightly less `wait_s` bias (`0.635→0.608`, `0.741→0.728`, `0.621→0.583`).
- Clean decoupling improvement from `dw_grad` changes; **implemented (`60/30/10`) in Stage 4** in `sgauto_update_viscosity()`.

### 3.8 Unified Physical Reflow-Angle Model & Next-Layer Lookahead ([`sgpeel.c`](../../mods/src/sgtap/sgpeel.c), [`sgauto.h`](../../mods/src/sgtap/sgauto.h), [`sgtilt.c`](../../mods/src/sgtap/sgtilt.c), [`sglayer.c`](../../mods/src/sgtap/sglayer.c))
- **Motivation (PR #57 follow-up):** the original `%` of LCD area rule (`0.24 × LCD_AREA_CM2`) with a hard `LARGE_PART = 140°` jump had three physical issues:
  1. The same `29 cm²` part got `140°` on Mars 5 Ultra vs `~57°` on Saturn 4 Ultra 12K (`2.25×` area ratio vs `1.58×` vat lever-arm ratio: `77.76 mm` vs `122.88 mm`).
  2. Hard cliff at `24%` LCD jumped `+55..68°` over a `0.3 cm²` change.
  3. Linear area/angle scaling instead of reflow radius $R \propto \sqrt{A}$ and real crank gap $h \propto 1 - \cos\theta$.
- **Unified physical equation (Full Auto + Manual `peel auto 1`):**
  - Equivalent radius of largest island: $R_{\text{mm}} = 10\sqrt{A_{\text{isl}}/\pi}$.
  - Required reflow gap: $h_{\text{need}} = 0.15 + 0.045 \cdot R_{\text{mm}}\ [\text{mm}]$ (multiplied in Full Auto by $1 + 0.25 \cdot \text{clamp}(\text{visc} - 1.20,\ 0,\ 1)$ since reflow time $\tau \propto \eta/h^3$).
  - Full physical vat gap at $y$ (~`3°` vat tilt at `140°` crank): $h_{\max}(y) = 0.077 \cdot \text{SG\_LCD\_MM\_H} \cdot (1 - 0.68\,y)$, where `SG_LCD_MM_H` = `77.76 mm` (M5U), `118.37 mm` (S4U 16K), `122.88 mm` (S4U 12K).
  - Required crank angle: $\theta = \arccos\!\bigl(1 - (1 - \cos 140^\circ)\cdot h_{\text{need}} / h_{\max}(y)\bigr)$, smoothly up to `134°` (`LARGE_PART` / full `140°` at `frac >= 0.96`, **zero cliff**), floored at `44/48°` (Full Auto) or user `min_deg` (Manual).
- **Next-layer lookahead (`sglayer_seq` + `sp_det_next_geom`):** active in **both** Full Auto and Manual (`peel auto 1`). When SPI delivers frame `N+1` while peeling layer `N`, `sp_poll` recomputes `sp_auto_gate` for `N+1` and may raise (never lower) the angle gate before braking.
- **Tilt Sim Lab A/B gate (3 real models × 3 presets, `0` `early_stop`, `0` `overload`):**
  - `auto_mode_test` (`1634` l.): `0.00 min` delta (`94.70 / 78.80 / 76.60 min`).
  - `support_mk16a1_body`: `−0.1 / −0.3 / 0.00 min` (`158.10 / 122.50 / 114.30 min`).
  - `DD_Pumpkin_Lychee` (`3728` l., shell near rear hinge `y = 0.85–0.89`): `+3.5 / +6.4 / +7.4 min` (`+0.7..1.8%` on ~7 h print) in exchange for `~1.05 mm` real reflow gap at the hinge.
  - Same `24.9 cm²` part (`y = 0.6..0.8`): **M5U `72.9–85.2°`** (matches PR #57 test print), **S4U 12K `56.4–65.2°`** (identical `1.42 mm` physical gap).

---

## 4. Estimated Time Savings vs `v1.5.6` & Live Verification Result

| Print | `S1 → 128°/s` | DL fix (`band_lo` / floor / `10 kg`) | `MULTI_GATE` fix | Faster `Return S2` (body) | `DW 0.4 s` (40 Hz) | **Total** |
|---|---:|---:|---:|---:|---:|---:|
| **`auto_mode_test`** (`1634` l., was `130 min`) | `−2.9 min` | `−1.4 min` | `0 min` | `−1.3 min` | `−4.0 min` | **`~−9.6 min`** |
| **`DD_Pumpkin_Lychee`** (`L1–1037` slice) | `−1.2 min` | **`−6.3 min`** | **`−3.7 min`** | `−1.8 min` | `−2.5 min` | **`~−15.5 min`** *(`3728` l. est.: `~−35..45 min`)* |

- **Actual full live print (`DD_Pumpkin_Lychee`, `s4u12k_revB`, Full Auto `Fast`, `3721` stitched layers):**
  - Total peel span: `344.7 min (5.74 h)` → **`318.3 min (5.30 h)`** (**`−26.4 min` / `−7.7%`** raw; **`~−32.6 min` / `−9.5%`** normalized for `+6.3 min` extra exposure `126.4 → 132.7 min`, `expo_set 2.0 → 2.1 s`).
  - Phase breakdown: `wait 163.1 → 138.9 min` (**`−24.2 min`**, pure `wait_s 110.5 → 91.8 min`), `lift 47.8 → 40.1 min` (**`−7.7 min`**).
  - Low-Z (`L15–50`): `788 → 458 s` (**`−42%`**), **`WAIT_MAX: 8 → 0`**, **`LOW_Z_FAST_RETURN: 11 → 0`**, `HIGH_SQUISH ≥3500 g: 50 → 40`.
  - Safety: **`pull_guard = 0`**, `suction >= 2 = 0`, `WORK_DROP = 0`, `SHAPE_SHIFT = 0`, `brake_dist = 1.90°` at `128°/s`.

---

## 5. Validation Gates & Rollout Order

- [x] **Stage 0 — Calibration & baseline data:** 5-band blooming test (`45×45×16 mm`, `Anycubic ECO UV Resin`, Section 2.3 + [`blooming_cal_45x45x16mm_annotated.svg`](../images/blooming_cal_45x45x16mm_annotated.svg)) and full `DD_Pumpkin_Lychee` baseline (`L1–L3728`) in [`../tilt_log_cases_PL.md`](../tilt_log_cases_PL.md).
- [x] **Stage 1 — C safety fixes:** `SGCURVE_F_CHATTER` (EMA `chatter_ema`), `dl_ctl_hold_ramp` on `WORK_DROP`/`SHAPE_SHIFT`/`CHATTER`, Low-Z Stefan guard (`Z < 4–5 mm`), `minor_tail` exception in `staggered_multi` + host ASan/UBSan tests (`sgautotest`, `sgdltest`, `sgpeeltest`, `sgcurvetest`, `sgheattest`), ARM build `s4u12k_revB` (`AA=1`), and **Tilt Sim Lab** (`sil_asan_smoke` + `make test`).
- [x] **Stage 2 — v2.1 preset ladder & *Geometry-Aware Wait*:** presets (`320/480/640 g/cm²`, `72/100/128°/s`, `lim_max` S4U `8.0/8.5/10.0 kg` & M5U `5.0/5.5/6.5 kg`), per-preset `band_lo` (`0.82/0.86/0.90`) & `step_up` (`1.06/1.08/1.12`), post-raft anti-windup recovery (`dl_ctl_update_auto_ex2`), clean-body `ret_ang 16–18°`, *Geometry-Aware Wait* (`4.2–6.0 / 7.0–10.0 / 11.2–15.0 g/s` on solid walls + `2.5–3×` looser on pure supports `< 0.5 cm²`), WebGUI sync (`Load *`, tooltips) + ASan/UBSan (`5/5`) and ARM build `s4u12k_revB`.
- [x] **Stage 3 — A/B gate:** **Tilt Sim Lab (`v2.0 HEAD → v2.1`)** across `DD_Pumpkin_Lychee`, `auto_mode_test`, `support_mk16a1_body`, `suction_test_tower` (× 3 presets): **`0` new `HIGH` alerts**, fewer `MED` alerts (`DD_Pumpkin Fast 2→1`, `auto_mode Delicate 1→0`), time saved `DD_Pumpkin Fast −79.9 min`, `auto_mode Fast −7.0 min` (`Wait −22%`), `Delicate −41.1 min`.
- [x] **Stage 4 — Live 1:1 verification print & final follow-ups (M5U / brake seed / chatter corner / `visc_idx`):**
  - [x] 1:1 live verification print & physical inspection OK on `s4u12k_revB` (`DD_Pumpkin_Lychee`, Full Auto `Fast`, `318.3` vs `344.7 min`, `~−32.6 min` expo-normalized, `0` `WAIT_MAX`/`LOW_Z_FAST_RETURN`/`pull_guard`), recorded in [`../tilt_log_cases.md`](../tilt_log_cases.md) (Case #5) and [`../tilt_physics_notes.md`](../tilt_physics_notes.md);
  - [x] scaled `last_squish_g` thresholds in `sgauto.h` via `sgauto_sq_scale()` (`1.0` S4U, `0.625` M5U) + `test_m5u_squish_scale()` verified on both S4U and M5U ASan/UBSan;
  - [x] raised `SP_BRAKE_DEFF_INIT` in `sgpeel.c` from `400.0` to `1400.0 deg/s²` (`< 2.0°` lead @ `72°/s`) + `sgpeeltest.c` check;
  - [x] fixed `sgcurve.h` post-peel floor-corner `chatter` false positives using `2.0 * min(|df1|, |df2|)` + `L457` immunity test in `sgcurvetest.c`;
  - [x] switched `visc_idx` weights to `60/30/10` in `sgauto.h`; verified 6/6 host ASan/UBSan suites, `s4u12k_revB` ARM `AA=1` build, and Tilt Sim Lab (`sil_asan_smoke` + `make test`).
