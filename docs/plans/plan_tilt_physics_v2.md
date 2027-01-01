**Language:** English | [Polski](plan_tilt_physics_v2_PL.md)

# Full Auto Tilt Physics v2 — implementation and validation plan

**Code snapshot `158eefa`** · Core implemented, hardware validation open.
**Targets:** 6/6 (`s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B`)  
**Related docs:** [`plan_full_auto_tilt.md`](plan_full_auto_tilt.md) · [`tilt_automation_audit.md`](../tilt_automation_audit.md) · [`dynamic_tilt.txt`](../dynamic_tilt.txt) · [`dynamic_wait.txt`](../dynamic_wait.txt)  
**Related modules:** `mods/src/sgtap/sgauto.h`, `sgdl.c`, `sgpeel.c`, `sgcurve.h`, `sgtilt.c`, `sgwait.c`, `tools/analysis/log_audit.py`

**Algorithm map** · [PDF](../tilt_algorithm_v2.pdf) · [HTML](../tilt_algorithm_v2.html)

**Layer physics** · [PDF](../tilt_physics_v2.pdf) · [HTML](../tilt_physics_v2.html)

> **Navigation:** for the current code state, doc map, and mandatory pre-change checklist see [`../tilt_physics_notes_PL.md`](../tilt_physics_notes_PL.md) (Polish). For the next iteration plan (preset ladder, blooming calibration, DL/Stefan/`MULTI_GATE`/chatter fixes) see [`plan_tilt_physics_v2.1_PL.md`](plan_tilt_physics_v2.1_PL.md). For real-print ground-truth cases see [`../tilt_log_cases_PL.md`](../tilt_log_cases_PL.md).

---

## 1. Implementation status

- [x] Stage 0. The [analyzer](../../tools/analysis/log_audit.py) supports 2D/3D reports (`--html report.html`) and simulation (`--sim --preset 1`). The seven historical prints are listed below. The 65.8 min saving for KorokDiorama-Base was a simulation estimate.
- [x] Stage 1. The C controller and Manual v2 landed in `c232f13`. Full Auto computes per-layer parameters. Manual v2 exposes selected features through `MANUAL_ADV` / `manadv`, including neck protection, anti-windup and squish control. Resin profiles store Tilt and Wait settings.
- [ ] Stage 2. Compare repeatable 12K and 16K prints after the latest tuning. Confirm the 180 g fallback on Mars 5 Ultra. Six supported builds do not establish validation on every machine.
- [ ] Stage 3 (optional). Adaptive post-cure rest remains a proposal for separate evaluation. Dynamic Wait acts before exposure.

## 2. Full Auto baseline outside the raft

| Preset | g/cm² | Release S1 / S2 (°/s) | Return S1 (°/s) | Return S2¹ (°/s) | DW 40 / 5 Hz (s) |
|---|---:|---:|---:|---:|---:|
| Delicate | 260 | 50 / 108 | 120 | 60 → 36 | 0.7 / 1.2 |
| Balanced | 400 | 80 / 136 | 140 | 96 → 50 | 0.5 / 1.0 |
| Fast | 540 | 100 / 144 | 144 | 120 → 56 | 0.5² / 1.0 |

¹ Light to solid cross-section before corrections. DW denotes window duration. Preset 2 retains compatibility with the former Tough preset. Balanced raft defaults are 30 / 90 outbound and 100 / 30 °/s inbound. Actual speeds can differ from commands.  
² `v1.5.6` uses `dw_win = 0.5 s` / `dw_min = 0.5 s` (40 Hz); [`plan_tilt_physics_v2.1_PL.md`](plan_tilt_physics_v2.1_PL.md) restores `0.4 s` after blooming threshold calibration.

## 3. From image to the next exposure

### Release S1 · [sgauto.h](../../mods/src/sgtap/sgauto.h) + [sgdl.c](../../mods/src/sgtap/sgdl.c)

For a valid mask and A > 0.05 cm², `sgauto_eff_peel_cm2` takes the larger of peak band area and A minus 25% of the excess above 6 cm², capped at A. After the raft, the neck estimate tracks the lowest rolling median of three eligible areas ≥0.25 cm². Previews and duplicates do not train it. The denominator of ratio r is at least 0.4 cm².

```text
r       = A / max(neck_min, 0.4)
f_neck  = clamp(1 − 0.08 × max(r − 2, 0), 0.55, 1)
raw     = peak_min + stress × A_eff × f_neck
lim_eff = round10(clamp(raw, min(cap, max(400, peak_min + 3.5 × stress)), cap))
```

Without neck history or on the raft the multiplier is 1. Missing geometry uses 8.5 cm² without neck reduction. Default caps are 8000 g for Saturn and 5000 g for Mars. The 16K / 12K / Mars background thresholds are 100 / 350 / 180 g respectively or 27% of calibrated PLATE.

After the raft, new area ≥1.5 cm² caps S1 at 24°/s and suction state 2 caps it at 20°/s. At r ≥3.5 a neck-dependent cap also applies. A cavity alone cannot establish suction. Above the limit the usual adjustment multiplies the speed factor by `clamp(0.88 × lim_eff / peak, 0.45, 0.90)`. Ordinary recovery adds up to 8% per step. On an eligible overload, a speed drop ≥25% with stress reduction <12% activates a floor of `max(22, 0.40 × S1_preset)` within the current base speed. This is a heuristic for static adhesion.

### Dynamic Tilt · [sgpeel.c](../../mods/src/sgtap/sgpeel.c) + [sgtilt.c](../../mods/src/sgtap/sgtilt.c)

Angles refer to the crank. Without fresh force samples neither acceleration nor early stopping is authorized. Separation or `nopeel` must also clear `vfast_gate`. In vision mode multiple zones usually require the geometry angle. Fine supports alone may reduce this to `max(20°, 0.75 × geom_deg)`. Single-zone gating starts at 0°. After a peak, long parts (A ≥2 cm², Y span ≥0.40, ymax ≥0.75) additionally require ≥60% rebound or angle ≥0.55 × geom_deg. Secondary pull blocks both decisions.

```text
target = max(gate_deg, sep_deg + win_deg)
lead   = min(24°, 0.85 × ω² / (2 × D_eff))
trigger_min = max(target − lead, sep_deg + 3°, vfast_gate)   [lead > 0]
```

Follow-through spans 8–28°. Speeds below 12°/s disable lead. Only Manual disables lead for Snap-off. All Full Auto presets check load and braking room. [Renewed pull protection](../dynamic_tilt.txt) awaits hardware validation. Forced full stroke is 140°. After a valid shortened stroke the controller updates D_eff (40–200°/s²) from command-to-stop travel, weighting the new estimate by 25%. The historical +22° is not a fixed correction.

### Return · Dynamic Wait · [sgwait.c](../../mods/src/sgtap/sgwait.c)

The largest island blends S2 across 1–5 cm². Below 5 mm squish and viscosity contribute, with an additional area correction above 4 cm² below 3.5 mm. S2 ramps up over four post-raft layers. Outside the raft a squish peak >3500 g scales S2 by `clamp(3500 / squish_g, 0.45, 1)`. S2 begins at 20–36° remaining. Recurring multiple peaks can raise this to 60°. Plateaus and chatter adjust Release S1.

`t_tail` estimates half-decay from +0.3 s after the peak (15 g threshold at that sample). `visc_idx` excludes raft and strong suction. Viscosity corrections require two samples. DW checks drift and subwindow stability, using regression residuals for sparse samples. Normal change thresholds are 2.1–3.5 / 2.5–4.0 / 3.2–5.2 g per window with up to 1.5 g noise headroom. The timeout can end the wait without confirmed settling.

## 4. Verification plan

- Match model, resin, temperature and preset. Separate raft, the first four post-raft layers and body. Compare `peak_g / lim_eff`, `start_ds`, `squish_g`, layer time and support quality. The simulator compares scenarios without reproducing the entire C loop.
- Check `tilt_reason` and actual shortened strokes. Target error is `stop_deg − target`, braking travel is `stop_deg − brake_deg` for positive `brake_deg`. Older logs omit the brake command. Never substitute `gate_deg`. [Diagnostic map](../ARCHITECTURE.md#tracing-a-layer-through-full-auto).

> The audit below covers an earlier revision. [See implemented fixes and the temperature test procedure (Polish)](../tilt_physics_notes_PL.md).

### 4.1. v2.1 audit — reproduced on the host

Controller `158eefa` unchanged. Synthetic tests establish numerical behaviour. They cannot explain a particular print without its trace.

**P0 — fix measurement before tuning weights.** Compare [sgauto_wait_tail_ms](../../mods/src/sgtap/sgauto.h#L375) and [analyze_wait_bins](../../tools/analysis/log_audit.py#L113). Each number represents grams in a successive 100 ms bin starting at the peak. Measure time from +300 ms until force falls to half its +300 ms value.

| Input | Firmware C | Python | Expected behaviour |
|---|---:|---:|---|
| 800, 600, 450, 300 | 0 ms | missing | No sample after the start. Skip average and counter updates. |
| 800, 600, 450, 300, 280, 260, 240, 200, 170 | 500 ms | 500 ms | Still 170 > 150 g after 500 ms. Only a lower bound is known. |
| Same trace with 130, 80 appended | 550 ms | 550 ms | The 150 g crossing is halfway from 170 to 130 g. |
| 500, 100, 50, 30, 16, 15, 12 | 100 ms | 200 ms | Force reaches 15 g after 200 ms. The C check `denom > 1.0` skips interpolation for a 1 g drop. |

Track unobserved crossings separately. Preserve the fast-drain case for genuinely low force. Mark missing `r500` when +500 ms is unavailable instead of substituting an earlier sample. Python’s `censored` flag refers to peak half-life, not tail half-life. Add the above vectors to both test suites, including a shifted peak. Check incomplete sample rates at 5 and 40 Hz to avoid systematically excluding slow drainage.

**P1 — thresholds independent of class.** [sgauto_compute_layer](../../mods/src/sgtap/sgauto.h#L683), Balanced, 40 Hz, layer 150, Z = 8 mm, total area 15 cm², post-raft, no other corrections. Index 1.00 for the first two cases.

| Single change | Result | Candidate test |
|---|---|---|
| Largest island 9.99 → 10.00 cm² | DW minimum 0.5 → 0.8 s | Ramp the extra time up before 10 cm². |
| Largest island 11.99 → 12.00 cm² | Return S2 50 → 42°/s | Approach the 0.82 multiplier gradually before 12 cm². |
| Index 1.450 → 1.451 at 12 cm² | Window 0.5 → 1.0 s, minimum 0.8 → 1.3 s, maximum 45 → 60 s | Compare with interpolation below. |

The steps are reproducible. Print quality and timing effects need validation. Preserve protection beyond each threshold and keep suction overrides immediate.

### 4.2. Proposed changes and test order

[Resin catalog](../resin_catalog.xlsx) · [Data entry and measurement guide (PL)](../resin_catalog.md)

1. **Dynamic Wait.** Outside the raft use `u = clamp((visc_idx − 1.30) / 0.15, 0, 1)`. Interpolate window and minimum increment between existing preset and sensor-rate endpoints. Keep timeout separate. Balanced at 40 Hz moves from 0.5 to 1.0 s in 0.1 s steps. At 2.5 g per window this tightens allowed drift from 5 to 2.5 g/s. Compare against a constant g/s threshold while retaining curvature and two confirmations.
2. **Phase & Signals.** The [Resin label](../../mods/src/www/js/02_chart.js#L592) uses the class with hysteresis. The Full Auto Viscous badge uses the slowdown flag above 1.35. Distinguish classification from active correction. Test two valid layers for upward and four for downward changes in presentation only. Keep guards and Auto-Heat Boost independent of display delay.
3. **Separate flow from settings.** Compare 30 and 50 µm with the same model, batch and temperature at comparable island areas and Z. Nominal thickness does not determine the instantaneous gap. Measure the effect of minimum wait, heating and timeout on `wait_s`. Once missing data is handled, compare tail / r500 / wait weights 50/25/25 against 60/30/10 and a settling time independent of imposed delays.
4. **Temperature learning on 16K.** Match actual tank temperature to profile, Z ≥ 5 mm, comparable geometry and layer height. Exclude raft, suction, anomalies and missing measurements. Separate warm-up from steady temperatures within the manufacturer’s range. Avoid a second speed multiplier when the force signal already captures temperature effects.
5. **Material profile.** Optional fields include family, viscosity, measurement temperature and method, density, recommended temperature range, modulus, strength, elongation and cure state. Keep Auto available without inputs. Assess flow (Return and DW), support response (Release S1, load and chatter) and separation lag (angle, rebound and margin) independently. Post-cure data cannot set green-layer force limits.

[Hyperfine](https://phrozen3d.com/uploads/Blogs/shopify/Aqua_Hyperfine_Series_EH_20260225.pdf) and [RPG](https://phrozen3d.com/uploads/Blogs/shopify/RPG_Series_EN_20260407.pdf) have overlapping viscosity ranges of 300–350 and 200–350 cP, but post-cure elongation is 2.9–6.6% and 25.3–30.6% respectively. Both tables omit the unit after 30. Calibration needs viscosity versus temperature for one formulation under documented conditions. Light-off delay from a different motion system cannot set Saturn DW.

## 5. Historical material before v2

These observations document the baseline. Physical assumptions are simplifications. The sections above describe the current controller.

### 5.1 Academic Literature and Industry Engineering

1. **Jan Mrázek (`blog.honzamrazek.cz` — *mind.dump()*):**
   * **Strain-gauge experiments ("the huge peel force myth"):** pure adhesion between the cured layer and FEP film is relatively modest. The largest, destructive forces (`10–20 kg`) during a print cycle come primarily from viscous squeeze-film flow resistance governed by **Stefan's law for squeeze flow**:
     $$F = \frac{3\pi\,\eta\,R^4}{2\,h^3}\,\frac{dh}{dt}$$
     where $\eta$ is dynamic resin viscosity, $R$ is the island cross-section radius, $h$ is gap thickness, and $\frac{dh}{dt}$ is the closing velocity. The $R^4$ and $1/h^3$ terms dominate — the sharpest pressure spike happens only in the final fractions of a millimeter before the bottom.
   * **Frame and build-plate spring deflection:** on Saturn 4 Ultra and Mars 5 Ultra, the build plate floats on **4 self-leveling springs**. Returning the vat too quickly compresses those springs; if UV fires before resin drains out and springs relax, you get *blooming*, elephant's foot, swollen bottom layers, and delamination.
   * ***Wait Before Print* (pre-exposure settling time):** the decisive surface-quality parameter — handled more accurately here than UVTools static area estimates via 40 Hz `Dynamic Wait` and the new *Squish Viscosity Index* (`t_tail` from `+0.3 s`).
   * ***Wait After Cure* (*dark polymerization*):** free-radical polymerization continues for roughly `0.5–1.5 s` after UV switches off. A short pause before motion starts strengthens the fresh ("green") layer, forming the physical basis of fast ("Vroom") print profiles.

2. **Xiangquan Wu, Qin Lian, Dichen Li & Zhongmin Jin (2017)** — *"Tilting separation analysis of bottom-up mask projection stereolithography based on cohesive zone model"* (*Journal of Materials Processing Technology*, Vol. 243, pp. 184–196) and **Yayue Pan & Haiyang He (2017)** — *"Study of separation force in constrained surface projection stereolithography"* (*Rapid Prototyping Journal*):
   * **Cohesive Zone Model (CZM) for tilting vats:** unlike vertical Z-lift (simultaneous separation across the entire area $A$), a tilting vat drives a **progressive crack-front propagation** (like peeling tape from one edge).
   * **Front width vs. area:** peak force $F_{\max}$ depends primarily on the **instantaneous peel-front width $W_x$**, cohesive system stiffness, and viscosity, while the load proxy $\int F\,d\theta$ grows with cross-section area and distance from the hinge.
   * **Angular velocity $\omega$:** higher $\omega$ raises apparent fracture energy (viscoelastic component and negative pressure under the peel front), yet **does not eliminate the baseline resin–FEP fracture adhesion** ($F_{\text{static}}$).

3. **Formlabs** (US patents `10,201,963`, `10,926,457`, `11,590,689` — *Systems and methods for an improved peel operation during additive fabrication*):
   * Hinge-and-lever mechanics lower peak force by converting simultaneous pull-off into a traveling peel line.
   * **Physical trade-off of a tilting vat:** it introduces **asymmetric lateral shear and bending torque (*lateral shear / twist*)**, especially dangerous for tall, slender parts suspended from narrow support tips.

4. **Prusa Research — Original Prusa SL1 / SL1S SPEED** (`prusa3d/Prusa-Firmware-SL1`, FW 1.8.0+):
   * The firmware dropped opaque presets (*Fast / Slow / High Viscosity*) in favor of **3 simple physical controls**:
     1. `Area Fill Threshold` — selects speed and delay profile based on layer cross-section area,
     2. `Delay Before Exposure` — primary lever for high-viscosity resins,
     3. `Delay After Exposure` — *dark curing* pause before peel starts.
   * It also highlights that **vat rocking itself actively mixes resin and speeds up reflow** far more effectively than vertical Z lift — so over-traveling tilt angle solely for resin refill is unnecessary.

---

### 5.2 Empirical Data Across 7 Real Prints (`12K` thin + `16K` viscous resin)

The force–angle integral (g·°) is a comparative metric. Work in joules requires displacement along the force or torque integrated over angle in radians.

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

**Inverted protection in the former `Full Auto v1`:**
* `auto_mode_test` *(small part `3.3 cm²`)*: `lim_eff = 1,780 g` → effective **`540 g/cm²`**, median `Release V1 = 67 °/s`, `0%` of layers pinned at `≤ 12 °/s`.
* `KorokDiorama` *(heavy base `21.8 cm²`)*: `lim_eff = 3,830 g` → effective **`175 g/cm²`**, median `Release V1 = 10 °/s`, **`77.0%`** of layers pinned at the speed floor.
