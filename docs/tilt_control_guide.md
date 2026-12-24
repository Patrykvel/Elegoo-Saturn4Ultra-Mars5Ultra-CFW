# How the Tilt Control Algorithms Work Together (Guide)

This document explains how all Tilt Control components in the CFW interact:
- **Tilt Speeds** ([sgtilt.c](../mods/src/sgtap/sgtilt.c)) — custom release/return speeds, two-stage move fix, Slow Layers, Quiet Tilt PWM.
- **Layer Vision / Geometry** ([sglayer.c](../mods/src/sgtap/sglayer.c)) — passive SPI stream tap computing per-layer geometry (`cm2`, `ymin`, `ymax`, `zones`, `chord_mm`, `mono`).
- **Dynamic Lift** ([sgdl.c](../mods/src/sgtap/sgdl.c)) — adaptive start speed `start_ds` + Auto-Slow + `vfast` acceleration.
- **Dynamic Tilt & Unified Peel Detector** ([sgpeel.c](../mods/src/sgtap/sgpeel.c)) — separation detection (`peak_sep` / `nopeel`), hinge protection (Geometry Gate), secondary-pull guard (`sec_pull`), `Snap-off burst`, and stroke shortening (`VMAX = 0`).
- **Strain Gauge & References** ([sglog.c](../mods/src/sgtap/sglog.c), [sgweb.c](../mods/src/sgtap/sgweb.c)) — 40 Hz (12K/M5U) or 5 Hz (16K) samples, calibrated `PLATE` weight, and air reference `cur_air_ref()`.

---

## 1. The Big Picture — Data Flow

```mermaid
flowchart TD
    SPI["SPI LCD (sglayer.c)<br/>cm2, ymax, zones, chord_mm, mono"] -->|latched during UV exposure| GEOM["sp_cur_geom<br/>(exact layer N)"]
    SG["Strain Gauge (sglog.c)<br/>40 Hz CS1237 / 5 Hz UART"] -->|6 unique samples| BASE["base_raw<br/>(pre-release baseline)"]
    JREF["Air Calibration Ref<br/>jref.raw + PLATE (sgweb.c)"] -->|cur_air_ref| PMIN["peak_min<br/>0.27*PLATE + buoy_g"]

    GEOM --> DL["Dynamic Lift (sgdl.c)<br/>dl_ctl_geom -> start_ds"]
    GEOM --> GATE["Geometry Gate (sgpeel.c)<br/>geom_deg, gate_deg, vfast_gate, nopeel_deg"]
    BASE --> PMIN
    BASE --> DET["Unified Peel Detector (sgpeel.c)<br/>sp_det_feed / sp_det_angle (250 Hz)"]
    PMIN --> DET
    SG -->|live samples| DET
    GATE --> DET

    DL -->|start speed| MOT["TMC5130 / fq6630 Motor (sgtilt.c)"]
    DET -->|bit 1: vfast| MOT
    DET -->|opt-in: 12 deg Snap-off| MOT
    DET -->|bit 0: VMAX=0 brake| MOT
    DET -->|pre_vfast_min_g| DLU["dl_ctl_update()<br/>update start_ds for layer N+1"]
    DLU --> DL
```

**Core principle:** Dynamic Lift and Dynamic Tilt **do not run two separate detectors**. Both are driven by a **single** detector in `sgpeel.c` running in a 250 Hz loop (every 4 ms) during the release move (`0..140°`), emitting two triggers:
- **bit 1 (`vfast`)** — "the layer separated (or had no peel) and passed `vfast_gate`, safe to speed up the motor."
- **bit 0 (`stop`)** — "passed `max(gate_deg, sep_deg + follow_deg)` with no active secondary pull, safe to brake (`VMAX = 0`)."

---

## 2. Single-Layer Timeline (Step by Step)

```mermaid
sequenceDiagram
    participant C as chitu (stock)
    participant L as sglayer.c
    participant T as sgtilt.c / sgdl.c
    participant P as sgpeel.c (250 Hz)
    participant M as TMC5130 Motor

    Note over C,L: 1. UV Exposure of Layer N
    C->>L: Streams layer image over SPI
    L->>T: sp_latch_geom() latches cm2, ymax, zones, chord, mono

    Note over C,M: 2. Release Move Start (t_move)
    C->>T: Commands release move (0 -> 140 deg)
    T->>T: dl_decide(): reads base_raw + sp_cur_geom
    T->>T: dl_ctl_geom(): checks soft-handoff / Auto-Slow / area jump
    T->>M: Starts move at start_ds
    T->>P: sp_arm(): computes peak_min (+buoy_g) and angle gates

    Note over P,M: 3. Stroke 0..140 deg (sp_poll loop every 4 ms)
    loop every 4 ms
        P->>P: sp_det_feed(raw, deg) + sp_det_angle(deg)
        alt separation confirmed (bit 1)
            P->>M: Accelerates to vfast (or caps at 50 deg/s near stop)
            P->>P: vfast_boosted = 1 (freezes peak for Dynamic Lift)
        end
        alt Snap-off enabled and !sec_pull (12 deg before stop_target)
            P->>M: Short full-vfast burst (freezes reb_end)
        end
        alt stop_target reached and !sec_pull (bit 0)
            P->>M: VMAX = 0 (smooth decel ramp ~2.5-3 deg)
            P->>C: Syncs axis->cur_steps + sets sp_short_pend = 1
        end
    end

    Note over T,P: 4. End of Release (dl_finish + sp_finish)
    P->>T: Passes pre_vfast_min_g (peak before vfast)
    T->>T: dl_ctl_update(): computes start_ds for layer N+1
    T->>T: Appends row to peel_log.csv
```

---

## 3. Module Interactions & Priorities

### A. Precedence Matrix (Who Overrides Whom)

| Layer / Mode | Tilt Speeds | Dynamic Lift (`start_ds` / `vfast`) | Dynamic Tilt (Stroke Shortening) |
|---|---|---|---|
| **Slow Layers** (listed layer) | Uses `SLOWTILT` set | **Disabled** (`sl.active = 1`) | **Disabled** (full `140°`) |
| **Base layers (`layer <= N`)** | Block 1 (`L <= N`) | **Active** (starts at `10 deg/s`, `vfast` enabled) | **Disabled** (`full_stroke = 1`, always `140°`) |
| **Normal layers (`layer > N`)** | Block 2 (`L > N`) | **Active** (+ Auto-Slow and 1-layer soft-handoff at `N+1`) | **Active** (shortens stroke after separation) |

> **Note:** `Layer switch N` is synced two-way between Tilt Speeds (`TILTCUSTOM`) and Dynamic Tilt (`SMARTPEEL.base_layers`). Changing `N` in either place updates both.

---

### B. Peel Threshold `peak_min` & Buoyancy Compensation

When the build plate is submerged in resin (low Z), buoyancy pushes upward by roughly `+150..+200 g`. As the vat tilts away, losing that buoyancy drops the gauge reading by `-150..-200 g` **even with zero FEP adhesion**.

To prevent false peel detections at low Z, `sgpeel.c` computes a per-layer `peak_min`:
1. **Dry-plate baseline:** `base_pmin = clamp(0.27 * PLATE_g, 80, 800)` (e.g., `1190 g` → `321.3 g`; uncalibrated fallback `SG_PEEL_PEAKMIN`: `350 g` 12K / `180 g` M5U / `100 g` 16K).
2. **Submerged buoyancy offset:**
   ```
   buoy_g = (base_raw - cur_air_ref) / k
   peak_min = base_pmin + clamp(buoy_g, 0, 0.75 * base_pmin)
   ```
   - `cur_air_ref()` always uses the air calibration zero (`jref.raw`), **never** Dynamic Wait's `wait tare` (which is sampled while submerged and would zero out `buoy_g`).
   - Once the plate rises above the resin surface, `buoy_g <= 0` and `peak_min` returns smoothly to exact `base_pmin`.

---

### C. Geometry Gate (`vis_mode`, Hinge Protection)

The vat pivots around a rear hinge (`ymax = 0` = front dropping edge, `ymax = 1` = rear hinge). The same crank rotation produces over **3× less** vertical separation at the rear than at the front (`lever = 1.0 - 0.68 * ymax`).

From the decoded layer image, `sp_geom_angle()` computes a minimum crank angle `geom_deg` (weighted by `mono` — thin supports get weight `0.25`, solid monoliths `1.0`). Behavior depends on front-to-back object bands (`zones`):

| Case | `vfast_gate` (when speedup is allowed) | `nopeel_deg` (when no-peel confirms) | `gate_deg` (minimum brake angle) | Rationale |
|---|---|---|---|---|
| **Geometry Gate OFF (`vis=0`)** | `0°` | `20°` | `min_deg` (default `45°`) | Pure force detector, zero geometry gating. |
| **Single zone (`zones == 1`)** | `0°` | `clamp(20°/lever, 20°, geom_deg)` | `min_deg` (or `geom_deg` during `auto_slow`) | Real force peaks are never artificially slowed down, while tiny rear-hinge supports cannot cut off at `20°`. |
| **Multi-zone (`zones >= 2`) — solid** | `geom_deg` | `max(20°, geom_deg)` | `max(min_deg, geom_deg)` | An early front-part peel never accelerates or brakes before the rear hinge part peels. |
| **Multi-zone (`zones >= 2`) — supports (`mono < 0.15`, no Auto-Slow)** | `max(20°, 0.75 * geom_deg)` | `max(20°, 0.75 * geom_deg)` | `max(min_deg, geom_deg)` | Pure support layers clear `nopeel`/`vfast` earlier while keeping full `geom_deg` for braking. |
| **Missing image (`valid == 0`)** | `128°` | `128°` | `128°` | Conservative safety fallback. |

---

### D. Separation Detector (`sgpeel.c`) — 2 Confirmation Paths + `sec_pull`

On each force sample `g = (raw - base_raw) / k` (peel pull is **negative**):
1. **Path 1 — Real Peel (`peak_sep = 1`):**
   - Force exceeded the floor: `-layer_min_g >= peak_min`.
   - Rebound from the peak is at least `rebound_pct` (default `35%`, GUI-configurable) for **`NRISE` consecutive unique samples** (`4` at 40 Hz ≈ 100 ms; `2` at 5 Hz ≈ 400 ms).
   - *Buoyancy-drain path (`buoy_hold`):* if the peak sits just above the floor (`peak_min .. 2 * peak_min`), has stopped pulling deeper for `>= 20°`, and recovered `>= 15%` for `NRISE` samples — treated as a draining buoyancy wave rather than stuck FEP.
   - Records `sep_deg = deg` and `sep_min_g = layer_min_g`.
2. **Path 2 — No Peel (`nopeel = 1`):**
   - Angle reached `nopeel_deg` while `-layer_min_g < peak_min`.
   - Records `sep_deg = deg` and `sep_min_g = layer_min_g`.
3. **Secondary-Pull Guard (`sec_pull`):**
   - If force pulls more than `150 g` deeper than `sep_min_g` (and exceeds `peak_min`) **after** initial separation — `sec_pull = 1`.
   - While `sec_pull` is active, **both Dynamic Tilt braking and `Snap-off burst` are blocked**.
   - Clears only after a full `NRISE`-sample rebound, shifting `sep_deg` forward so the secondary peel still receives full `follow_through`.

---

### E. `vfast`, `Snap-off burst`, and Braking (`stop_target`)

1. **Planned stop angle (`sp_det_stop_target`):**
   ```
   stop_target = max(gate_deg, sep_deg + follow_deg)
   ```
   Because `sep_deg` (actual separation angle) is tracked separately from `vfast_deg`:
   - on a multi-zone layer that peeled at `20°` with `geom_deg = 58°`, braking starts right at **`58°`** (no wasted `+12°` past the gate),
   - if a rear object peeled late (e.g. `62°`), braking still waits full `62° + 12° = 74°`.
   - TMC5130 `VMAX = 0` ramp adds ~`2.5–3.0°` of deceleration distance.
   - If `stop_target >= 134°` (`140° - 6°`), braking is skipped.
2. **Near-stop `vfast` capping (`sp_handle_ev`):**
   - When `<= 45°` remain before `stop_target` with Dynamic Tilt active:
     - if `start_ds >= 49.5 deg/s` or `<= 12°` remain → **skip `vfast`** (avoid a pointless jerk right before braking),
     - otherwise cap `vfast` at **`50 deg/s`**.
   - Whenever `R_VMAX` is actually raised, `vfast_boosted = 1` **freezes `pre_vfast_min_g`** so hydrodynamic drag at `vfast` speed never corrupts Dynamic Lift.
3. **Opt-in `Snap-off burst` (`cfg.snap = 1`):**
   - Fires `12°` before `stop_target` (only when `!sec_pull`) at full `vfast` to snap off any remaining resin film right before braking.
   - `sp_det_mark_snap()` freezes `reb_end` (preserving true pre-snap rebound telemetry) and `pre_vfast_min_g` (protecting Dynamic Lift).
4. **Two-stage return guard (`sp_short_pend`):**
   - After stopping at `actual` steps, `axis->cur_steps` (`+0x50`) is synced in `chitu` and `sp_short_pend = 1` is set.
   - If a 2-stage return profile has its stage angle above `actual`, `t_move()` intercepts the erroneous downward stage-1 move so stage 2 returns straight to `0°`.

---

### F. Dynamic Lift (`sgdl.c`) — Layer-to-Layer Speed Controller

Maintains a speed factor `f` (`0.001 .. 1.0`), yielding `start_ds = clamp(base_ds * f, 10 deg/s, base_ds)`.

#### Pre-release (`dl_ctl_geom`, feed-forward from latched layer geometry):
1. **1-layer soft-handoff (e.g. `N -> N+1`):** when `base_ds` jumps by `> 15%` (e.g. `20` → `70 deg/s`), rescales `f` so 1 probe layer runs at the previous physical speed (`mode = 3`). If `peak_g < 55% limit`, saved `f` unlocks immediately.
2. **Auto-Slow (`auto_slow = 1`, `layer > N`):** when monolith-weighted effective area `eff = cm2 * (0.25 + 0.75 * mono)` jumps by `>= 5 cm²` **and** `> 1.8×` **and** `chord_mm >= 5 mm` (supports → solid floor), drops **only `start_ds`** to `min(20 deg/s, 0.5 * cur)` for up to 3 layers (`mode = 3`, recovering 70% → 85%).
3. **Classic area guard (when Auto-Slow is off):** scales `f` by `sqrt(prev_eff / eff)` on `> 1.8×` jumps.

#### Post-release (`dl_ctl_update`, closed loop driven by `peak_g = pre_vfast_min_g`):
- **Auto-Slow / handoff early-exit:** `peak_g < 55% limit` cancels remaining slow layers and restores saved `f`. `peak_g >= 75% limit` hands control straight back to the closed loop.
- **Over limit (`peak_g > limit`, `mode = 1`):** 1-layer proportional step-down `f *= clamp(0.88 * limit / peak_g, 0.35, 0.90)`.
- **Inside target deadband (`75%..100% limit`, `mode = 0`):** holds `f` constant (zero sawtooth oscillation).
- **Below deadband (`peak_g < 75% limit`, `mode = 2`):**
  - real peel: gentle `+6%`/layer ramp up to `100%` of `base_ds`,
  - `nopeel` (thin supports): `+6%`/layer ramp capped at **`35%` of `base_ds`** so bare supports do not blindly max out start speed before a sudden solid overhang.

---

## 4. `peel_log.csv` Quick-Reference Cheat Sheet

| Column | Meaning | What to Look For |
|---|---|---|
| `kind` | `sep` (real peel), `nopeel` (below `peak_min`), `none` (unconfirmed by 140°) | `none` on L2 (bottom compression) is normal; `none` above base layers means `rebound %` is too high or part didn't release. |
| `peak_g`, `peak_deg` | Deepest negative force on the layer and angle where it occurred | Compare against `cfg_pmin` and Dynamic Lift `limit`. |
| `sep_deg` | Actual angle where `peak_sep` or `nopeel` confirmed | Always `<= stop_deg`. On `zones >= 2`, shows true separation angle independent of `geom_deg`. |
| `geom_deg`, `gate_deg` | Geometry-computed angle and active minimum stop gate | `zones == 1`: usually `gate_deg = min_deg (45°)`; `zones >= 2`: `gate_deg = max(min_deg, geom_deg)`. |
| `stop_deg` | Actual tilt stop angle | Should be roughly `max(gate_deg, sep_deg + follow) + 2.5..3°` (decel distance). |
| `reb_end` | Rebound % from peak (frozen before `snap`) | Should be positive and normally `>= cfg_reb` for `sep` (or `>= 15%` for `buoy_hold`). |
| `cfg_pmin` | Active `peak_min` for this layer (with buoyancy offset) | Higher than `0.27 * PLATE` while submerged at low Z; drops back to `0.27 * PLATE` once clear of resin. |
| `start_ds` | Start speed (`deg/s`) chosen by Dynamic Lift | Should ramp `+6%`/layer when `peak_g < 75% limit`, hold flat in `75..100%`, and drop only on `peak_g > limit` or Auto-Slow. |
| `cm2`, `ymax`, `zones`, `chord_mm`, `mono` | Layer geometry from `sglayer.c` | `mono ≈ 0` = thin supports, `mono = 1` = solid monolith (`chord >= 20 mm`). |
