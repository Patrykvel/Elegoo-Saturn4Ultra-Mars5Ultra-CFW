# How the Printer's Smart Control & Protection Algorithms Work (Guide)

This guide explains in plain language how all closed-loop motion control and print-protection systems in the CFW work together on every layer:

- **Vision — Layer Vision** ([sglayer.c](../mods/src/sgtap/sglayer.c), [sglayer_cc.h](../mods/src/sgtap/sglayer_cc.h)) — passively decodes the LCD image stream in real time to know exact lit area, largest single connected island, position relative to the rear hinge, and closed interior cavities (potential suction cups).
- **Touch — 40 Hz / 5 Hz Force Sensor** ([sglog.c](../mods/src/sgtap/sglog.c), [sgwait.c](../mods/src/sgtap/sgwait.c)) — continuously measures both downward resin squeeze resistance on return (*squish*) and upward release resistance from the FEP film (*peel*).
- **Dynamic Wait** ([sgwait.c](../mods/src/sgtap/sgwait.c)) — waits before UV exposure just long enough for displaced resin to flow out and force to settle.
- **Dynamic Lift & Auto-Slow** ([sgdl.c](../mods/src/sgtap/sgdl.c)) — adapts peel start speed to stay under your force limit, slows down ahead of sudden cross-section jumps or suction cups, and accelerates (`vfast`) once the layer releases.
- **Dynamic Tilt & Geometry Gate** ([sgpeel.c](../mods/src/sgtap/sgpeel.c), [sgtilt.c](../mods/src/sgtap/sgtilt.c)) — detects the exact release moment and shortens unnecessary vat travel while protecting rear-hinge parts.
- **Suction Cup Protection** ([sgpeel.c](../mods/src/sgtap/sgpeel.c), [sgdl.c](../mods/src/sgtap/sgdl.c), [sgwait.c](../mods/src/sgtap/sgwait.c)) — tells vented hollow parts apart from real unvented suction cups, automatically slows release when vacuum is confirmed, and alerts you once per print.
- **Failed Print Guard & Vat Debris Guard** ([sgpeel.c](../mods/src/sgtap/sgpeel.c), [sgvat.c](../mods/src/sgtap/sgvat.c), [sgwebd.tcl](../mods/customer/mod/sgwebd.tcl)) — detects print detachment on-printer (popup, optional buzzer, and browser-free Auto-Pause) and protects the LCD from vat debris or an unlocked build plate.

---

## 1. The Big Picture — How Everything Connects

```mermaid
flowchart TD
    SPI["LCD Layer Stream (sglayer.c)<br/>area cm2, largest island, hinge pos, cavities"] --> GEOM["Current Layer Geometry"]
    SG["Force Sensor (40 Hz 12K/M5U · 5 Hz 16K)"] --> WAIT["Dynamic Wait (sgwait.c)<br/>resin settling, squish_g, squish_hold_g"]
    SG --> DET["Unified Peel Detector (sgpeel.c)<br/>250 Hz loop (every 4 ms)"]
    CAL["Plate Weight (PLATE) + Air Zero"] --> DET

    GEOM --> WAIT
    GEOM --> DL["Dynamic Lift + Auto-Slow (sgdl.c)<br/>adaptive start speed"]
    GEOM --> GATE["Geometry Gate (sgpeel.c)<br/>rear hinge protection"]
    GATE --> DET

    DL -->|safe start speed| MOT["Vat Tilt Motor (TMC5130)"]
    DET -->|released: accelerate vfast| MOT
    DET -->|stop target: smooth brake| MOT

    DET -->|pre-vfast peak| DL
    DET --> SUC["Suction Cup Classifier<br/>(0 none · 1 vented · 2 suction cup)"]
    WAIT -->|squish + wait time| SUC
    SUC -->|<=20 deg/s cap + extended gate| DL
    SUC -->|amber popup once per print| UI["WebGUI / Alerts / Buzzer"]

    DET --> FAIL["Failed Print Guard (C)<br/>5 rules + squish/suction vetoes"]
    WAIT -->|squish_hold_g at +0.5 s| FAIL
    SUC -->|suction veto| FAIL
    FAIL -->|Alert / Buzzer| UI
    FAIL -->|opt-in headless Auto-Pause| PAUSE["sgwebd.tcl -> native SDCP Pause"]
```

**Core principle:** Dynamic Lift and Dynamic Tilt **share one unified release detector** (`sgpeel.c`, evaluated every 4 ms). Start speed, post-peel acceleration, and stroke shortening never fight each other.

---

## 2. One Layer from Start to Finish

```mermaid
sequenceDiagram
    participant C as Printer (chitu)
    participant L as Layer Vision (LCD)
    participant W as Dynamic Wait
    participant T as Dynamic Lift / Tilt
    participant G as Protection (Suction / Detach)

    Note over C,W: 1. Plate lowers back onto the FEP film
    W->>W: Measures return hydraulic squeeze (squish_g) and +0.5 s sustained hold (squish_hold_g)
    W->>C: Releases wait as soon as resin settles and force stops decaying

    Note over C,L: 2. UV Exposure of Layer N
    C->>L: Streams layer image to the LCD
    L->>T: Latches area, largest island, rear-hinge span, and enclosed cavities

    Note over C,T: 3. Vat Release Start (0 -> 140 deg)
    T->>T: Computes peel floor (plate weight + live resin buoyancy)
    T->>T: Checks Auto-Slow / suction cap / N->N+1 speed handoff
    T->>C: Starts tilt smoothly at adaptive start speed

    Note over T: 4. Peel Stroke (every 4 ms during motion)
    T->>T: Tracks peel peak and rebound confirmation (or no-peel)
    T->>C: Accelerates (vfast) once separated and past hinge gate
    T->>C: Softly brakes vat early (Dynamic Tilt) when no secondary pull remains

    Note over T,G: 5. End of Layer (post-release)
    T->>T: Updates next layer's start speed (from pre-vfast peak only)
    G->>G: Classifies any closed cavity (2 consecutive hits = confirmed suction cup)
    G->>G: Runs 5 detachment rules (Alert or opt-in Auto-Pause)
```

---

## 3. How Each System Works (Plain English)

### A. Plate Weight & Buoyancy Compensation (`peak_min`)

While the build plate is submerged in resin near the bottom of the vat, buoyancy pushes it upward by roughly `150–200 g`. When the vat tilts away, losing that buoyancy drops the sensor reading by `-150..-200 g` **even with nothing stuck to the FEP**.

So the threshold for confirming a real peel adapts automatically:
1. **Dry-plate baseline:** **`27%` of calibrated dry plate weight** (`PLATE`, e.g., `1190 g` → **`321 g`**; uncalibrated fallback: `350 g` 12K, `180 g` Mars 5 Ultra, `100 g` 16K).
2. **Submerged offset:** while submerged, current buoyancy (up to `+75%` of baseline) is added using the air calibration zero (never submerged wait tare).
3. Once the plate rises above the resin surface, the threshold returns smoothly to the exact dry baseline.

---

### B. Why Largest Connected Island Matters More Than Total Area

Two layers can both have `5 cm²` of lit pixels and behave completely differently:
- **A forest of 60 thin supports** — resin flows between pins effortlessly and peel force is tiny.
- **One solid `5 cm²` disc** — squeeze-flow resistance scales with radius to the fourth power ($R^4$) and peel pull is high.

That is why `sglayer.c` tracks **connected islands** (`max_isl_cm2`, `isl_cnt`):
- **Dynamic Wait** extends settling guards only on solid-island jumps, not support forests.
- **Auto-Slow** slows peel start only when a solid island (`≥ 2 cm²`) jumps sharply (`+5 cm²` and `> 1.8×`), ignoring support-only growth.
- **Failed Print Guard** treats a layer as "solid" only when `cm2 ≥ 1.5` and `max_isl_cm2 ≥ 1.2` (or `cm2 ≥ 6.0`), so thin supports never cause false no-peel alerts.

---

### C. Hinge Protection (Geometry Gate) & Dynamic Tilt

The vat pivots on a rear hinge — the same crank angle lifts the film **over 3× less at the rear than at the front**.

1. **Geometry Gate (ON by default):**
   - **Single object (`zones = 1`):** real peels are never slowed down (`vfast` fires immediately on release), while tiny supports near the rear hinge cannot prematurely time out as no-peel at `20°`.
   - **Multiple front-to-rear objects (`zones ≥ 2`):** an early peel at the front will **not** speed up or stop the vat until the angle clears the safe geometric minimum for the rear part (`geom_deg`).
2. **Release Confirmation & Secondary-Pull Guard (`sec_pull`):**
   - Real release confirms after crossing `peak_min` and rebounding by `≥ 35%` (GUI-configurable) for `4` consecutive 40 Hz samples (~100 ms).
   - If another part starts pulling deeper (`> 150 g` below initial release), **`sec_pull`** immediately holds braking and `Snap-off` until that pull also cleanly rebounds.
3. **Stroke Shortening:**
   - Instead of always running to `140°`, the vat softly brakes at `max(gate_deg, sep_deg + follow_deg)` (plus ~`2.5–3°` decel ramp).
   - If `≤ 45°` remain before stopping, `vfast` is capped (`50 deg/s`) or skipped so the motor doesn't jerk right before braking.
   - Opt-in **`Snap-off burst`** (off by default) adds a brief full-speed flick `12°` before braking to cleanly break lingering resin film.
   - Base layers (`1..N`) and manual *Slow Layers* always run the full `140°` stroke.

---

### D. Dynamic Lift — Adaptive Start Speed

Dynamic Lift keeps peel force under your target limit (e.g. `2000–3000 g`) without sawtooth speed oscillation:

| Layer Force | Dynamic Lift Action |
|---|---|
| **Over limit (`> 100%`)** | Immediate 1-layer proportional step-down back into the safe band. |
| **Target deadband (`75–100%`)** | Holds speed rock-steady (zero oscillation). |
| **Light peel (`< 75%`, real peel)** | Gently ramps up **`+6%` per layer** toward your base speed. |
| **Supports only (`nopeel`)** | Caps gentle ramp at **`35%`** of base speed so thin supports don't max out speed before a sudden solid floor. |
| **Sudden supports → solid jump (*Auto-Slow*)** | Pre-slows start speed to `≤ 20 deg/s` for up to 3 layers. If force turns out light (`< 55%` limit), **immediately restores full speed** (*early-exit*). |
| **Base → normal switch (`N → N+1`)** | Runs 1 probe layer (*soft-handoff*) at the previous physical speed; unlocks immediately if light. |

> **Important:** Dynamic Lift learns strictly from the peak measured **before `vfast` accelerates** (`pre_vfast_min_g`), so high-speed fluid drag never tricks it into slowing down.

---

### E. Suction Cup Detection & Protection

Hollow models create closed rings on the LCD — but **not every closed ring is a suction cup**. Properly vented hollow parts drain freely and should not be slowed down.

CFW uses a **hybrid vision + force classifier**:

1. **LCD Vision (`sglayer_cc.h`):** detects closed dark cavities that never touch the LCD border (`≥ 0.5 cm²` single or `≥ 0.8 cm²` combined).
2. **Physical verification on the force sensor:**
   - **Vented hollow part (`state = 1`, full speed):** tiny retract squish (`< 80 g/cm²`) and fast settling (`< 1.8 s`) activate the **vented veto** — zero unnecessary slowdown.
   - **Confirmed suction cup (`state = 2`):** **2 consecutive layers** with a closed cavity plus elevated peel stress (`≥ 1.65×` print baseline) **or** high hydraulic squish + slow settling (`≥ 2.5 s` or hitting *Max Wait*).
3. **Automatic protection & user notice:**
   - **Dynamic Lift** caps peel start speed to **`≤ 20 deg/s`** while the unvented cavity persists (plus a gentle 1-layer probe when a new `≥ 1.5 cm²` cavity first closes).
   - **Geometry Gate** extends the safe stop angle to account for cavity vacuum.
   - **Dynamic Wait** adds extra settling protection before UV exposure.
   - **Once-per-print amber popup (`⚠ Suction Cup Detected`):** silently notifies you (no buzzer) with cavity area, measured stress/squish, why it triggered, whether protection is active, and a one-click *Inspect Telemetry* button.

---

### F. Failed Print Guard (On-Printer Detachment Detection & Auto-Pause)

Runs **directly in C on the printer** — works even with no browser open. Configure it in *Overview → Features → Safety → Failed Print Guard*:
- **Off** — offline Telemetry Studio banner only.
- **Alert *(default)*** — instant WebGUI popup + alert log + optional printer buzzer.
- **Auto-Pause** — triggers a native SDCP pause (`Cmd: 129`) via `sgwebd.tcl`, finishes the in-flight layer, turns off UV, and lifts the plate cleanly (at most **once per print** so clicking *Resume* never loops).

#### 5 independent detection rules:

| Rule | Plain-English Meaning | Alert | Auto-Pause |
|---|---|---|---|
| **1. `nopeel`** | Solid layer (`≥ 1.5 cm²`, island `≥ 1.2 cm²`) shows zero peel force above the buoyancy floor. | 3 consecutive | 5 consecutive |
| **2. `zeroDrop`** | **Small or hollow parts** (`≥ 0.20 cm²`, e.g., hollow cone on supports): healthy peel (`≥ 60 g`) suddenly collapses to near zero (`< 15 g` and `< 10%` of baseline) with no sustained squish. | 3 consecutive | 5 consecutive |
| **3. `lowStress`** | Peel stress stays very low (`< 75 g/cm²`) — catches massive partial failures (e.g. 75–85% of a multi-part plate lost). **Suppressed** while Dynamic Lift is actively throttling (`dl_f < 0.90`) or when force is still heavy (`≥ 2200 g`). | 5 consecutive | 6 consecutive |
| **4. `earlyReb`** | Separation finishes `≥ 18°` early with high rebound (`≥ 65%`), bare-plate force (`< 1.85× peak_min`), and `< 190 g/cm²` stress. | 4 consecutive | 5 consecutive |
| **5. `early`** | Repeated abnormally early peels (`< 22°` and `< 45%` of geometry angle) with bare-plate force and `< 190 g/cm²` stress. | 4 of 6 layers | 5 of 6 layers |

#### Double false-pause protection:
- **Sustained hydraulic veto (`squish_hold_g`):** measures whether resin squeeze force is still held **`+0.45..0.75 s` after the return peak** (`≥ 150 g` and `≥ 35 g/cm²`). A bare-plate low-Z splash decays in `< 0.25 s` (never vetoes), while a solid attached part holds pressure longer regardless of *Min wait* or *Dynamic Wait* settings.
- **Suction cup veto (`suction == 2`):** prevents active suction cups from tripping angular detachment rules or Auto-Pause.
- **Clear "Why" popup:** every alert/pause popup displays the exact measured numbers vs print baseline/buoyancy floor so you immediately know why it fired.

> **Physical reality check:** a single load cell measures total force across the entire plate. Full detachment of a single model (even tiny `0.38 cm²` hollow parts) or losing most of a plate (`~75–85%`) is caught reliably within 3–6 layers. Losing 1 tiny miniature out of 10 (`10–25%` of area) or a soft overhang that self-recovers stays within normal resin/geometry variation so healthy prints are never falsely paused.

---

### G. Vat Debris Guard (Pre-Print LCD Protection)

Using your learned vat floor height (`Z_base`), Vat Debris Guard watches downward Z motion (*probe*, *pre-heat*, and *level*). If unexpected resistance occurs above the floor, it immediately stops Z, lifts the plate safely upward, and shows a plain-English alert — reminding you to **check the build plate lock & vat** if contact happened above `Z = 20 mm`, or inspect the FEP for cured debris near the bottom.

---

## 4. Precedence Table

| Priority / Layer | Tilt Speeds | Dynamic Lift | Dynamic Tilt |
|---|---|---|---|
| **1. Slow Layers** (listed layer) | `SLOWTILT` set | Disabled | Disabled (full `140°`) |
| **2. Base layers (`1..N`)** | Block 1 (`L <= N`) | Active (starts at `10 deg/s`) | Disabled (full `140°`) |
| **3. Normal layers (`> N`)** | Block 2 (`L > N`) | Active + Auto-Slow + Suction Cap | Active (shortens stroke) |

> `Layer switch N` stays synced two-way between *Tilt Speeds* and *Dynamic Tilt*.

---

## 5. `peel_log.csv` & Telemetry Studio Cheat Sheet

| Column | Meaning | How to Read It |
|---|---|---|
| `kind` | `sep` (real peel), `nopeel` (below floor), `none` (unconfirmed by 140°) | `nopeel` on supports is normal; consecutive `nopeel` on solid layers indicates detachment. |
| `peak_g`, `peak_deg` | Peak peel pull (g) and crank angle where it occurred | Compare against `cfg_pmin` and Dynamic Lift limit. |
| `sep_deg`, `stop_deg` | Release confirmation angle and final vat stop angle | `sep_deg - peak_deg` (*FEP Stretch*) rises sharply on soft/flexing overhangs or worn FEP. |
| `geom_deg`, `gate_deg` | Geometry-required angle and active minimum brake gate | Protects rear-hinge objects and active suction cups. |
| `reb_end` | Force rebound `%` from peak | Typically `40–95%` on crisp FEP release; drops on soft flexing flaps. |
| `cfg_pmin` | Active `peak_min` for this layer (with buoyancy offset) | Higher at low Z while submerged; returns to `0.27 × PLATE` above resin. |
| `start_ds` | Start speed (`deg/s`) chosen by Dynamic Lift | Caps to `≤ 20 deg/s` during confirmed suction cups or Auto-Slow. |
| `cm2`, `max_isl_cm2`, `isl_cnt` | Total area, largest connected island, and island count | Separates support forests (`max_isl < 0.5 cm²`) from solid monoliths. |
| `max_cav_cm2`, `cav_cnt`, `suction` | Closed cavities (`cm²`), count, and suction state (`0` none, `1` vented, `2` suction cup) | `1` = safe vented hollow part; `2` = confirmed vacuum suction cup. |
| `squish_g` | Peak hydraulic squeeze force on plate return (g) | Tracks real attached surface area and spikes on suction cups or cold resin. |
| `det_st` | Failed Print Guard state (`0` OK, `1` Alert, `2` Auto-Paused, `3` Ignored) | Pinpoints the exact warning and Auto-Pause layer. |
