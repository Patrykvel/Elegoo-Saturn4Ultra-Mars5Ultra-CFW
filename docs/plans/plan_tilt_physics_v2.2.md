**Language:** English *(primary)* · [Polski](plan_tilt_physics_v2.2_PL.md)

# Plan: Tilt Physics v2.2 — Geometry-Normalized Viscosity, Telemetry & Multi-Resin Calibration

**Status:** Complete (Stages 0–4 verified live on `s4u12k_revB` & `s4u16k_revB` + Tilt Sim Lab ML retrained)  
**Predecessor:** [plan_tilt_physics_v2.1.md](plan_tilt_physics_v2.1.md) · **Knowledge hub:** [tilt_physics_notes.md](../tilt_physics_notes.md) · **Log cases:** [tilt_log_cases.md](../tilt_log_cases.md)

---

## 1. Motivation & Context

Tilt Physics v2.1 achieved its speed, safety, and blooming goals on `s4u12k_revB` (`−9.5%` exposure-normalized time on `DD_Pumpkin_Lychee`, `0` `WAIT_MAX`, `0` `LOW_Z_FAST_RETURN`, `0` `pull_guard`, `brake_dist = 1.90°`).  
Three concrete engineering gaps remain that should **not** be guessed blindly without multi-resin and Mars 5 Ultra field data:

1. **Island-size dependence in `sgauto_update_viscosity()` (`Z >= 5 mm`):**  
   By Stefan's squeeze-film law ($\tau \propto \eta R^4 / (k h^3)$), the drainage half-life `t_tail` scales with island radius $R$ (`max_isl_cm2`). Currently `v_t = 0.55 + t_tail / 420.0` treats a `20 cm²` solid block identically to a `1.5 cm²` thin wall, so the **same resin** reads thicker on large solid cross-sections than on thin ribs.
2. **No per-layer `visc_idx` column in `peel_log.csv`:**  
   `visc_idx` / `visc_cls` / `visc_tail_ms` are visible live in `/api/status` and WebGUI, but not written per layer into `peel_log.csv`, making offline thermal-thinning and cross-resin calibration slower (requires SIL replay).
3. **Post-fix `SGCURVE_F_CHATTER` closed-loop utilization & M5U live confirmation:**  
   With the v2.1 Stage 4 symmetric reversal fix (`2 * min(|df1|, |df2|)`), `chatter_g` false positives dropped from `300 → 3` on `DD_Pumpkin`. We can now evaluate gentle speed derating on consecutive true chatter layers, while also confirming Mars 5 Ultra (`m5u_*`) live telemetry (`SG_PEEL_PEAKMIN = 180 g`, `sq_scale = 0.625`).

---

## 2. Planned Work Packages

### 2.1 Per-Layer Viscosity Telemetry (`sglog.c`, `peel_log.csv`, Telemetry Studio)
- Add `visc_idx` (float, 2 decimals) and `visc_tail_ms` (int) columns to `peel_log.csv` (appended at the end of the CSV header for backward compatibility with older log parsers and Tilt Sim Lab).
- Expose `visc_idx` as an optional overlay trace in Telemetry Studio (`mods/src/www/js/`) to visualize resin thinning as the vat warms up during a print.
- Update Tilt Sim Lab (`sim/io.py`) to ingest the new columns when present.

### 2.2 Geometry-Normalized Viscosity Estimator (`sgauto.h`)
- **Prerequisite (Stage 0 data):** collect at least 2–3 paired full logs on the same printer across distinct viscosities:
  - **Thin / fast resin** (e.g., water-washable or low-viscosity ABS-like at 25–30 °C),
  - **Standard resin** (fresh ABS-like / 8K),
  - **High-viscosity resin** (existing `Anycubic ECO` / `KorokDiorama` datasets).
- Fit an island-area normalization factor $f(A_{\text{isl}})$ for `t_tail` in the clean body regime (`Z >= 5 mm`), clamped to avoid over-amplifying tiny islands (`max_isl_cm2 < 1.0 cm²`) or under-reporting huge monoliths:
  - Target invariant: `visc_idx` stays within `±0.10` across a print when geometry transitions from `2 cm²` ribs to `20 cm²` solid sections at constant resin temperature.
- Keep `t_tail_censored` (`>= 800 ms`) and `sgauto_sq_scale()` (`1.0` S4U / `0.625` M5U) protections intact.

### 2.3 Consecutive True-Chatter Speed Derating (`sgcurve.h`, `sgdl.c`, `sgtilt.c`)
- Now that `chatter_g` is free of flat-floor corner artifacts, evaluate whether `>= 2` consecutive `SGCURVE_F_CHATTER` layers should trigger a mild `S1` step-down (e.g. `× 0.90`, floored at `static_floor`) in addition to the existing `ramp_hold = 2` layers.
- Verify zero false triggers on `DD_Pumpkin v2.1`, `auto_mode_test`, and `Aaliyah`, and verify earlier protection on `KorokDiorama`.

### 2.4 Mars 5 Ultra (`m5u_*`) Live Telemetry Verification
- Analyze first full `m5u_revA/B` `peel_log.csv` logs running v2.1 (`v1.5.7+`):
  - Confirm `SG_PEEL_PEAKMIN = 180 g` separates real peels from `nopeel` cleanly across thin and viscous resins.
  - Confirm `sq_scale = 0.625` triggers Low-Z Stefan guard and viscosity `500/200 g` gates at the right build-plate forces without false slowdowns.
  - Confirm `SP_BRAKE_DEFF_INIT = 1400 deg/s²` eliminates `L51` brake undershoot on M5U.

### 2.5 Optional Follow-Up: External "Soft Brake" Report
- If external logs (`start_ds, s2_cmd_ds, gate_deg, brake_deg, stop_deg, tilt_reason`) reproduce a `> 5°` brake overshoot on any target/build, diagnose whether it is a `5 Hz` gauge-latency issue, a `SP_BRAKE_DEFF` adaptation edge case, or an `S2` transition quirk.

---

## 3. Validation Gates (Mandatory Before Release)

- [x] **Stage 0 (partial) — Paired Multi-Resin Towers:** collected paired `visc_cal_tower_v22.stl` (`50 µm`, `Balanced`) logs on `s4u12k_revB` (`Anycubic ECO` `200–300 mPa·s` vs `Phrozen Aqua Hyperfine` `300–350 mPa·s`) and recorded Case #6 in [tilt_log_cases.md](../tilt_log_cases.md); M5U live log and extreme thin/heavy resins remain community/optional follow-ups.
- [x] **Stage 1 — Telemetry (`peel_log.csv`):** add `visc_idx` / `visc_tail_ms` columns (`peel_log.csv` + merged session CSV `peel_visc_idx`/`peel_visc_tail_ms`), optional `Viscosity` trace & inspector row in Telemetry Studio, and ingest in `log_audit.py` + Tilt Sim Lab (`replay_cal.py`); verified `s4u12k_revB` ARM `AA=1` build, `check_www.sh`, `test_log_audit.py`, and Tilt Sim Lab `make test`.
- [x] **Stage 2 — Geometry-Independent Viscosity Estimator (`sgauto.h`, `sgtilt.c`, `sgautotest.c`):** implemented `sgauto_update_viscosity_ex(..., chord_mm)` using hydraulic drainage length `d_eff = min(chord_mm, sqrt(100 * max_isl_cm2))`, quadrature reference `t_ref = sqrt(170^2 + (0.41 * d_eff^2)^2)`, step-down ledge envelope guard (`visc_deff_env`), and small-island fast-drainage noise gate; step drift across `20 → 12 cm²` reduced to `−0.01` (ECO) / `+0.02` (Hyperfine), solid `8c` (`2.09 → 0.94`), hollow `DD_Pumpkin` (`0.87`), and small `auto_mode` (`1.16`) all Normal; passed host ASan/UBSan (`sgautotest` S4U + M5U, `sgcurvetest`, `sgdltest`, `sgpeeltest`), `s4u12k_revB` ARM `AA=1` build, and Tilt Sim Lab `make test`.
- [x] **Stage 3 — Tilt Sim Lab A/B Gate & Chatter Evaluation:** wired `chord_mm` into `tilt-sim-lab/csrc/sgtap_sil.c`; across all 7 scenarios (`DD_Pumpkin`, `Balanced`): `0` `HIGH` alerts, `0` `EARLY_STOP`, `0` `OVERLOAD_RUN`, clean viscosity separation (`thin 0.73×`, `calibrated 0.89×`, `std 0.99×`, `slow_gauge 1.06×`, `stretched_fep 1.10×`, `m5u 1.25×`, `viscous_cold 1.74×`), SIL replay `lim_mae = 0.0 g` on `ECO`/`Hyperfine`/`8c`/`DD_Pumpkin`, `make test` `21/21 PASS`; `SGCURVE_F_CHATTER` hit `0` times across all 4 clean v2.1 prints, so existing `ramp_hold = 2` is kept without adding speculative `S1` derating.
- [x] **Stage 4 — Live 1:1 Print, CPL Parity, ML Retraining & Docs:** verified live on `s4u16k_revB` (`Conjure Sculpt Beige`, `40 µm`, `35 °C`, `Balanced`, `600` layers: `visc_idx = 1.93–2.08× [Heavy]` across `20 → 12 cm²`, locked at `2.04×` across `275` small-island layers, `RAMPMODE=1` braking med `0.30°` / max `1.20°`, slow-peel vat heating active, `WAIT_MAX = 0`, `pull_guard = 0`, SIL replay `lim_eff_mae = 0.5 g`, `99.5%` reason match), confirmed `cpl on` ↔ `cpl off` parity on `s4u12k_revB` (`1.05–1.13×` vs `1.07–1.08×`), retrained Tilt Sim Lab 12K ML (`9` sessions / `12,999` rows, `5` groups), and updated [tilt_log_cases.md](../tilt_log_cases.md) (Case #7), [tilt_physics_notes.md](../tilt_physics_notes.md), and [STATUS.md](../../STATUS.md). *(M5U live confirmation remains a community follow-up.)*
