**Language:** English *(primary)* · [Polski](tilt_log_cases_PL.md)

# Tilt Physics · Log Case Database (Tilt v2 + ML / Simulator)

Consolidated journal of real printer logs (`session.csv` + `peel_log.csv`). Dual goal:
1. Ground every Tilt Physics change in measured printer telemetry before touching C code.
2. Maintain **labeled ground-truth layer windows** and feature candidates for Tilt Sim Lab / ML.

## Label Dictionary

| Label | Physical meaning | Typical telemetry signature |
|---|---|---|
| `low_z_fast_return` | Overly fast `rv2` at low Z in viscous resin | `Z < 5 mm`, `rv2 >= 55°/s`, `squish_g >= 3000 g` |
| `suction_cup` | Closed cavity / suction cup in geometry | sudden `work_gdeg` jump (~2×) and `wait_s` (`> 10 s`), brief `peak_g` dip |
| `support_stretch` | Gradual support elongation before tearing | constant `cm2`, `sep_deg` rises while `peak_g` falls |
| `partial_tear` | Partial detachment of part / supports | abrupt `work_gdeg / cm2` drop (`WORK_DROP`), `shape_r < 75`, `sep_deg` jump |
| `support_chatter` | High-frequency oscillation / snapping supports | `chatter_g` jump (10–30× above EMA baseline), rising `start_ds` |
| `full_detachment` | Complete detachment (stays in vat) | `work_gdeg` collapse (`−70..90%`), `squish_g → ~0`, then `DETACH_ALERT` |
| `dl_feedback_loop` | Unwanted loop: post-tear `peak_g` drop → `V1` ramps up | `peak_g < lim_eff` right after `WORK_DROP`/`SHAPE_SHIFT`, `start_ds` climbs |
| `deadband_stall` | Speed frozen in DL deadband despite force margin | `peak_g` in `[0.82..1.0] * lim_eff`, `start_ds` stuck below base at `chatter ≈ 0` |
| `multi_gate_cliff` | Abrupt stop-angle jump from `staggered_multi` | `MULTI_GATE ~74° → MIN_ANGLE ~50°` on tiny `ymax - max_island_ymax` shift |
| `dw_floor_bound` | Layer waits longer than actual settling due to `dw_min`/`dw_win` | `wait_s ≤ dw_min + 0.25 s`, `t_tail` much shorter than `wait_s` |
| `speed_pinned` | Speed pinned at minimum by low cap or disabled `snap` | `start_ds ≤ 12°/s` across body, `lift` dominates job time |

---

## Case #1 · `20261229_212341_KorokDiorama-figures`

- **Setup:** `s4u16k_revB` (`16K Rev B V1.5.7B`), CFW `v1.5.4`, Full Auto `Balanced` (`400 g/cm²`), `40 µm`, 2942 layers (`Zmax = 117.7 mm`), `Conjure Sculpt Beige` (high viscosity), stable `35.1 °C` heater, `wait` `2941/2942` settled (med `1.4 s`).
- **Physical outcome:** left side detached (empty supports on camera); center finished printing.

| Layers | Z [mm] | Label | Key telemetry |
|---|---|---|---|
| `L38–L48` | `1.5–1.9` | `low_z_fast_return` | `rv2 >= 55°/s` with `squish_g >= 3000 g` despite `35 °C` |
| `L718–L720` | `28.7–28.8` | `suction_cup` | `work_gdeg 22 980 → 47 002`, `wait_s 1.7 → 13.7 s`, `squish_g 469 → 1353 g` |
| `L1560–L1711` | `62.4–68.4` | `support_stretch` | constant `8.1–8.4 cm²`, `start_ds = 10°/s`, `peak_g 4180 → 2071 g`, `sep_deg 15.5° → 37.2°` |
| `L1712–L1713` | `68.5` | `partial_tear` | `work_gdeg 49 268 → 18 767` (`−62%`), `shape_r 100 → 74`, `sep_deg 37.2° → 15.7°` |
| `L1706–L1765` | `68.2–70.6` | `dl_feedback_loop` | `peak_g < lim_eff (2620 g)` after tear → `start_ds` ramped `10.8 → 66.0°/s` |
| `L1728–L1825` | `69.1–73.0` | `support_chatter` | 102 layers at `chatter_g = 11–36.4 g` (base `0–1.1 g`); old `264 g` threshold never fired |
| `L1820–L1845` | `72.8–73.8` | `full_detachment` | `work_gdeg 35 835 → 4130` (`−88%`), `squish_g 250 → 5 g` |
| `L2796–L2942` | `111.8–117.7` | `detach_alert` | `DETACH_ALERT` (147 layers, `nopeel`) |

---

## Case #2 · `20261230_211555_auto_mode_test` vs `20261229_173941_auto_mode_test`

- **Setup:** `s4u12k_revB` (40 Hz), `v1.5.6` (new FEP) vs `29.12` (test v2, worn FEP), Full Auto `Fast`, `35 µm`, 1634 layers (`Zmax = 57.2 mm`), `Elegoo 8K ABS-Like 3.0` (`visc_idx = 0.77x` [Thin]). Clean full print (`0` false suction, `0` `pull_guard`).

| Metric / label | `29.12` (worn FEP) | `30.12` (new FEP, `v1.5.6`) | Takeaway |
|---|---:|---:|---|
| Total / `lift` / `wait` | `122.7 / 22.4 / 26.9 min` | **`130.1 / 22.1 / 34.9 min`** | `+8.0 min` in `wait` (`+5.48 min` in `L1–30`) |
| `peak_g` med / p90 | `1495 / 3807 g` | **`1245 / 2809 g`** | New FEP cut force `−17% / −26%` |
| `sep_deg` / `stop_deg` med | `27.2° / 53.3°` | **`24.6° / 50.9°`** | `−2.6°` earlier separation |
| `low_z_fast_return` | `L40–58` (15 l.) | **`L39–53`** (15 l.) | Repeatable `rv2 >= 55°/s` at `squish >= 3000 g` |
| `dw_floor_bound` | — | **`975/1603` (61%) `≤ 0.75 s`** | `t_tail = 140 ms`, held by `0.5–0.7 s` floor |

- **Speed vs peak force (`28.12` vs `29.12`, worn FEP, `n=721`):** `60.8 → 100°/s` raised `peak_g` by `+22.5%` ($\alpha \approx 0.40$); mid-print `50 → 100°/s` switch (`L1150–1170`) added ~`+10%`.

---

## Case #3 · `20261230_235334_DD_Pumpkin_Lychee` (v2.0 Baseline, `L1–L3728`)

- **Setup:** `s4u12k_revB`, CFW `v1.5.6`, Full Auto `Fast`, `35 µm`, `3728` layers (`Zmax = 130.5 mm`), **`5.80 h`** (`344.7 min` peel span), new FEP, **`Anycubic ECO UV Resin`** *(high-viscosity test resin; `RESIN` file still read `Elegoo 8k ABS-Like 3.0 clay`)*.
- **Viscosity:** `Early (L≤50)`: `t_tail = 1464 ms`, `r500 = 0.60`, `squish_p90 = 5161 g`; `Clean Body (Z≥5 mm, n=2534)`: **`visc_idx = 0.88x [Normal]`**, `t_tail = 200 ms`, `r500 = 0.05`, `wait = 1.6 s`; trend **`1.00x → 0.85x`** (warming/thinning).
- **Telemetry:** `wait` med `1.3 s` / p90 `2.1 s` / max `45.0 s` (`settled: 3720`, `max: 8`), `peak` med `4575 g` / p95 `7002 g` / max `13 842 g`, `Sep = 29.8°`, `short = 100%` (saved `88°`), `pull_guard = 0`, `SUC_GUARD = 0`.
- **Key labeled windows:** `L16–29` (`8× WAIT_MAX = 45 s` on `0.1 cm²` supports), `L44–56` (`11× low_z_fast_return`, `50× HIGH_SQUISH ≥3500 g`), `L16–158` (post-raft climb stall `22–29°/s`), `L351–463` (`deadband_stall` at `78.5°/s`), `L185–3197` (`1236× MULTI_GATE`, `L666→L667` cliff `75.6° → 50.3°`).

---

## Case #4 · `20261229_111813_Aaliyah_and_Oliver_Plate_1`

- **Setup:** `s4u16k_revB` (community `/api/diag`, `40 Hz`), CFW `v1.5.4` **Manual defaults** (`auto.on = 0`), `50 µm`, 2977 layers (`148.8 mm`).
- **Issue (`speed_pinned`):** `11.09 h` vs `~7 h` stock — `cap = 2000 g`, `target = 1500 g`, `floor = 20% (10°/s)` pinned `rel_v1` to `10–12°/s` on `1756 / 2951` layers (`lift = 5.69 h`), while old `WAIT` (`1.0 / 1.0 s`) added `150.8 min`.
- **`v1.5.5+` Full Auto simulation:** `Balanced` → `V1` med `80°/s`, `~6.0–6.5 h`; `Fast` → `100°/s`, `~5.5–5.9 h`, `0` suction violations.

---

## Case #5 · `20261231_161226_DD_Pumpkin_Lychee` (v2.1 + Unified Auto Angle, 1:1 vs Case #3)

- **Setup:** `s4u12k_revB` (40 Hz), CFW `v1.5.6` + **Tilt Physics v2.1** + *unified auto angle*, Full Auto `Fast` (`128°/s`, `640 g/cm²`, `lim_max = 10 kg`), `35 µm`, new FEP, **`Anycubic ECO UV Resin`** *(high-viscosity test resin, `expo_set = 2.1 s` vs `2.0 s` in Case #3)*.
- **Stitched log:** `3721` layers (`L1–L548` + `boot19` power-loss resume `L556–L3728`; `7` layers missing across smart-plug cut ≈ `0.8 min`).
- **Physical outcome:** clean full print, no visible defects (including `L160–350` shell entry).

| Metric | `v2.0` (Case #3) | **`v2.1`** (Case #5) | Delta |
|---|---:|---:|---:|
| **Total time (peel span)** | `344.7 min` (`5.74 h`) | **`318.3 min` (`5.30 h`)** | **`−26.4 min` (`−7.7%`)** *(normalized for `+6.3 min` extra expo: **`~−32.6 min` / `−9.5%`**)* |
| **Phases: `wait` / `lift` / `exposure`** | `163.1 / 47.8 / 126.4 m` | **`138.9 / 40.1 / 132.7 m`** | `wait −24.2 m` (`−14.8%`), `lift −7.7 m` (`−16.1%`), `expo +6.3 m` |
| **Pure `wait_s` (total / body med)** | `110.5 m` / `1.30 s` | **`91.8 m` / `1.05 s`** | `−18.7 m` / `−19%` |
| **Low-Z supports `L15–50` / `WAIT_MAX`** | `788 s` (`13.14 m`) / **`8×`** | **`458 s` (`7.64 m`) / `0×`** | **`−42%`**, max `25.7 s` |
| **`LOW_Z_FAST_RETURN` / `HIGH_SQUISH ≥3500 g`** | **`11`** / `50` | **`0`** / **`40`** | All `11` eliminated by Low-Z Stefan guard |
| **Post-raft climb `L16–158` (`start_ds` med)** | `26.8°/s` (`<40°/s: 143`) | **`51.2°/s`** (`<40°/s: 35`) | Post-raft stall resolved |
| **Deadband `L351–463` (`start_ds` med)** | `78.5°/s` (`max 91.5`) | **`128.0°/s`** (`max 128.0`) | Deadband stall resolved |
| **Braking (`stop_deg − brake_deg`)** | `1.20°` (`p95 1.30°`) | **`1.90°`** (`p95 2.00°`, `max 2.60°`) | Clean TMC5130 stop at `128°/s` |
| **Unified auto angle & `MULTI_GATE`** | `gate 51.0°` / `MG: 1236` | **`gate 62.0°`** / `AUTO: 946`, `MG: 1074` | `770/1074` have 2nd island `≥ 4.0 cm²`; only `19` `< 2.5 cm²` |
| **Safety** | `pull_guard=0`, `suc≥2=0` | **`pull_guard=0`**, `suc≥2=0`, `WD=0`, `SS=0`, `det=0` | Clean |
| **Viscosity (`log_audit.py`)** | `Early 1464 ms` / `Body 0.88x` | **`Early 1457 ms` / `Body 0.82x`** | `squish_p90` start `5161 → 5468 g` (thicker resin), thinning `0.97x → 0.79x` |

- **Diagnostic finding & fix (`sgcurve.h` chatter corner bug):** `264` false `SGCURVE_F_CHATTER` flags (`L113..L3681`, e.g. `L457 = 69.4 g` on a smooth curve) came from `|df2 - df1|` counting a steep post-peel drop hitting a `+2..16 g` flat-floor tick as full reversal amplitude. Replaced with symmetric reversal amplitude `2.0 * min(|df1|, |df2|)`, dropping `curve_bins` proxy hits **`300 → 3`** (`L457: 74.5 → 0.6 g`, synthetic floor corner `79.9 → 1.7 g`) while keeping true zig-zag oscillation (`Korok` synthetic `31.8 g`, `L202–203` `38.9–43.7 g`) detected.
- **Tilt Sim Lab (recalibrated to `7` sessions / `12,124` rows):** SIL replay `lim_eff_body_mae = 12.8 g`, `start_ds_mae = 5.08°/s`. Across all 6 physics scenarios (`calibrated`, `thin`, `std`, `viscous_cold`, `stretched_fep`, `slow_gauge`): **`0` `EARLY_STOP`** and **`0` `OVERLOAD_RUN`** (`DD_Pumpkin Delicate −80.7 m`, `Balanced −5.4 m`, `Fast −9.9 m`).

---

## Case #6 · Paired Multi-Resin Viscosity Calibration Towers (`visc_cal_tower_v22.stl`, `s4u12k_revB`)

- **Setup:** `s4u12k_revB` (`37 Hz`), CFW `v1.5.7` + Tilt Physics v2.2 Stage 1 (`peel_log.csv` `visc_idx`/`visc_tail_ms`), Full Auto `Balanced` (`cpl off`), `50 µm` (`480` layers, `50 × 50 × 24 mm`, 6 zones: `25 → 20 → 12 → 4×2 → 1×2 → 0.5 cm²`), flat on build plate.
- **Resins (TDS @ 25 °C):**
  - **`Anycubic ECO / Plant-Based`** (`20270101_024721`, `200–300 mPa·s`)
  - **`Phrozen Aqua Hyperfine Purple`** (`20270101_154820`, `300–350 mPa·s`)

| Zone (`max_isl` / `chord`) | ECO `t_tail` / `r500` | Hyperfine `t_tail` / `r500` | Ratio (`Hyp/ECO`) | v2.1 `visc_idx` (`ECO / Hyp`) | **v2.2 `visc_idx` (`ECO / Hyp`)** |
|---|---:|---:|---:|---:|---:|
| **Z0 Low-Z** (`25 cm²` / `50 mm`) | `1052 ms` / `0.46` | `1100 ms` / `0.47` | `1.05×` | `1.27 / 1.33` | **`0.97 / 1.01`** |
| **Z1 Mono** (`20 cm²` / `44.7 mm`) | `859 ms` / `0.41` | `969 ms` / `0.45` | `1.13×` | `2.31 / 2.36` *(false Heavy!)* | **`1.00 / 1.07`** |
| **Z2 Mono** (`12 cm²` / `34.7 mm`) | `438 ms` / `0.23` | `516 ms` / `0.27` | `1.18×` | `1.52 / 1.69` | **`0.98 / 1.08`** *(step `−0.01 / +0.02`!)* |
| **Z3 4×2** (`2 cm²` / `14.2 mm`) | `0 ms` *(bug)* / `0.00` | *(ledge L262)* | — | `0.58 / 1.55` *(false Thin!)* | **`0.86 / 0.93`** *(held clean)* |

- **Key physics findings (resolved in Tilt Physics v2.2 Stage 2):**
  1. **Drainage scales with hydraulic chord squared (`d_eff^2`), not raw `max_isl_cm2`:** across the constant-temperature `20 → 12 cm²` boundary (`L165–180` vs `L185–200`), `t_tail` dropped by **`1.709×` (ECO)** and **`1.678×` (Hyperfine)** — matching `(44.7 / 34.7)^2 = 1.659×` (`p = 1.01–1.05` in area). Cross-checking hollow `DD_Pumpkin` (`max_isl = 18.2 cm²`, `chord = 8.0 mm`, `t_tail = 179 ms`) against solid `8c` (`max_isl = 20.2 cm²`, `chord = 45.0 mm`, `t_tail = 798 ms`) proved that `d_eff = min(chord_mm, sqrt(100 * max_isl_cm2))` unifies solid monoliths and thin-walled hollow shells via quadrature reference `t_ref = sqrt(170^2 + (0.41 * d_eff^2)^2)`.
  2. **Small-island fast-drainage false-Thin bug:** in ECO Z3 (`4×2 cm²`), `squish = 380 g >= 250 g` drained below `15 g` within `0.3 s`, causing `sgauto_wait_tail_ms_ex()` to return `0.0 ms` and crash `visc_idx` to `0.58×` [Thin]. Gating fast/noise-floor tails on `d_eff < 18 mm || max_isl < 5 cm²` eliminates this collapse.
  3. **Step-down ledge transient (`L262`):** immediately above a wide monolith shelf (`< 0.5 mm`), the shelf still dominates squeeze-film drainage while `d_eff` has already dropped; a decaying `visc_deff_env` envelope (`prev_env > 1.35 * d_c`) skips viscosity updates during step-down overhangs.

---

## Case #7 · `20270101_123303_CAL_1X_1.8s_40um_UV90_Conjure_Sculpt_B` (v2.2 Live Verification, `s4u16k_revB`)

- **Setup:** `s4u16k_revB` (`16K Rev B V1.5.7B`, `39 Hz` gauge, heater ON), CFW `v1.5.7` + **Tilt Physics v2.2 Stage 1–2** + `RAMPMODE=1` braking & slow-peel vat heating (`0ddf8bc`), Full Auto `Balanced`, `40 µm`, `600` layers (`Zmax = 24.0 mm`, `3.49 h`), **`Conjure Sculpt Beige`** (`300–650 mPa·s`, heated to `34.9 °C`, range `34.5–35.5 °C`).

| Zone (`40 µm`) | `cm² / max_isl` | `squish` | `ret_v2` | `wait` | `t_tail` | `r500` | **Live v2.2 `visc_idx`** |
|---|---:|---:|---:|---:|---:|---:|---:|
| **Z0 Low-Z** (`L51–125`) | `25.0 / 25.0` | `1387 g` | `30°/s` | `29.5 s` | `2655 ms` | `0.64` | **`1.61×`** `[Viscous]` *(Low-Z cap)* |
| **Z1 Mono** (`L126–225`) | `20.0 / 20.0` | `1046 g` | `24°/s` | `20.8 s` | `2307 ms` | `0.59` | **`1.93×`** `[Heavy]` (`1.87–1.96`) |
| **Z2 Mono** (`L226–325`) | `12.0 / 12.0` | `613 g` | `22°/s` | `11.3 s` | `1510 ms` | `0.45` | **`2.08×`** `[Heavy]` (`1.98–2.19`) |
| **Z3 4×2** (`L326–425`) | `8.0 / 2.0` | `156 g` | `76°/s` | `3.5 s` | `696 ms` | `0.00` | **`2.04×`** `[Heavy]` *(held flat)* |
| **Z4 1×2** (`L426–525`) | `2.0 / 2.0` | `0 g` | `76°/s` | `2.1 s` | `—` | `0.00` | **`2.04×`** `[Heavy]` *(held flat)* |
| **Z5 Tip** (`L526–600`) | `0.5 / 0.5` | `1 g` | `108°/s` | `1.7 s` | `—` | `—` | **`2.04×`** `[Heavy]` *(held flat)* |

- **Key live confirmations:**
  - **Geometry invariance on high-viscosity resin:** across `20 → 12 cm²`, `t_tail` dropped `1.53×` (`2307 → 1510 ms`), yet `t_tail / t_ref` stayed within `2.75 → 2.90` (`+5%`), holding `visc_idx` in **`1.93–2.08× [Heavy]`** — and across all `275` small-island layers (Z3–Z5) it stayed locked at **`2.04×`** with zero false-Thin drop. *(Note: `40 µm` vs `50 µm` also physically increases Stefan squeeze time by $(50/40)^3 \approx 1.95\times$.)*
  - **`TMC5130 RAMPMODE=1` braking (`0ddf8bc`):** `stop_deg − brake_deg` across `569` shortened layers: median **`0.30°`**, `p95 = 0.90°`, `max = 1.20°`.
  - **16K slow-peel vat heating (`0ddf8bc`):** heater actively pulsed during `lift` (`946` rows) and `drop` (`381` rows), holding vat temperature at `34.9 °C` (`±0.5 °C`) over `3.49 h`.
  - **Safety & SIL parity:** `WAIT_MAX = 0` (`600/600` settled), `pull_guard = 0`, `chatter_flags = 0`, `suction = 0`; Tilt Sim Lab SIL replay `lim_eff_mae = 0.5 g`, `start_ds_mae = 1.54°/s`, `tilt_reason_match = 99.5%`, `auto_flags_match = 99.7%`.
  - **Tilt Sim Lab 12K ML retrained (`9` sessions, `12,999` rows, `5` groups):** adding ECO (`409` l.) and Hyperfine (`474` l.) towers yielded cross-group force MAE `269–287 g` vs `2703–3229 g` baseline (`10–11×` improvement).
