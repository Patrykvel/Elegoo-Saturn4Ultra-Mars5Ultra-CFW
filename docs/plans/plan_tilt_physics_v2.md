**Language:** English | [Polski](plan_tilt_physics_v2_PL.md)

# Tilt Movement Physics Redesign Plan — **Full Auto Physics v2**

**Status:** Stage 0 calibrated & verified *(7 real 12K + 16K prints; ready for Stage 1 C implementation)*  
**Targets:** 6/6 (`s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B`)  
**Related docs:** [`plan_full_auto_tilt.md`](plan_full_auto_tilt.md) · [`tilt_automation_audit.md`](../tilt_automation_audit.md) · [`dynamic_tilt.txt`](../dynamic_tilt.txt) · [`dynamic_wait.txt`](../dynamic_wait.txt)  
**Related modules:** `mods/src/sgtap/sgauto.h`, `sgdl.c`, `sgpeel.c`, `sgcurve.h`, `sgtilt.c`, `sgwait.c`, `tools/analysis/log_audit.py`

---

## 1. Review of External Literature and Our Empirical Data

### 1.1 Academic Literature and Industry Engineering

1. **Jan Mrázek (`blog.honzamrazek.cz` — *mind.dump()*):**
   * **Strain-gauge experiments ("the huge peel force myth"):** pure adhesion between the cured layer and FEP film is relatively modest. The largest, destructive forces (`10–20 kg`) during a print cycle come primarily from viscous squeeze-film flow resistance governed by **Stefan's law for squeeze flow**:
     $$F = \frac{3\pi\,\eta\,R^4}{2\,h^3}\,\frac{dh}{dt}$$
     where $\eta$ is dynamic resin viscosity, $R$ is the island cross-section radius, $h$ is gap thickness, and $\frac{dh}{dt}$ is the closing velocity. The $R^4$ and $1/h^3$ terms dominate — the sharpest pressure spike happens only in the final fractions of a millimeter before the bottom.
   * **Frame and build-plate spring deflection:** on Saturn 4 Ultra and Mars 5 Ultra, the build plate floats on **4 self-leveling springs**. Returning the vat too quickly compresses those springs; if UV fires before resin drains out and springs relax, you get *blooming*, elephant's foot, swollen bottom layers, and delamination.
   * ***Wait Before Print* (pre-exposure settling time):** the decisive surface-quality parameter — handled more accurately here than UVTools static area estimates via 40 Hz `Dynamic Wait` and the new *Squish Viscosity Index* (`t_tail` from `+0.3 s`).
   * ***Wait After Cure* (*dark polymerization*):** free-radical polymerization continues for roughly `0.5–1.5 s` after UV switches off. A short pause before motion starts strengthens the fresh ("green") layer, forming the physical basis of fast ("Vroom") print profiles.

2. **Xiangquan Wu, Qin Lian, Dichen Li & Zhongmin Jin (2017)** — *"Tilting separation analysis of bottom-up mask projection stereolithography based on cohesive zone model"* (*Journal of Materials Processing Technology*, Vol. 243, pp. 184–196) and **Yayue Pan & Haiyang He (2017)** — *"Study of separation force in constrained surface projection stereolithography"* (*Rapid Prototyping Journal*):
   * **Cohesive Zone Model (CZM) for tilting vats:** unlike vertical Z-lift (simultaneous separation across the entire area $A$), a tilting vat drives a **progressive crack-front propagation** (like peeling tape from one edge).
   * **Front width vs. area:** peak force $F_{\max}$ depends primarily on the **instantaneous peel-front width $W_x$**, cohesive system stiffness, and viscosity, while total work $\int F\,d\theta$ grows with cross-section area and distance from the hinge.
   * **Angular velocity $\omega$:** higher $\omega$ raises apparent fracture energy (viscoelastic component and negative pressure under the peel front), yet **does not eliminate the baseline resin–FEP fracture adhesion** ($F_{\text{static}}$).

3. **Formlabs** (US patents `10,201,963`, `10,926,457`, `11,590,689` — *Systems and methods for an improved peel operation during additive fabrication*):
   * Hinge-and-lever mechanics lower peak force by converting simultaneous pull-off into a traveling peel line.
   * **Physical trade-off of a tilting vat:** it introduces **asymmetric lateral shear and bending torque (*lateral shear / twist*)**, especially dangerous for tall, slender parts suspended from narrow support tips.

4. **Prusa Research — Original Prusa SL1 / SL1S SPEED** (`prusa3d/Prusa-Firmware-SL1`, FW 1.8.0+):
   * The only other open-source firmware for a tilting-vat printer. It dropped opaque presets (*Fast / Slow / High Viscosity*) in favor of **3 simple physical controls**:
     1. `Area Fill Threshold` — selects speed and delay profile based on layer cross-section area,
     2. `Delay Before Exposure` — primary lever for high-viscosity resins,
     3. `Delay After Exposure` — *dark curing* pause before peel starts.
   * It also highlights that **vat rocking itself actively mixes resin and speeds up reflow** far more effectively than vertical Z lift — so over-traveling tilt angle solely for resin refill is unnecessary.

5. **What sets this CFW apart:** none of the sources above (neither Prusa, Formlabs, nor academic literature) previously combined a **40 Hz closed-loop strain gauge with live native RLE frame decoding** on a tilting vat.

---

### 1.2 Empirical Data Across 7 Real Prints (`12K` thin + `16K` viscous resin)

| Print | Median `cm²` | Median `peak_g` | Stress (`g/cm²`) | `peak°` | `sep°` | `stop°` | `V1` | `squish` | Time/layer |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `mk16a1_body` *(12K, thin)* | `1.3` | `664 g` | `495` | `10.2°` | `19.4°` | `48.2°` | `70 °/s` | `0 g` | `4.0 s` |
| `auto_mode_test` *(12K, thin)* | `3.2` | `1398 g` | `409` | `11.6°` | `21.4°` | `53.2°` | `67 °/s` | `54 g` | `3.8 s` |
| `Island_test` *(12K, thin)* | `1.8` | `338 g` | `159` | `13.6°` | `42.9°` | `61.2°` | `70 °/s` | `0 g` | `4.1 s` |
| `Cones_v3` *(12K, thin)* | `1.9` | `1603 g` | `811` | `10.1°` | `18.5°` | `47.8°` | `70 °/s` | `0 g` | `4.0 s` |
| `suction_tower` *(12K, thin)* | `2.3` | `1438 g` | `543` | `9.8°` | `18.1°` | `47.7°` | `70 °/s` | `124 g` | `8.7 s` |
| `Siraya_v5` *(12K, thin)* | `0.5` | `1313 g` | `1828` | `11.7°` | `32.5°` | `48.0°` | `100 °/s` | `481 g` | `9.5 s` |
| `KorokDiorama-Base` *(16K, viscous, 2,194 l.)* | `21.7` | `3733 g` | `190` | `12.2°` | `17.5°` | `71.2°` | **`10 °/s`** | `791 g` | `12.1 s` |

**Force scaling with area (3,764 thin-resin layers + `KorokDiorama`):**
* `0.3–1.0 cm²` (`n=869`): median `362 g` (`530 g/cm²`)
* `1.0–2.0 cm²` (`n=1,028`): median `609 g` (`464 g/cm²`)
* `2.0–4.0 cm²` (`n=736`): median `1,272 g` (`428 g/cm²`)
* `4.0–7.0 cm²` (`n=650`): median `1,744 g` (`342 g/cm²`)
* `7.0–11.0 cm²` (`n=481`): median `2,899 g` (`316 g/cm²`)
* `21.7 cm²` *(viscous, `KorokDiorama`)*: median `3,733 g` (`190 g/cm²`)

**Peak-force sensitivity to peel speed (`auto_mode_test`, `cm² ∈ [2..5]`, `n=401`):**
* `≤ 35 °/s` (`n=80`): median **`414 g/cm²`**
* `36–65 °/s` (`n=60`): median **`389 g/cm²`**
* `> 65 °/s` (`n=261`): median **`483 g/cm²`**

Takeaway: **a 3× slowdown trims peak force by only ~`15–20%`**, because **`~75–85%` of the resistance is static adhesion $F_{\text{static}}$** (set by resin chemistry, exposure, FEP tension, and peel-front width), not motor speed.

**Body correlations in `KorokDiorama` (`n=1,785`, suction excluded):**
* `peel_cm2`: $r(\text{peak\_g}) = -0.189$, $r(\text{work}) = +0.426$
* `peel_peak_band_cm2`: $r(\text{peak\_g}) = +0.131$, $r(\text{work}) = +0.241$
* `peel_max_isl_cm2`: $r(\text{peak\_g}) = -0.004$, $r(\text{work}) = -0.047$
* `peel_ymax`: $r(\text{peak\_g}) = -0.219$, **`r(work) = +0.686`**

**Inverted protection in current `Full Auto v1`:**
* `auto_mode_test` *(small part `3.3 cm²`)*: `lim_eff = 1,780 g` → effective **`540 g/cm²`**, median `Release V1 = 67 °/s`, `0%` of layers pinned at `≤ 12 °/s`.
* `KorokDiorama` *(heavy base `21.8 cm²`)*: `lim_eff = 3,830 g` → effective **`175 g/cm²`**, median `Release V1 = 10 °/s`, **`77.0%`** of layers pinned at the speed floor.

---

## 2. Physics Audit of Current Control (6 Identified Gaps)

1. **Constant `Max peel force` in `Manual` plus double `peak_band × A^0.75` area cut and no support-neck model (`sgauto.h:222-275`):**
   * First `peak_band_cm2` trims area to a ~28 mm Y-band (`24.4 → 10.9 cm²`), then `4.0 * (mono / 4.0)^0.75` cuts it a second time (`→ ~8.5 cm²`), and the hard `6,000 g` cap further clips large bases.
   * There is no distinction between `20 cm²` standing on solid walls/plate and `20 cm²` hanging off `2 cm²` of thin supports (*support neck*).

2. **`sgdl.c` treats speed as a linear force regulator + `75–100%` deadband trap (`sgdl.c:21, 307`):**
   * Whenever `limit < F_static`, the controller winds down to `10 °/s`, recovering only teens-percent of force at the cost of extra hours.
   * In `KorokDiorama`, out of `1,840` layers pinned at `≤ 14 °/s`, **`1,090` layers were BELOW `lim_eff`**, yet `DL_BAND_LO = 0.75` froze them at `10 °/s` (the remaining `750` layers had $F_{\text{static}} > \text{lim\_eff}$).

3. **Missing TMC5130 braking-distance lead compensation (`VMAX = 0` in `sgtilt.c:1698`):**
   * At the TMC5130 deceleration ramp ($D_{\max} \approx 55\,^\circ/\text{s}^2$), braking from `vfast = 50 °/s` to `0` takes $\theta_{\text{brake}} = v^2 / (2 D_{\max}) \approx \mathbf{22.1^\circ}$.
   * Measured in `KorokDiorama` (`MIN_ANGLE`, `n=33,795` samples): median **`+22.1°`**, p90 **`+22.6°`**, max **`+23.1°`**. On `L 2050` (`0.95 cm²`, separation at `5.0°`), the `44°` gate finally stopped at `66.5°`.

4. **Ignoring eccentric-crank kinematics $h(\theta) = R(1-\cos\theta)$, $v_z(\theta) = R\omega\sin\theta$:**
   * **Release:** median peak angle across all prints is `10–13°` (`KorokDiorama`: `11.8°`, $\sin 11.8^\circ = 0.204$, vertical travel only `1.2%`), median `sep_deg = 17.0°` ($\sin 17^\circ = 0.292$). The crank already slows vertical lift **4–5×** — `10 °/s` motor speed is barely ~`2 °/s` vertical velocity.
   * **Return (`sgauto.h:725`):** soft landing starts at `ret_ang = 50°` (wide-open gap, negligible film resistance), whereas the Stefan pressure surge ($1/h^3$) only happens below `25–30°`. On `KorokDiorama` `L 16–35`, `rv2 = 84 °/s` slammed `8.3–9.8 kg` of squish into the springs and caused a median **`57.9 s`** `Wait`.

5. **Premature `vfast` on long single-zone parts (`zones == 1`, `ymax ≥ 0.75`, `sgpeel.c:716-729`):**
   * For every `zones == 1` layer, the code sets `vfast_gate = 0.0`.
   * On `L 100–1400` in `KorokDiorama`, the single body stretches near the hinge (`ymax = 0.93–0.97`): the front releases at `12–19°`, `vfast` engages, and the rear wall still pulls `650–2,000 g` at `28–42°`.

6. **Over-conservative `min_deg` + `sp_geom_angle` (`sgpeel.c:615-665`, `sgauto.h:737-743`) compounded by overshoot:**
   * On `L 1600–2050`, `F(θ)` falls to `0–30 g` by `15–20°`, yet `gate = 44–50°` plus `+22°` overshoot stops the vat at `66–73°` (median **`53.8°`** of dead travel after separation, even though rocking already provides active *reflow*).

---

## 3. Mode Coexistence: `Manual` (100% Preserved) vs. `Full Auto Physics v2`

The redesign keeps the existing non-invasive overlay architecture:

* **`Manual` mode (`ta_cfg.on == 0`):**
  * 100% of existing manual controls remain untouched: `Tilt Speed Profile`, manual `Dynamic Lift` with constant gram limit, manual `Dynamic Tilt` (`Min angle`, `Follow-through`, `Rebound %`, `Geometry Gate`, `Snap-off`), and manual `Dynamic Wait`.
  * Toggling `Full Auto ↔ Manual` never overwrites `TILTCUSTOM`, `DYNLIFT`, `SMARTPEEL`, or `#sgprof 2` profiles.
* **`Full Auto Physics v2` mode (`ta_cfg.on == 1`):**
  * Keeps the simple external selector **Delicate / Balanced / Tough** (plus optional custom `stress_g`).
  * Replaces the internal feedback law with the new physics model (Pillars 1–5 below).
* **Open decision for TMC5130 braking lead ($\theta_{\text{lead}}$):**
  * Active in **both modes** by default (as a physical stop-accuracy fix — `45°` means real `~45°`, not `67°`). If 100% historical stop behavior is desired in `Manual`, it can be gated exclusively to `Full Auto`.

---

## 4. Architecture and Equations of **Full Auto Physics v2** (5 Pillars)

### Pillar 1 — Geometry-risk feed-forward `Release V1` + *Support-Neck Factor* + $F_{\text{static}}$ anti-windup (`sgauto.h`, `sgdl.c`)
* **Support-neck tracking (`support_neck_cm2`):** after exiting the raft (`raft_done == 1`), track the running minimum carrying cross-section computed from a 3-layer median window (for `cm² >= 0.25 cm²`, safety floor `0.4 cm²`) so single-layer RLE noise cannot poison the reference. Overhang ratio and derating factor:
  $$\text{neck\_ratio} = \begin{cases} \dfrac{\text{cm}^2}{\max(\text{support\_neck\_cm}^2,\; 0.4)} & \text{if } \text{cm}^2 > \text{support\_neck\_cm}^2 \\ 1.0 & \text{otherwise} \end{cases}$$
  $$f_{\text{neck}} = \text{clamp}\big(1.0 - 0.08 \cdot \max(0,\; \text{neck\_ratio} - 2.0),\; 0.55,\; 1.0\big)$$
  * **Concrete examples:**
    * *Solid base* (`KorokDiorama`, `10.6 → 22 cm²`): $\text{neck\_ratio} \approx 2.1 \Rightarrow f_{\text{neck}} \approx \mathbf{0.99}$ (no artificial slowdown).
    * *Lightly supported miniature* (`1.5 → 12 cm²`): $\text{neck\_ratio} \approx 8.0 \Rightarrow f_{\text{neck}} = \mathbf{0.55}$ (strong tension protection above thin support necks).
* **New effective area and linear force limit:** remove the double `peak_band × A^0.75` cut — small parts (`≤ 6 cm²`) fit inside a single peel front, scaling at `0.75` slope above `6 cm²`:
  $$\text{eff} = \max\big(\text{peak\_band\_cm}^2,\; \min(\text{cm}^2,\; 6.0) + 0.75 \cdot \max(0,\; \text{cm}^2 - 6.0)\big)$$
  $$\text{lim\_eff} = \text{clamp}\big(\text{peak\_min} + \text{stress\_g} \cdot \text{eff} \cdot f_{\text{neck}},\; \text{lim\_min},\; \text{lim\_max}\big)$$
  * `stress_g` (Stage 0 calibrated): **`260 / 400 / 540 g/cm²`** (*Delicate / Balanced / Tough*).
  * `lim_max`: `8,000 g` on 10" (`s4u12k_*`, `s4u16k_*`) and `5,000 g` on 7" (`m5u_*`).
  * `lim_min`: `max(400 g, peak_min + stress_g * 3.5)`.
* **Feed-forward `Release V1`:** healthy cruise speed (`50 / 70 / 100 °/s` for *Delicate / Balanced / Tough*), viscosity-scaled (`visc > 1.35`) on continuous well-supported bodies; explicit safety caps: `≤ 20 °/s` on confirmed suction (`suction == 2`), `≤ 24 °/s` on fresh overhang (`new_area >= 1.5 cm²`) or *chatter*, plus derating when `neck_ratio >= 3.5`.
* **Stress-normalized anti-windup + tighter deadband (exclusively in `Full Auto`, via flag to `dl_ctl_update()`):**
  * Post-raft transition starts smoothly at `dl_f = 0.70` (with an immediate `ref_v1` / `ref_stress` anchor on the first clean post-raft layer).
  * When `dl_f < 0.70`, recover gently once `peak_g < 0.95 * lim_eff` (above `dl_f >= 0.70`: `0.82 * lim_eff`).
  * If a `≥ 25%` slowdown relative to `ref_v1` lowers normalized stress `(peak - peak_min) / eff` by `< 12%` (pure static adhesion $F_{\text{static}}$) with no suction, *chatter*, or new overhang — hold floor **`max(22 °/s, 0.40 * base_r1)`** instead of pinning at `10 °/s`.

### Pillar 2 — TMC5130 Braking-Distance Lead Compensation ($\theta_{\text{lead}}$) (`sgtilt.c`, `sgpeel.c`)
* Issue `VMAX = 0` early by the predicted braking distance:
  $$\theta_{\text{lead}} = \text{clamp}\!\left(\frac{v_{\text{act}}^2}{2\,D_{\text{eff}}},\; 0,\; 26^\circ\right)$$
  where $v_{\text{act}}$ comes from `R_VACTUAL` (or active `VMAX`), and $D_{\text{eff}}$ seeds at `55 °/s²` and self-calibrates via EMA from measured `stop_deg - trig_deg` on each shortened layer (uniform across 12K/16K/M5U).
* **Safety guard:** braking never triggers before confirmed `sep_deg + min_clear`, nor while `sec_pull` / `reb_lost` is active.

### Pillar 3 — `vfast` Guard for Long Single-Zone Parts (`sgpeel.c`)
* For `zones == 1` with long Y span (`ymax - ymin >= 0.40` and `ymax >= 0.75`), require deeper rebound (`rebound >= 60%`) or passing `0.55 * geom_deg` before engaging `vfast`, avoiding acceleration while the rear wall near the hinge is still detaching.

### Pillar 4 — Return S2 Matched to $h(\theta)$ Kinematics and Viscosity (`sgauto.h`, `sgtilt.c`)
* Narrow soft-landing angle `ret_ang` from `50°` down to **`25–35°`**: fast `t1 = 136–144 °/s` descent across open gap, switching inside the $1/h^3$ zone to gentle `t2` driven directly by `squish_g`, `t_tail` (*Squish Viscosity Index*), and low-Z plate proximity (`Z < 5 mm`).

### Pillar 5 *(optional, P2)* — Adaptive *Rest After Cure* (*dark polymerization*) (`sgwait.c`, `sgauto.h`)
* Reuse existing field `P + 0x254` (`rest_time_before_lift`, see [`dynamic_wait.txt`](../dynamic_wait.txt)): optional brief `0.5–1.0 s` pause after UV off **only** on high-risk layers (raft, large `new_area_cm2` overhang, suction cup, narrow support neck) when the slicer file leaves it at `0 s`. Strengthens green-layer cohesion before lateral peel torque arrives.

---

## 5. 2D/3D Analyzer and Simulator (`tools/analysis/log_audit.py`)

Extending existing [`tools/analysis/log_audit.py`](../../tools/analysis/log_audit.py) (default ~30-line text summary remains for fast, token-efficient triage):

* **`--html <report.html>`:** outputs a self-contained HTML file (zero external libraries) featuring:
  * interactive orbitable 3D waterfall **`F(θ, Layer)`** (Release) and **`F(t, Layer)`** (Wait relaxation / `t_tail`),
  * synchronized 2D charts: `Peak vs lim_eff vs Release V1` (highlighting the `10 °/s` pin trap), `sep_deg vs gate_deg vs stop_deg` (braking overshoot band), and geometry/thermals (`cm²`, `support_neck`, `squish_g`, `wait_s`, `tank_c`).
* **`--sim [--preset 0|1|2]`:** simulates `Full Auto v1` vs. `Full Auto v2` on any log (including all 7 reference logs) and reports deltas: median `V1`, `stop_deg`, layers pinned at `10 °/s`, `support_neck_cm2`, and estimated time saved.

---

## 6. Expected Measurable Effects (Before / After)

| Scenario | `Full Auto v1` (current) | `Full Auto Physics v2` (target) |
|---|---|---|
| **Large part, viscous resin** (`KorokDiorama`, 8 h) | `V1 = 10 °/s` (77% layers), `stop° = 71°` (`+22°` overshoot), `L 16–35` `rv2 = 84 °/s` → `9.8 kg` squish / `58 s` Wait | `V1 ≈ 35–55 °/s` in body, `stop° ≈ gate° ± 2°`, soft `25–35°` landing at low Z → estimated **`~1.0–1.8 h`** faster |
| **Thin resin** (`auto_mode_test`, `mk16a1_body`, `Siraya_v5`) | Full speed, but `stop°` overshoot and early soft Return from `50°` | Full speed preserved, crisp stop without `+22°` overrun, faster open-gap Return (`50° → 30°`) |
| **Thin supports / large overhangs** | No `support_neck_cm2` concept, early `vfast` on `zones == 1`, `ymax ≥ 0.75` | Explicit force/speed derating via `neck_ratio`, guarded `vfast` on long parts + optional *dark-cure rest* |
| **`Manual` mode** | Constant gram limit, manual profiles | **100% preserved unchanged** *(plus tighter braking if $\theta_{\text{lead}}$ stays shared)* |

---

## 7. Staged Rollout and Verification Plan

1. **Stage 0 — Simulator & 2D/3D Visualizer (Python, zero C changes) — *Completed & calibrated*:**
   * Added `--html <report.html>` and `--sim --preset {0,1,2}` to `tools/analysis/log_audit.py`.
   * Verified across 7 real prints: `Balanced (400 g/cm²)` achieves `0` violations inside `suction == 2`, `0` non-suction pinned layers on 5 of 6 thin-resin prints (plus 1 transition layer `L49` at `Z=1.75 mm` in `Siraya_v5`, `11.5 °/s`), and **`-65.8 min (-13.7%)`** on `KorokDiorama-Base` (`V1: 10 → 65.4 °/s`, `stop°: 71.4 → 51.5°`).
2. **Stage 1 — C Core (Pillars 1–4) + Host Unit Tests:**
   * Update `sgauto.h`, `sgdl.c`, `sgpeel.c`, `sgtilt.c`.
   * Unit tests (`sgautotest.c`, `sgdltest.c`, `sgpeeltest.c`) with ASan/UBSan, `tools/analysis/check_addrs.py`, iterative `s4u12k_v154B` build.
3. **Stage 2 — Live Hardware Verification:**
   * Side-by-side prints on `s4u12k_revB` (thin resin) and `s4u16k_revB` (viscous resin).
   * Confirm via `log_audit.py --html`: $D_{\text{eff}}$ braking calibration and `stop_deg - gate_deg` error dropping from `+22°` to `±2°`.
4. **Stage 3 *(optional)* — Adaptive *Rest After Cure* (`P + 0x254`):**
   * Enable optional `0.5–1.0 s` pause on high-risk layers after Stage 2 validates.
