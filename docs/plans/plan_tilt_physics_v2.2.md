**Language:** English *(primary)* · [Polski](plan_tilt_physics_v2.2_PL.md)

# Plan: Tilt Physics v2.2 — Geometry-Normalized Viscosity, Telemetry & Multi-Resin Calibration

**Status:** Draft / Roadmap *(follows completed Tilt Physics v2.1 / `v1.5.7`)*  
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

- [ ] **Stage 0 — Multi-Resin & M5U Data:** collect thin-resin reference print + M5U live log; add to [tilt_log_cases.md](../tilt_log_cases.md).
- [x] **Stage 1 — Telemetry (`peel_log.csv`):** add `visc_idx` / `visc_tail_ms` columns (`peel_log.csv` + merged session CSV `peel_visc_idx`/`peel_visc_tail_ms`), optional `Viscosity` trace & inspector row in Telemetry Studio, and ingest in `log_audit.py` + Tilt Sim Lab (`replay_cal.py`); verified `s4u12k_revB` ARM `AA=1` build, `check_www.sh`, `test_log_audit.py`, and Tilt Sim Lab `make test`.
- [ ] **Stage 2 — C Algorithm & Unit Tests:** implement geometry-normalized `t_tail` + optional chatter derating; pass all host ASan/UBSan suites (`sgautotest` S4U + M5U, `sgcurvetest`, `sgdltest`, `sgpeeltest`) and `s4u12k_revB` ARM `AA=1` build with zero warnings.
- [ ] **Stage 3 — Tilt Sim Lab A/B Gate:** `0` new `HIGH` alerts, `0` `EARLY_STOP` / `OVERLOAD_RUN`, verified constant `visc_idx` across varying `max_isl_cm2`.
- [ ] **Stage 4 — Live 1:1 Print & Docs:** live print verification + update [tilt_physics_notes.md](../tilt_physics_notes.md), [tilt_log_cases.md](../tilt_log_cases.md), and [STATUS.md](../../STATUS.md).
