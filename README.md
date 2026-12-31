<div align="center">

<img src="docs/orbitos_logo.svg" width="80" height="80" alt="OrbitOS Logo" />

# OrbitOS
### Custom Firmware for Elegoo Saturn 4 Ultra (12K / 16K) & Mars 5 Ultra

**Closed-loop 40 Hz dynamic resin printing, real-time LCD/RLE processing, a built-in browser STL calibration slicer, and a frosted-glass local web dashboard (Desktop & Mobile) for Elegoo Saturn 4 Ultra & Mars 5 Ultra.**

<p>
  <a href="https://github.com/Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/releases/latest"><img src="https://img.shields.io/badge/Latest%20OrbitOS-v1.5.6-2563eb?style=flat-square" alt="Latest OrbitOS Release" /></a>
  <img src="https://img.shields.io/badge/Targets-6%20(16K%20%C2%B7%2012K%20%C2%B7%20M5U%20Rev%20A%2FB)-0f766e?style=flat-square" alt="6 Supported Targets" />
  <img src="https://img.shields.io/badge/Privacy-100%25%20Local%20LAN-334155?style=flat-square" alt="100% Local LAN" />
  <img src="https://img.shields.io/badge/License-OrbitOS_Non--Commercial_2.0-6366f1?style=flat-square" alt="OrbitOS Non-Commercial License 2.0" />
</p>

<p>
  <a href="https://github.com/Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/releases/download/cfw-builder/Saturn4Ultra-Mars5Ultra-CFW-Builder.exe"><img src="https://img.shields.io/badge/Download-Windows%20OrbitOS%20Builder%20(.exe)-22c55e?style=for-the-badge&logo=windows&logoColor=white" alt="Download Windows OrbitOS Builder (.exe)" /></a>
  <a href="https://github.com/Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/releases/latest"><img src="https://img.shields.io/badge/Wi--Fi%20OTA-Latest%20OrbitOS%20(.tar.gz)-2563eb?style=for-the-badge&logo=github&logoColor=white" alt="Latest OrbitOS Wi-Fi OTA (.tar.gz)" /></a>
  <a href="https://patrykvel.github.io/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/manual.html" target="_blank"><img src="https://img.shields.io/badge/User%20Manual-Step--by--Step%20Guide-0ea5e9?style=for-the-badge&logo=readthedocs&logoColor=white" alt="Complete User Manual" /></a>
  <a href="https://discord.gg/8kWVfcQmP5" target="_blank"><img src="https://img.shields.io/badge/Discord-Join%20Community-5865F2?style=for-the-badge&logo=discord&logoColor=white" alt="Join Discord Community" /></a>
</p>

<p>
  <a href="https://www.buymeacoffee.com/patrykvel" target="_blank"><img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="Buy Me A Coffee" height="34" /></a>
</p>

<p>
  <a href="https://patrykvel.github.io/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/manual.html" target="_blank"><b>📖 User Manual</b></a> ·
  <a href="https://patrykvel.github.io/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/" target="_blank">🌐 Project Website</a> ·
  <a href="#at-a-glance">At a Glance</a> ·
  <a href="#modules">Explore Modules</a> ·
  <a href="#install">Install &amp; Update</a> ·
  <a href="#supported-printers">Supported Printers</a> ·
  <a href="#faq">FAQ</a> ·
  <a href="#safety">Safety</a>
</p>

<br />

<img src="docs/screenshots/overview.png" alt="Frosted-Glass WebGUI Overview — Live Printing, Real-Time 40 Hz Force Chart & Dynamic Modes" width="100%" />

*Frosted-glass local WebGUI (`http://<printer-ip>/`) — floating sidebar, live 40 Hz force chart, `640×360` real-time layer preview, and instant dynamic mode controls.*

</div>

---

<a id="at-a-glance"></a>
## ⚡ Stock Firmware vs. CFW at a Glance

Stock firmware runs blind, fixed wait timers and full `140°` tilt strokes on every layer regardless of what is actually on the build plate. This CFW uses your printer's **built-in force sensor (strain gauge)** and **live LCD RLE layer stream** to adapt wait times, peel kinematics, exposure, and dimensional accuracy in real time — **100% locally on your Wi-Fi/LAN, with Elegoo Cloud & forced OTA blocked by default**.

| Area | Stock Elegoo Firmware | Custom Firmware |
|---|---|---|
| **Wait Before Cure** | Blind fixed timer per slicer profile | **Dynamic Wait** — fires UV the exact moment squeeze-out settles (down to `0.6 s`) |
| **Tilt Peel & Speed** | Fixed speed & full `140°` stroke on every layer | **Dynamic Lift + Auto-Slow + Dynamic Tilt** — adapts speed to suction & reverses early (`≥ 45°`) |
| **Z-Axis Step** | Two slow `0.05 mm/s` Z moves per layer (~3–4 s wasted) | **Z Single Rise** — one smooth continuous lift during vat return (`0.05–5.0 mm/s`) |
| **Elephant's Foot & XY Shrinkage** | Baked statically in desktop slicer (erodes fine details) | **Live RLE Engine** — true 2-stage Core → Edge EFC & per-resin `95–105%` XY scaling, zero re-slicing |
| **Exposure Calibration** | Slice, duplicate & label plates manually on PC | **Browser STL Slicer** — 1–8 zones, native resolution & raised **3D nameplate tabs** |
| **Bed Leveling** | Manual feeler/paper guesswork | **Guided Bed Leveling** — low-force 7-step probe with **Klipper `HH:MM`** screw turns |
| **16K Force Sensor** | Throttled `5 Hz` sampling | **IRQ-safe `40 Hz` mode** (live `5 Hz ↔ 40 Hz` switch in WebGUI) |
| **Dashboard & Mobile** | Basic touchscreen + cloud app | **Frosted-Glass WebGUI** (6 themes, 4K scaling) + **Mobile Cockpit** & **Camera** tab |
| **Telemetry & Analysis** | None | **Telemetry Studio** — 40 Hz min/max envelope, anomaly pills, **4K PNG** & CSV/ZIP export |
| **Safety & Privacy** | Cloud telemetry, forced OTA, settings reset bug | **100% Local** (+ live Cloud toggle), **Vat Debris Guard**, Settings/Wi-Fi backup guard, **1-click OTA** |

---

<a id="modules"></a>
## 🧩 Explore Every Module

Every feature can be toggled independently — even **mid-print** (changes queue and apply cleanly between layers). **Click any module below to preview its live UI screenshot and key capabilities.**

<details open>
<summary><b>📊 Telemetry Studio &amp; 4K UHD PNG Export</b> — <i>Synchronized 40 Hz dual-chart inspector, Algorithm Inspector &amp; themed 4K reports</i></summary>

<br />

<table>
  <tr>
    <td width="50%" valign="top">
      <img src="docs/screenshots/telemetry_studio.png" alt="Telemetry Studio — Synchronized 40 Hz Dual-Chart Inspector" width="100%" /><br />
      <i>Live &amp; post-print Telemetry Studio with gradient stage bands, glow curves, brush minimap &amp; Algorithm Inspector.</i>
    </td>
    <td width="50%" valign="top">
      <img src="docs/screenshots/telemetry_4k_export.png" alt="1-Click 4K UHD PNG Telemetry Export" width="100%" /><br />
      <i>1-click 3840 px 4K PNG export — automatically styled to your active frosted-glass theme with KPI tiles &amp; Time Split bar.</i>
    </td>
  </tr>
</table>

* **Live & Post-Print Replay:** Streams from layer 1 during active prints, replays any archived job from `sglog/` (automatic per-job `.peel.csv` archival), or opens local `.csv` + `.peel.csv` files via drag-and-drop.
* **True 40 Hz Min/Max Force Envelope:** No short suction spike is ever averaged away — plots force envelope alongside solid area (`cm²`), islands, peel chord, Dynamic Wait, cycle/cure time, release/return speeds, Dynamic Tilt angles, Dynamic Lift factor, Auto-Slow start speed, vat temp (16K), and CPU load.
* **Fast Diagnostics:** Drag-to-zoom across both charts, overview brush minimap, 5 instant view presets (`Overview`, `Peel & Force`, `Wait & Settle`, `Speeds & Tilt`, `Geometry`), automatic **anomaly jump pills** (Top-3 peaks, Max Wait, No-Peel, Slowed), per-layer **Algorithm Inspector**, mobile chart fullscreen, **1-click 4K PNG**, and **CSV/ZIP export**.

</details>

<details>
<summary><b>Full Auto Tilt Control</b> — <i>When to use Delicate, Balanced or Fast, and how Manual presets differ</i></summary>

<p align="center">
  <img src="docs/screenshots/full_auto.png" width="360" alt="Full Auto on Fast with the live Dynamic Wait, Tilt Speed, Dynamic Lift and Dynamic Tilt settings" />
</p>

**Start with Full Auto → Balanced.** OrbitOS uses layer geometry and force readings to adjust Dynamic Wait, Tilt Speed, Dynamic Lift and Dynamic Tilt together on every layer. Even on Fast, it can slow down where thin supports meet a solid floor.

| Full Auto preset | Default stress setting | Best for |
|---|---|---|
| Delicate | 260 g/cm² | Thin supports and brittle resin |
| Balanced | 400 g/cm² | Everyday prints and new resins |
| Fast | 540 g/cm² | Sturdy models with reliable supports |

**Manual → Load Fast** copies starting values into all four tabs once, replacing your Manual settings after confirmation. Use it to tune individual values. Switching Full Auto off restores your saved Manual settings.

The screenshot shows a **2210 g** limit for one layer. Full Auto caps the calculated limit at **8000 g** on both Saturn 4 Ultra models and **5000 g** on Mars 5 Ultra. [See how the limit is calculated in the user manual](https://patrykvel.github.io/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/manual.html#full-auto).

</details>

<details>
<summary><b>⚡ Dynamic Wait</b> — <i>Real-time squeeze-out detection down to 0.6 s + no-UV Dry-Run Tester</i></summary>

<br />

<img src="docs/screenshots/mod_dynamic_wait.png" alt="Dynamic Wait — Real-Time Squeeze-Out Detection & Per-Layer Settling Bars" width="100%" />

* **Adaptive Squeeze-Out Settling:** Watches the downward squeeze-out force after retraction and triggers UV exposure the exact moment resin stops flowing within your gram stability window (down to `0.6 s`).
* **Bottom & Transition Layer Control:** Separate settling rules for heavy early/bottom layers and transition heights so you eliminate blooming, rough walls, and elephant's foot while saving hours on light support layers.
* **Wait Times Dry-Run Tester:** Built-in no-UV test tool that measures your resin's real settling time across layers and saves logs to `sglog/waittest`.

</details>

<details>
<summary><b>🔄 Dynamic Tilt, Dynamic Lift &amp; Z Single Rise</b> — <i>Closed-loop peel speed, Auto-Slow, adaptive 45°–140° reversal &amp; Quiet Tilt</i></summary>

<br />

<img src="docs/screenshots/mod_dynamic_tilt.png" alt="Print Tuning — Dynamic Tilt, Dynamic Lift & Custom 2-Stage Kinematics" width="100%" />

* **Dynamic Lift + Auto-Slow on Area Jump:** Automatically ramps peel speed up on easy layers and slows smoothly whenever suction approaches your **Max Peel Force (`g`)** ceiling (Normal & Fast modes). Reads the upcoming layer geometry and pre-slows before sudden cross-section jumps (e.g. supports → solid floor) even spike force.
* **Dynamic Tilt (Adaptive Angle):** Detects exact separation from the PFA/FEP film (`Sep°`) and reverses early (down to `45°` vs. stock `140°`) using live buoyancy compensation, a multi-island **Geometry Gate** across the full plate, and optional **Snap-Off Finish** for tiny micro-supports.
* **Z Single Rise:** Merges stock firmware's two ultra-slow `0.05 mm/s` Z steps per layer into **one smooth continuous Z lift during vat return** (`0.05–5.0 mm/s`, default `1.0 mm/s`), removing ~3–4 s of wasted pauses per layer.
* **Custom 2-Stage Tilt, Slow Layers & Quiet Tilt:** Full manual Stage 1 / Stage 2 speed (`10–144 °/s`) and angle curves, per-job **Slow Layer** ranges (with optional beep), and opt-in **Quiet Tilt** (`~31 kHz` silent stepper drive).

</details>

<details>
<summary><b>🦶 True 2-Stage Elephant's Foot Compensation (Live RLE)</b> — <i>Inside-out Core → Edge curing without re-slicing + 6-Zone EFC test</i></summary>

<br />

<img src="docs/screenshots/mod_efc.png" alt="Elephant Foot Compensation — True 2-Stage Core to Edge Exposure & 6-Zone Calibration" width="100%" />

* **Better Than Any Desktop Slicer:** Slicers can only bake one static image per layer (eroding contours weakens adhesion and kills thin details; dimming suffers from nonlinear LCD gamma). Because this CFW operates live on the printer's **compressed LCD RLE stream**, it splits bottom and transition layers into **two time-separated exposures**:
  1. **Stage 1 (Core Curing):** Exposes only the inner core first so the part anchors firmly from the inside out while squeezed resin escapes outward freely instead of trapping behind a cured rim.
  2. **Stage 2 (Edge Curing):** Restores the full contour and cures just the outer perimeter for your normal layer time — zero bottom flare, full adhesion, razor-sharp details.
* **No Re-Slicing + Multiple Modes:** Works live on any `.goo`/`.ctb` with exposure-matched transition tapering. Also offers **1-Stage Erosion**, **1-Stage Edge Dimming**, and a **6-Zone EFC Calibration** generator that prints 6 labeled inset widths (`µm`) in one run.

</details>

<details>
<summary><b>📐 Per-Resin XY Shrinkage Compensation &amp; Resin Profiles</b> — <i>Live 95–105% RLE scaling, UV Power %, Manual Exposure &amp; &gt;2 GB files</i></summary>

<br />

<img src="docs/screenshots/mod_resins_xy.png" alt="Files & Resins — Resin Profiles with UV %, XY Shrinkage & Live Manual Exposure" width="100%" />

* **Live Per-Resin XY Shrinkage Compensation:** Independent X and Y scaling (`95.00%–105.00%`) directly in the compressed RLE stream around plate center with exact **Area Anti-Aliasing** (default, preserves AA gradients & sub-pixel edges) or **Nearest** mode, plus automatic edge-clipping detection — zero re-slicing needed.
* **Reusable Resin Profiles:** Store per-resin, per-layer-height (`µm`) presets covering bottom/normal exposure, wait limits, **UV Power (`30–100%`)**, EFC, and XY Shrinkage. Automatically warns if a `.goo` file's embedded resin profile differs from your active profile.
* **Live Manual Exposure & Large Uploads:** Override bottom or normal exposure **live mid-print** without re-slicing, and upload huge **>2 GB** `.goo`/`.ctb` files (fixing the stock 2 GB cutoff).

</details>

<details>
<summary><b>🧪 Exposure Calibration Studio (Browser STL Slicer)</b> — <i>1–8 exposure zones, native pixel slicing &amp; self-labelling 3D nameplates</i></summary>

<br />

<table>
  <tr>
    <td width="55%" valign="top">
      <img src="docs/screenshots/calibration_studio.png" alt="Exposure Calibration Studio — Browser STL Slicer & 3D Nameplate Preview" width="100%" /><br />
      <i>In-browser STL/GOO/CTB slicer with 1–8 exposure zones &amp; live plate/nameplate preview.</i>
    </td>
    <td width="45%" valign="top">
      <img src="docs/img/calibration_print_result.jpg" alt="Real printed STL sliced directly in the browser with auto-generated 3D nameplate tab" width="100%" /><br />
      <i>Real print sliced directly in the browser (no desktop slicer), with fused 3D nameplate (<code>#1 1.85s · 35um · UV100%</code>).</i>
    </td>
  </tr>
</table>

* **Drop Any `.stl`, `.goo` or `.ctb` Directly in Your Browser:** Slices 3D models at native pixel resolution (`15120×6230` on 16K, `11520×5120` on 12K, `8520×4320` on Mars 5 Ultra) at any layer height (`25 µm`, `35 µm`, `50 µm`, etc.) and pulls defaults straight from your active Resin Profile.
* **1–8 Independent Exposure Zones:** Automatically tiled with safety margins and stepped by `ΔT` (every tile individually editable). Calibration `.goo` files auto-arm automatically if reprinted later.
* **Self-Labelling 3D Nameplate Tabs:** Fuses raised 3D text onto every piece showing tile number, exposure time, layer height, and UV power (`#1 1.85s · 35um · UV100%`) — wash and cure all pieces in one basket without ever mixing them up.
* **Zone Tools:** **Spot Vat Clean** only the zones you used instead of wasting a full vat sheet, or run the **6-Zone LCD Screen Test** without resin.

</details>

<details>
<summary><b>🧭 Guided Bed Leveling (Klipper <code>HH:MM</code> Clock Turns)</b> — <i>Low-force 7-Step Puck Wizard + Low-Force 4-Paper Check</i></summary>

<br />

<table>
  <tr>
    <td width="50%" valign="top">
      <img src="docs/screenshots/bed_leveling.png" alt="Guided Bed Leveling — Step 1 Prepare & Domed Puck Generator" width="100%" /><br />
      <i>Step 1 · Prepare — Built-in domed puck generator, Z-axis helpers &amp; illustrated setup guide.</i>
    </td>
    <td width="50%" valign="top">
      <img src="docs/screenshots/bed_leveling_adjust.png" alt="Guided Bed Leveling — Step 7 Adjust with Klipper HH:MM Clock Turns" width="100%" /><br />
      <i>Step 7 · Adjust — Exact per-corner Allen screw angles &amp; Klipper <code>HH:MM</code> clock-face turns.</i>
    </td>
  </tr>
</table>

* **7-Step Puck Wizard (`sglevel`):** Probes the center and all 4 corners at low force (`100–600 g`, below leveling-spring preload) using a 2 Hz no-UV LCD target blink guide so you know exactly where to place the puck.
* **Klipper `HH:MM` Clock-Face Turn Guide:** Converts measured corner deltas directly into intuitive **clock-face screw turns (`HH:MM`)** with a multi-turn spiral indicator — no math, no trial and error.
* **Low-Force 4-Paper Check:** Gently lowers the plate onto 4 corner paper strips and stops immediately at first contact without compressing the leveling springs, with safe micro-jogging (`±0.10 mm` @ `0.20 mm/s`).

</details>

<details>
<summary><b>⚖️ Force Sensor Calibration Wizard</b> — <i>5-step sensitivity &amp; plate-weight calibration, linear-fit plot &amp; boot-zero recovery</i></summary>

<br />

<img src="docs/screenshots/force_sensor.png" alt="Force Sensor Calibration Wizard & Live Linear-Fit Plot" width="100%" />

* **Guided 5-Step Calibration:** Measures empty arm, dry build-plate weight (setting your exact peel-detection floor), and 3 known weights in ~2 minutes to fit your sensor's true slope (`raw/g`) so Dynamic Wait, Dynamic Lift, and Dynamic Tilt limits match your printer.
* **Live Linear-Fit Verification Plot:** Visualizes all 3 calibration points and checks linearity before saving.
* **Boot-Zero Corruption Auto-Recovery:** Automatically detects and recalibrates a corrupted boot strain-gauge zero offset before it can ruin a print.

</details>

<details>
<summary><b>📱 Mobile Cockpit &amp; Dedicated Live Camera Tab</b> — <i>Compact phone UI, Landscape Cockpit, native fullscreen &amp; iOS Safari streaming</i></summary>

<br />

<div align="center">
<table>
  <tr>
    <td align="center" valign="top" width="50%">
      <img src="docs/screenshots/mobile_cockpit.png" alt="Mobile Cockpit — Compact Overview, Inline Layer Preview & Live Force" width="290" /><br />
      <i><b>Mobile Cockpit</b> — Single-row status header, inline Print Preview, compact Live Force &amp; 2-col Quick Features.</i>
    </td>
    <td align="center" valign="top" width="50%">
      <img src="docs/screenshots/mobile_library.png" alt="Mobile Library — Print Files, Job History, Resin Profiles & Manual Exposure" width="290" /><br />
      <i><b>Mobile Library</b> — 1-row Files · History · Resins · Exposure hub, print thumbnails &amp; live floating job status pill.</i>
    </td>
  </tr>
</table>
</div>

* **Purpose-Built Mobile Layout (`mob-compact`):** Single-row header with tappable status dots, Status card with inline Print Preview & single-line `CPU / RAM / Disk` pills, 1-row sub-tab hubs (`Library` dock tab), 1-screen Bed Leveling & Force Sensor wizards, top-chart Telemetry fullscreen, and a **2-col Landscape Cockpit**.
* **Dedicated Mobile Camera Tab:** Zero CPU overhead when closed, smooth on-demand live stream when opened, native video fullscreen button, and full **iOS Safari (`ManagedMediaSource`)** compatibility.

</details>

<details>
<summary><b>🛡️ Vat Debris Guard, Smart Heating, Resin Mixing &amp; 25 kHz Silent UV Fan</b> — <i>LCD protection, 16K thermostat &amp; whisper-quiet cooling</i></summary>

<br />

<div align="center">
  <img src="docs/screenshots/mod_vat_guard.png" alt="Vat Debris Guard & Gentle Vat Debris Test Dialog" width="420" />
</div>

* **Vat Debris Guard & Detachment Alert:** Auto-learns your clean `Z` baseline from recent prints and halts Z immediately if cured debris triggers abnormal force at print start (safely skipping the 16K pre-print HEAT phase), plus persistent **Failed Print / Detachment alerts**.
* **Manual Vat Debris Test:** Gentle `0.6 mm/s` probe stopping immediately at `~900 g` (5–8× softer than stock leveling) with live force curve logging.
* **Automated Resin Mixing (All 6 Targets):** Pre-print Z-axis resin stirring with a slow obstacle-safe first stroke so cold viscous resin won't trip foreign-matter protection.
* **Smart Vat Heating (16K) & 25 kHz Ultrasonic UV Fan:** Thermostat-controlled pre-heating up to `50 °C`, in-print temperature hold, and *Wait & Heat* on **Saturn 4 Ultra 16K**; custom `20–100%` UV fan speed with automatic spin-up kickstart, post-print shutoff, and **25 kHz ultrasonic PWM** on 12K / Mars 5 Ultra to completely eliminate the stock 200 Hz fan whine.

</details>

<details>
<summary><b>🎨 System — 6 Frosted-Glass Themes, 16K 40 Hz Gauge, Flex Plate, Privacy &amp; 1-Click OTA</b> — <i>Dark/Light themes, Profiles v2, live Cloud toggle &amp; redacted diagnostics</i></summary>

<br />

<table>
  <tr>
    <td width="50%" valign="top">
      <img src="docs/screenshots/system_themes.png" alt="System — 6 Frosted-Glass Themes, Configuration Profiles v2, Flex Plate & 40 Hz Gauge" width="100%" /><br />
      <i>6 frosted-glass themes (3 Dark + 3 Light + Auto), Configuration Profiles v2, Flex Plate (+3.0 mm) &amp; Force Sensor Telemetry.</i>
    </td>
    <td width="50%" valign="top">
      <img src="docs/img/ota_update.png" alt="1-Click WebGUI OTA Auto-Update" width="100%" /><br />
      <i>1-click WebGUI OTA Auto-Update — browser checks GitHub while the printer stays 100% offline.</i>
    </td>
  </tr>
</table>

* **6 Frosted-Glass Themes (+ `Auto (System)`) & 4K Scaling:** Floating frosted-glass desktop sidebar, unified glass tiles, HiDPI/2K/4K scaling, hover tooltips on every setting, and drag-and-drop cards:
  * **Dark:** `Midnight Glass` · `Carbon Amber` · `Space Graphite`
  * **Light:** `Silver Frost` · `Titanium Mist` · `Sandstone Glass`
* **16K 40 Hz Strain Gauge & Flex Plate (`+3.0 mm`):** Switch Saturn 4 Ultra 16K between `5 Hz ↔ 40 Hz` IRQ-safe raw **CS1237** mode live under *System → Diagnostics & Services* (with live poll rate & noise pill), and enable one-click **Flex Plate (`+3.0 mm`)** Z-offset & resin-volume compensation under *System → Printer & Firmware*.
* **Automatic Settings & Wi-Fi Corruption Guard:** Protects against the stock firmware bug where calibration, Z-zero, UI preferences, or Wi-Fi credentials randomly reset — validates checksums on every boot with rolling self-healing backups, plus **Configuration Profiles v2** and the stock low-resin pause/resume fix.
* **100% Local by Default + Live Elegoo Cloud Toggle:** Blocks Elegoo Cloud telemetry and forced OTA popups out of the box; flip **Elegoo Cloud** in *System → Diagnostics & Services* anytime **without rebooting** if you want to use the Elegoo Matrix app.
* **1-Click WebGUI OTA & Redacted Diagnostics:** Browser-side update checker with Cloudflare CORS proxy / GitHub Pages fallback, MD5-verified in-place installs that preserve passwords & profiles, automatic browser reload across all devices, `boot_id`-tracked `RESTART PRINTER` badge, and **1-click `/api/diag` bundles with automatic Wi-Fi & RTM secret redaction**.

</details>

---

<a id="install"></a>
## 🚀 Install & Update

### First-Time Install — Windows CFW Builder (USB)

Download **`Saturn4Ultra-Mars5Ultra-CFW-Builder.exe`** from the dedicated [**`cfw-builder` release**](https://github.com/Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/releases/tag/cfw-builder). On startup it automatically syncs the latest CFW releases, binary delta patches (`win_patches.zip`), and newly added printer definitions from GitHub *(with `V1.4.7` built in as an offline fallback — you never need to re-download the `.exe` when new CFW updates come out)*.

<div align="center">
  <img src="docs/screenshots/windows_builder.png" alt="Saturn 4 Ultra & Mars 5 Ultra CFW Builder (Windows)" width="82%" />
</div>

1. **Launch & Connect:** Run `Saturn4Ultra-Mars5Ultra-CFW-Builder.exe`, confirm `GitHub ✓` in the header, enter your printer's IP (or click **Auto-Discover LAN**), and click **Connect & Check** to detect your exact model, board revision (`Rev A` vs `Rev B`), and stock firmware.
2. **Download Stock & Build CFW:** Pulls and verifies your printer's own cached stock firmware (saving a backup copy on your PC) and builds a SHA-256/MD5-verified `ChituUpgrade.bin` in seconds. *(Offline builds are also supported via **Local Stock .bin…**.)*
3. **Copy to FAT32 USB & Verify MD5:** Insert a **FAT32** USB stick, select it, and click **Copy to USB & Verify MD5** — writes `ChituUpgrade.bin` and reads it back from the stick to guarantee an exact checksum match.
4. **Flash & Full Power Cycle:** Safely eject the USB stick, plug it into the printer to install, unplug the stick, and perform a **full physical power cycle** (rear power switch OFF, wait a few seconds, then ON).
5. **Open Dashboard:** Browse to `http://<printer-ip>/`. Public releases ship with the root account **locked** (no shared default password) — set your own password on first visit before unlocking controls, OTA, or telnet.

> [!IMPORTANT]
> **Saturn 4 Ultra 16K — 40 Hz Strain Gauge (Recommended):** On 16K printers, a **40 Hz Strain Gauge** option (and **Recover 5 Hz**) appears automatically in the builder. **40 Hz is recommended** for the best Dynamic Wait, Dynamic Lift, and Dynamic Tilt accuracy — and can also be switched `5 Hz ↔ 40 Hz` anytime live in the WebGUI under **System → Diagnostics & Services**.

### Updating Over Wi-Fi (Already on CFW)

Once CFW is installed, you never need a USB stick again:

* **1-Click WebGUI OTA *(V1.4.0+)*:** Open `http://<printer-ip>/`. Your browser checks GitHub automatically (even while the printer stays 100% offline) and shows a green **`Update vX.Y.Z`** pill in the header. Click **Download & Install** — verifies your target/revision and every file's MD5, keeps your password, calibration & profiles, and reloads all tabs automatically. If native components changed, perform a **full physical power cycle** when **`RESTART PRINTER`** appears.

<details>
<summary><b>Manual Wi-Fi Upload (.tar.gz)</b> — fallback for offline PCs or older CFW versions</summary>

<br />

1. Download **`cfw_update_<your_target>.tar.gz`** from the [**Latest GitHub Release**](https://github.com/Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/releases/latest).
2. Open `http://<printer-ip>/` → **System → Printer & Firmware → Upload…** and pick the `.tar.gz` bundle.
3. Confirm with your printer password and perform a **full physical power cycle** if prompted.

</details>

---

<a id="supported-printers"></a>
## 🖨️ Supported Printers & Firmware Revisions

All 6 targets share the full feature set (vat heating controls appear automatically on Saturn 4 Ultra 16K). Both the Windows Builder and WebGUI updater check hardware identity and block mismatched packages automatically. Hardware details: [`docs/printers/README.md`](docs/printers/README.md).

| Target Package | Printer & Board Revision | Required Stock FW | Status |
|---|---|---|---|
| `s4u16k_revA` | **Saturn 4 Ultra 16K (Rev A)** | `V1.5.9` | **Supported** *(built-in vat heater + 40 Hz gauge)* |
| `s4u16k_revB` | **Saturn 4 Ultra 16K (Rev B)** | `V1.5.7B` | **Supported** *(built-in vat heater + 40 Hz gauge)* |
| `s4u12k_revA` | **Saturn 4 Ultra 12K (Rev A)** | `V1.5.3` | **Supported** |
| `s4u12k_revB` | **Saturn 4 Ultra 12K (Rev B)** | `V1.5.4B` | **Supported** |
| `m5u_revA` | **Mars 5 Ultra 9K (Rev A)** | `V1.4.3` | **Supported** *(peel buoyancy floor live check pending)* |
| `m5u_revB` | **Mars 5 Ultra 9K (Rev B)** | `V1.5.1B` | **Supported** *(peel buoyancy floor live check pending)* |

> [!WARNING]
> **Never cross-flash between printer models or board revisions (`Rev A` vs `Rev B`)!**
> * **Saturn 4 Ultra 12K** and **Mars 5 Ultra** share similar mainboards, but differ in LCD resolution (`11520×5120` vs `8520×4320`) and Z travel (`220 mm` vs `165 mm`).
> * Across every model, **Rev A (`V1.x.x`)** and **Rev B (`V1.x.xB`)** use different UV lamp drivers — flashing the wrong revision leaves the UV lamp dark.

---

<a id="faq"></a>
## ❓ FAQ & Troubleshooting

<details>
<summary><b>False force-sensor / strain-gauge warning right after updating?</b></summary>

Perform a **full physical power cycle** (flip the rear power switch OFF, wait 5 seconds, turn ON). A soft reboot does not reset the strain-gauge MCU cleanly and triggers a false self-check error.

</details>

<details>
<summary><b>UV light stays dark / blank exposure after flashing?</b></summary>

This means a `Rev A` package was flashed on a `Rev B` board (or vice versa). Check your stock firmware suffix (`V1.x.x` = Rev A, `V1.x.xB` = Rev B) and install the matching target — or flash your saved stock `ChituUpgrade.bin` from USB.

</details>

<details>
<summary><b>Should I enable 40 Hz Strain Gauge on Saturn 4 Ultra 16K?</b></summary>

Yes — **40 Hz is recommended** for accurate Dynamic Wait, Dynamic Lift, Dynamic Tilt, and 40 Hz Telemetry charts. You can switch `5 Hz ↔ 40 Hz` anytime in **System → Diagnostics & Services** without re-flashing.

</details>

<details>
<summary><b>Can I still use the Elegoo Matrix mobile app?</b></summary>

Yes. Elegoo Cloud and forced OTA are blocked by default for privacy, and can be switched ON or OFF **live without rebooting** under **System → Diagnostics & Services → Elegoo Cloud**.

</details>

<details>
<summary><b>Windows Builder says no cached stock firmware was found on a brand-new printer?</b></summary>

Run the official Wi-Fi OTA update once from the touchscreen so Elegoo's stock image is cached on the printer, or choose **Local Stock .bin…** in the builder with the exact official file for your model & revision.

</details>

<details>
<summary><b>How do I return to 100% stock firmware?</b></summary>

Click **System → Printer & Firmware → Return to stock firmware** in the WebGUI (note: Elegoo's full stock image also rewrites IPL & U-Boot — never power off during the update bar; logs in `sglog/`, backups in `mg/`, and saved machine settings stay on separate partitions), or flash your backed-up stock `ChituUpgrade.bin` from a FAT32 USB stick at any time.

</details>

---

<a id="safety"></a>
## 🛡️ Safety

* **`customer`-volume only:** Only the `/customer` application UBI volume is replaced. Bootloader, partition table, U-Boot environment, Linux kernel, and `rootfs` stay 100% stock.
* **No hardware modifications:** Never open the printer or connect UART/JTAG. Standard USB update is the only initial install and recovery path — always keep the stock `ChituUpgrade.bin` backup saved by the Windows Builder.
* **Always verify USB MD5:** U-Boot does not check CRC on flash; always use **Copy to USB & Verify MD5** (or verify `MD5SUMS` manually on the FAT32 USB stick).
* **Full power cycle after every update:** Always toggle the rear physical power switch OFF → ON after USB flashing or native Wi-Fi updates.
* **LAN security & redacted logs:** Telnet (`port 23`) is **OFF by default** (password-protected toggle under *System → Diagnostics & Services*). `/api/diag` automatically redacts Wi-Fi SSIDs/passwords and cloud/RTM user IDs *(still review older bundles before sharing publicly)*.

---

## 🛠️ Porting & Developer Resources

<details>
<summary><b>Adding Another Printer or Firmware Revision</b></summary>

<br />

Have an Elegoo tilt-release printer or newer stock firmware revision not listed above yet? **Do not force-flash another revision's file.**

1. **Windows App (easiest, 100% read-only):** Open `Saturn4Ultra-Mars5Ultra-CFW-Builder.exe` → **Connect & Check** → **Dump Stock Firmware & Report (for Porting)** and attach `board_report_*.txt` to a [GitHub Issue](https://github.com/Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/issues).
2. **Linux / CLI:** Run the read-only survey script in [`board-report/`](board-report/) and see [`docs/printers/README.md`](docs/printers/README.md).

</details>

<details>
<summary><b>Building from Source (Linux / WSL2 on ext4)</b></summary>

<br />

* **Architecture & RE notes:** [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) · [`docs/printers/README.md`](docs/printers/README.md)
* **Full build guide:** [`docs/BUILDING.md`](docs/BUILDING.md) · **WebGUI Design System:** [`GUI_STYLE.md`](GUI_STYLE.md)

```bash
# Check toolchain prerequisites (arm-linux-gnueabihf-gcc, fakeroot, mtd-utils, python3, ubi_reader)
tools/setup_env.sh --check

# 1. Unpack your printer's stock firmware on native Linux ext4 (not /mnt/c NTFS)
python3 tools/unpack.py work/s4u12k_v1.5.4B.bin work/s4u12k_v154B --extract-fs

# 2. Create initial dashboard/root password (git-ignored)
tools/mkshadow.sh work/s4u12k_v154B

# 3. Build USB image (ChituUpgrade.bin) + Wi-Fi update bundle (cfw_update_<target>.tar.gz)
WORK=work/s4u12k_v154B VARIANT=normal tools/build_mod.sh mod_12k_revB

# 4. Verify all 6 targets & binary signatures
python3 tools/targets.py list
python3 tools/analysis/check_addrs.py
```

</details>

---

## License

OrbitOS is source-available under the [OrbitOS Non-Commercial License 2.0](LICENSE).
Hobby use and non-commercial education, research and charity work are free.
You may share free non-commercial forks with source, attribution, dated
change notices and distinct branding under the same terms.

**Commercial use requires a [separate written license](COMMERCIAL.md)**,
even on one printer. This includes printing items for sale, paid printing
services, commercial farms, internal business use, OEM integration,
preinstallation and paid distribution.

Earlier grants remain in effect for the material they cover, including
[GPL-3.0-or-later](LICENSES/GPL-3.0.txt) rights to the
[GPL revision](https://github.com/Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/tree/dfc378bed16167565e6263d54955fe6c72af8326).
Third-party licenses are unchanged.
See [contribution terms](COMMERCIAL.md#contributions) before submitting code.

<div align="center">

### ☕ Support the Project

If OrbitOS improved your prints or saved you hours, you can support ongoing development, reverse engineering, and test prints:

<a href="https://www.buymeacoffee.com/patrykvel" target="_blank">
  <img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="Buy Me A Coffee" height="45" />
</a>

<br /><br />

💬 Join the community (CFW support, resin settings &amp; RayCraft Slicer): [**Discord Server**](https://discord.gg/8kWVfcQmP5) · 🌐 Project Website: [**patrykvel.github.io**](https://patrykvel.github.io/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/) · 📖 Complete User Manual: [**Read Online (22 Chapters)**](https://patrykvel.github.io/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/manual.html)

<sub><b>Disclaimer:</b> Not affiliated with, endorsed, or supported by Elegoo. This repository contains no Elegoo binaries — every initial USB image is built locally from your own printer's stock firmware. Use at your own risk (no warranty).</sub>

</div>
