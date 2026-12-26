# Pro-Grade CFW Feature Roadmap & Action Plan

**Baseline:** CFW `V1.5.3` (Saturn 4 Ultra 16K/12K & Mars 5 Ultra, Rev A & Rev B)  
**Benchmark Printers:** Concepts 3D Athena II, HeyGears UltraCraft Reflex (RS / Turbo), Formlabs Form Studio 1, Open Resin Alliance (LUMEN)  
**Polish version:** [`plan_pro_features_PL.md`](plan_pro_features_PL.md)

---

## Context & Available Hardware Foundations

CFW `V1.5.3` already provides closed-loop **Dynamic Wait**, **Dynamic Lift** + **Auto-Slow**, **Dynamic Tilt Move** (with buoyancy compensation, Geometry Gate & Snap-off), **Z Single Rise**, real-time RLE **Elephant Foot Compensation (EFC)** & **XY Shrinkage**, **Guided 7-Step Bed Leveling**, **Telemetry Studio** (with 4K PNG export), and a frosted-glass Desktop & Mobile WebGUI. Every feature in this plan runs **100% locally** on the existing printer hardware without extra sensors or vendor cloud, reusing data already captured by `libsgtap.so`:

* **Strain gauge:** 40 Hz CS1237 (12K / Mars 5 Ultra) and 5 Hz / IRQ-safe **40 Hz** live-switchable UART (`gauge_mode.sh`, 16K).
* **Live LCD SPI RLE stream (`sglayer.c`, `sgefc.c`, `sgmx.c`):** exact per-layer lit area (`cm²`), native chord width (`w_chord_mm`), monolith factor (`mono`), bounding box (`ymin`/`ymax`), `640×360` live preview, and real-time RLE rewriting.
* **Actuator & optical hooks:** tilt & Z steppers, UV PWM (`hw_id=0` SoC on Rev A, `hw_id=4` FPGA on Rev B), vat heater (16K), smart UV fan (25 kHz).
* **Camera & Web stack:** `sgcam` (RTSP → fMP4 + layer-synced H.264 timelapse), `sgwebd.tcl` (HTTP API on `:8080`), modular WebGUI (`mods/src/www/`), and persistent eMMC storage (`/media/mmcblk0p2/sglog/`).

---

## Phase 1 — Failure Detection & Screen Protection *(Priority: P0)*
*Inspired by: Concepts 3D Athena II (load-cell detachment & anomaly detection) & HeyGears Reflex (force monitoring & residue check)*

- [x] **1.1 Print Detachment / Zero-Peel Alert (`sgvat.c`, `sgweb.c`, `13_telemetry.js`, WebGUI)** *(Implemented — 4-rule detector, `#detachdlg` popup, telemetry highlight, manual Pause & persisted `VATGUARD` toggle; opt-in auto-pause & webhooks pending)*
  - **Logic:** Track layers where lit area `cm² >= threshold` (e.g. `2.0–3.0 cm²`). If for `N` consecutive layers (e.g. `4–6`) `peak_g` drops to buoyancy-only baseline (no clear peel peak / `Sep°` missing), flag a **Detachment Alert**.
  - **Actions:** Banner/alert in WebGUI, optional webhook notification (see 2.2), and opt-in **Auto-Pause** to save resin and protect the LCD.
- [ ] **1.2 Suction Cup & Delamination Anomaly Guard (`sgpeel.c`, `sglayer.c`)** *(Partial — Telemetry Studio plots `g/cm²` Peel Stress & `1.5×` anomaly pills; automatic C-side slow-tilt guard pending)*
  - **Logic:** Track rolling `peak_g / cm²` (force density). If a layer spikes abnormally (e.g. `> 2×` rolling median on comparable area), log a suction/delamination warning and optionally force 1–2 conservative slow tilt cycles on the following layers.
- [x] **1.3 Pre-Print Vat Debris / Residue Check (`sgvat.c`, `sgweb.c`, `sgwebd.tcl`, WebGUI)** *(Implemented — 3-tier print-start Vat Debris Guard with rolling last-5 `LEVELS.csv` median `Z_base` + manual 20 Hz `Run Test` probe & `#vatdlg` popup)*
  - **Logic:** Manual *"Check Vat for Debris"* action and pre-print hook: slow Z descent near `Z = 0` with high-sensitivity strain-gauge sampling, comparing resistance against the stored baseline to catch cured debris before crushing the LCD.

---

## Phase 2 — Smart ETA, Print History & Notifications *(Priority: P0–P1)*
*Inspired by: Formlabs Form Studio 1 (PreForm / Dashboard / Form Mobile) & HeyGears Blueprint GO*

- [ ] **2.1 Smart ETA & Saved-Time Counter (`sglog.c`, `sgweb.c`, `mods/src/www/`)**
  - **Logic:** Stock `chitu` ETA assumes fixed layer durations and drifts heavily with Dynamic Wait + Dynamic Tilt + Z Single Rise. Compute a rolling-window real ETA from the last `N` layers, display wall-clock finish time (e.g. `Ends 23:42`), and show cumulative **time saved vs. stock**.
- [ ] **2.2 Local Notifications & Webhooks (`sgwebd.tcl`, WebGUI System tab)**
  - **Logic:** Opt-in HTTP webhook / push sender supporting **ntfy**, **Telegram**, **Discord**, and generic JSON POST (or local **Home Assistant** webhook) — 100% user-configured, zero vendor cloud.
  - **Events:** Print started, print finished, paused, Detachment Alert, suction/anomaly alert, and optional milestone layer + camera snapshot from `sgcam`.
- [ ] **2.3 Print History & Post-Mortem Cards (`sglog.c`, `sgwebd.tcl`, WebGUI)** *(Partial — Print job history lists CSV/timelapse logs and launches Telemetry Studio with 4K PNG report export; `history.jsonl` summaries, `ml` resin estimate & saved-time cards pending)*
  - **Logic:** Write a compact JSON summary at the end of every print to `/media/mmcblk0p2/sglog/history.jsonl` (filename, duration, saved time, estimated resin volume `∑ cm² × layer_h` in `ml`, max `peak_g`, average `Sep°`, status `OK / Aborted / Alert`, link to `peel_log.csv`).
  - **UI:** History table/modal in WebGUI to compare runs across resins and inspect past `Per Layer` trends.
- [ ] **2.4 Progressive Web App (PWA) Support (`mods/src/www/`)** *(Partial — Mobile Cockpit, dedicated Camera tab & 1-screen mobile views implemented in `V1.5.3`; `manifest.json` & installable home-screen icons pending)*
  - **Logic:** Add `manifest.json`, app icons, and mobile standalone meta tags so users can pin the local dashboard to iOS/Android home screens as a native-feeling companion app over LAN/VPN.

---

## Phase 3 — Resin Viscosity, FEP Health & Consumables *(Priority: P1)*
*Inspired by: Concepts 3D Athena II (squish & viscosity analytics) & Formlabs Dashboard (consumables tracking)*

- [ ] **3.1 Live Resin Viscosity / Squish Index (`sgwait.c`, `sgweb.c`, WebGUI)**
  - **Logic:** Measure force-relaxation decay time during the Dynamic Wait squish phase (e.g. time from 80% to 20% of peak squeeze force, normalized by `cm²`).
  - **UX:** Surface a live *"Resin Viscosity / Flow"* indicator (e.g. `Thin / Normal / Thick–Cold`) — especially valuable on heater-less 12K / Mars 5 Ultra; on 16K, can suggest raising vat pre-heat temperature.
- [ ] **3.2 Smart FEP Health Tracker (`sgpeel.c`, `sglog.c`, `sgwebd.tcl`, WebGUI)**
  - **Logic:** Replace naive layer-count reminders with real physics: accumulate **total cured surface area (`m²`)** and track the long-term trend of **`Sep°` (release angle)** and **`peak_g / cm²`** for mid-size layers. As FEP stretches/wears, `Sep°` rises steadily.
  - **UI:** Dedicated *FEP / Vat Health* badge & counter with a *"Reset after FEP change"* button.
- [ ] **3.3 Consumables & Maintenance Tracker (`sglog.c`, `sgwebd.tcl`, WebGUI)**
  - **Logic:** Persist true **UV LED / LCD exposure hours** (actual UV-on seconds, not uptime), total Z travel (`m`), total tilt cycles, and a simple resin-in-vat volume estimator (`ml` remaining based on `∑ cm² × layer_h`).

---

## Phase 4 — Geometry-Aware Kinematics, Optical & Calibration Engine *(Priority: P1–P2)*
*Inspired by: HeyGears Dynamic Motion Algorithm 3.0 & Concepts 3D Athena II Smart Kinematics*

- [x] **4.1 Auto-Slow Transition Layers on `Δcm²` Jumps (`sglayer.c`, `sgdl.c`, `sgtilt.c`, `sgpeel.c`)** *(Implemented)*
  - **Logic:** Detect sharp layer-to-layer area jumps (e.g. transition from supports to a wide flat model base) and surgically slow only peel start (`start_ds`) + Geometry Gate guard for up to 3 layers with `< 55%` strain-gauge early-exit — no manual ranges in *Slow Layers*.
- [x] **4.2 Island Count / Monolith Factor in `sglayer.c` (`sglayer.c`, `sgdl.c`, `sgpeel.c`, `sgwait.c`)** *(Implemented)*
  - **Logic:** Differentiate `20 cm²` made of 200 tiny support tips from a single solid `20 cm²` disc via native-resolution area-weighted chord width (`w_chord_mm`) & monolith factor (`mono` 0..1) during RLE decode (plus sharper `640×360` preview). Fed into Dynamic Lift (`eff_cm2`), Dynamic Tilt (`sp_geom_angle` + `0.75×` support `vfast_gate`), Dynamic Wait (`min_wait` floor cap on supports), `peel_log.csv`, and WebGUI `Area` pill.
- [x] **4.3 Per-Resin UV Power (`%` PWM) in Resin Profiles (`sgexpo.c`, `sgwebd.tcl`, WebGUI)** *(Implemented)*
  - **Logic:** Expose `UV (%)` (`30–100%`) inside *Resin Profiles* (supported on both Rev A SoC PWM0 and Rev B FPGA PWM0 via safe `SG_DSP_PWM` lowering) — e.g. `70–80%` for clear/high-detail resins to reduce light bleed, `100%` for fast/pigmented resins.
- [x] **4.4 Live RLE Elephant Foot Compensation (EFC) & Per-Resin XY Shrinkage (`sgefc.c`, `sgefcalg.h`, `sgxyalg.h`, WebGUI)** *(Implemented)*
  - **Logic:** True 2-Stage Core+Edge EFC, 1-Stage Erosion, Edge Dimming, 6-zone EFC calibration, and independent per-resin `95–105%` X/Y dimensional scaling directly on the live SPI RLE layer stream — zero desktop re-slicing.
- [x] **4.5 Z Single Rise & Guided 7-Step Bed Leveling (`sgzmon.c`, `sglevel.c`, `14_leveling.js`)** *(Implemented)*
  - **Logic:** Replace stock two-stage `0.05 mm/s` Z step with one smooth continuous lift during vat return (`0.05–5.0 mm/s`), plus low-force 4-corner strain-gauge leveling wizard with Klipper `HH:MM` screw-turn guides.

---

## Phase 5 — Built-in Calibration Studio & Quality-of-Life *(Priority: P2)*
*Inspired by: Concepts 3D Athena II (1-click 6-tile exposure calibration) & Formlabs Form Studio 1*

- [x] **5.1 Slicer-Free Multi-Exposure Calibration Generator (`12_calibration.js`, `sgmx.c`, `sgefc.c`)** *(Implemented — browser STL slicer & `.goo` tiler for 1/2/3/4/6/8 zones with raised 3D nameplate tabs + 6-zone EFC cubes, self-arming `CFWMX`/`CFWEFC` headers on reprint & 1-click Generate, Upload & Print)*
  - **Logic:** Pick resin, layer height, and exposure range directly in WebGUI; generate a native-resolution `.goo` calibration plate client-side in JS, upload to the printer, and auto-configure `sgmx` zones in one click.
- [ ] **5.2 Smart Vat Clean from WebGUI (`sgdisp.c`, `sgheat.c`, `sgwebd.tcl`, WebGUI)** *(Partial — Spot Vat Clean `lcdclean` with selectable zones & 5–30 s @ 100% UV is implemented; automatic Z-lowering "Embed Support Tab" assist pending)*
  - **Logic:** Configurable exposure duration (`10–30 s`) plus an optional *"Embed Support Tab"* assist routine (lower Z to a safe height before curing so a scrap support freezes into the cured sheet for effortless peeling).
- [x] **5.3 Layer-Synced Auto-Timelapse (`sgcam.c`, `sgwait.c`, `09_files_hist.js`, WebGUI)** *(Implemented — `tlsw` per-layer H.264 capture above `Z = 40 mm` with 2 GB quota & download from Print job history; in-browser playback pending)*
  - **Logic:** Trigger a frame capture per layer right after tilt completion when the plate is clear, stored with a strict eMMC quota cap and downloadable from WebGUI.
- [ ] **5.4 Post-Print Warm Drain / Drip Routine (`sgheat.c`, `sgwebd.tcl`, WebGUI)**
  - **Logic:** Optional post-print hold with the build plate positioned just above the vat (and vat heater kept warm for `10–15 min` on 16K) so low-viscosity resin drains back cleanly before wash & cure.
- [ ] **5.5 Pre-Flight `.goo` / `.ctb` / `.lumen` Check in WebGUI (`mods/src/www/`)**
  - **Logic:** Client-side header check before starting a print: warn if the file's layer thickness or resolution mismatches the active *Resin Profile* / LCD, display estimated resin volume (`ml`), and flag missing/disabled safety features.

---

## Phase 6 — Open Print Formats & Ecosystem *(Priority: P2)*
*Inspired by: Open Resin Alliance (`LUMEN v1.0`, DragonFruit slicer)*

- [ ] **6.1 LUMEN (`v1.0`) Print Format Support (`sglumen`, `sglumen_rt.c`, `sgspi.c`, `sgcam.c`, `sgwebd.tcl`, WebGUI)** — *Detailed implementation plan: [`plan_lumen_format.md`](plan_lumen_format.md)*
  - **Logic:** Hybrid `CFWLUM` proxy `.lumen.goo` + out-of-process streaming `sglumen` decoder (`zstddeclib.c`, run-to-run REE → FPGA half-row RLE, background pre-decode of layer `N+1`) + SPI injection upstream of `sglayer.c` / `sgmx.c` / `sgefc.c`.
  - **Capabilities:** Much smaller zstd + `ZDIC` print files over Wi-Fi/eMMC, headless USB auto-discovery (no browser needed), full `LROV` per-layer overrides, crisp `PREV` PNG previews, `CRC-32C` / `LHAS` integrity checks, and one-click `PROF` → CFW Resin Profile import.

---

## Recommended Next Milestones

1. **Milestone A — Safety & Alerts:** `2.2` Local Webhooks (ntfy / Telegram / Discord / Home Assistant) + `1.1` opt-in Auto-Pause + `1.2` C-side Suction/Delamination Guard.
2. **Milestone B — Telemetry & Companion UX:** `2.1` Smart ETA & Saved-Time Counter + `2.3` `history.jsonl` summaries & resin `ml` estimator + `2.4` PWA `manifest.json` & app icons.
3. **Milestone C — Pro Physics & Maintenance:** `3.1` Resin Viscosity / Squish Index + `3.2` Smart FEP Health (`Sep°` trend) + `3.3` UV/LCD hours & consumables tracker.
4. **Milestone D — Next-Gen Open Format:** `6.1` LUMEN `v1.0` format support ([`plan_lumen_format.md`](plan_lumen_format.md)) + `5.5` Pre-Flight file check.
