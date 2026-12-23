# Elegoo Saturn 4 Ultra (12K / 16K) & Mars 5 Ultra — Open Custom Firmware

**Closed-loop dynamic resin printing, a built-in 6-zone STL calibration slicer, and a fast local web dashboard** for Elegoo tilt-release printers (`Saturn 4 Ultra 16K`, `Saturn 4 Ultra 12K`, and `Mars 5 Ultra 9K`, both `Rev A` and `Rev B`).

[⬇️ Download](#-download--windows-cfw-builder--latest-firmware) · [📸 Screenshots](#dashboard-screenshots) · [✨ Features](#what-this-cfw-adds) · [🧪 Calibration Studio](#exposure-calibration-studio--built-in-browser-stl-slicer--self-labelling-plates) · [🖨️ Supported Printers](#supported-printers--firmware-revisions) · [🛡️ Safety](#safety)

---

## ☕ Support the Project

This firmware is free and open-source. If it improved your prints or saved you time, you can support ongoing development, reverse engineering, and test prints here:

<a href="https://www.buymeacoffee.com/patrykvel" target="_blank"><img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="Buy Me A Coffee" height="45" /></a>

---

## ⬇️ Download — Windows CFW Builder & Latest Firmware

<p>
  <a href="https://github.com/Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/releases/download/cfw-builder/Saturn4Ultra-Mars5Ultra-CFW-Builder.exe">
    <img src="https://img.shields.io/badge/Download-CFW%20Builder%20(.exe)-22c55e?style=for-the-badge&logo=windows&logoColor=white" alt="Download Windows CFW Builder (.exe)" />
  </a>
  <a href="https://github.com/Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/releases/tag/cfw-builder">
    <img src="https://img.shields.io/badge/Release-cfw--builder-1e293b?style=for-the-badge&logo=github&logoColor=white" alt="cfw-builder Release" />
  </a>
  <a href="https://github.com/Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/releases/latest">
    <img src="https://img.shields.io/badge/Latest%20CFW-Wi--Fi%20OTA%20(.tar.gz)-2563eb?style=for-the-badge&logo=github&logoColor=white" alt="Latest CFW Release" />
  </a>
</p>

* **First-time install (USB):** Download **`Saturn4Ultra-Mars5Ultra-CFW-Builder.exe`** from the dedicated [`cfw-builder`](https://github.com/Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/releases/tag/cfw-builder) release and follow the [**step-by-step installation guide below**](#quick-start--windows-app-saturn-4-ultra-12k16k--mars-5-ultra). The builder automatically syncs the latest CFW releases, patches, and supported printer/firmware definitions from GitHub on startup *(with `V1.4.7` built in as an offline fallback — no need to re-download the `.exe` when new CFW updates come out)*.
* **Already running CFW (Wi-Fi):** Update in 1 click directly from your printer's WebGUI, or download `cfw_update_<target>.tar.gz` from the [**Latest CFW Release**](https://github.com/Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/releases/latest) *(see [**Wi-Fi update instructions**](#updating-cfw-over-wi-fi-already-on-cfw))*.

---

## Why This Firmware?

Stock firmware runs blind, fixed wait timers and full `140°` tilt strokes on every single layer regardless of what is actually on the build plate. This custom firmware uses your printer's **built-in force sensor (strain gauge)** and **live layer geometry** to adapt wait times, peel speeds, tilt angles, and Z-axis motion in real time — **100% local on your Wi-Fi/LAN, with Elegoo Cloud & forced OTA blocked by default**.

> **Try the Interactive Force Chart Demo (Live 40 Hz + Per-Layer `g` / `cm²`):**  
> [**▶ Open Live Interactive Chart Preview**](https://htmlpreview.github.io/?https://github.com/Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/blob/main/docs/chart_preview.html)

---

## Dashboard Screenshots

![Overview — Live Printing, Real-Time Force Chart & Dynamic Modes](docs/screenshots/ui_1_overview_printing.png)

![Telemetry & Algorithm Inspector — Synchronized 40 Hz Force, Geometry, Dynamic Wait, Dynamic Lift & Smart Peel Timeline](docs/screenshots/ui_1b_telemetry.png)

![Print Tuning — Tilt Kinematics, Z Single Rise & Dynamic Wait](docs/screenshots/ui_2_print_tuning.png)

![Files & Exposure — Print Files, Resin Profiles & Live Manual Exposure](docs/screenshots/ui_3_files_exposure.png)

![System — Settings Profiles, Machine Backup Protection, WebGUI Updater & Diagnostics](docs/screenshots/ui_4_system.png)

---

## What This CFW Adds

Every print-altering mode can be toggled on or off independently (and tuned safely even while a print is running — changes are queued and applied cleanly between layers).

### 1. Closed-Loop Motion & Speed (Faster Prints, Fewer Failures)

| Feature | What It Does for Your Prints | Why It Matters |
|---|---|---|
| **Dynamic Wait** *(Real-Time Squeeze-Out Detection)* | Watches the downward squeeze-out force after the plate retracts into the resin and fires UV exposure the exact moment the resin stops flowing and force settles within your gram window (down to `0.6 s`), with separate thresholds for early/bottom layers and transition heights. | **Eliminates blooming, rough walls, and elephant's foot** on heavy cross-sections while **saving hours per print** compared to fixed conservative wait timers in your slicer. |
| **Dynamic Tilt Speed** *(Dynamic Lift + Auto-Slow)* | Closed-loop peel controller (works in both Normal & Fast modes): automatically ramps tilt release speed up on easy layers and slows down smoothly whenever suction approaches your **Max Peel Force (`g`)** limit. Includes **Auto-Slow on Area Jump** — detects sudden cross-section jumps from the upcoming layer image (e.g. transitioning from supports to a flat solid floor) and pre-slows the start of the peel before force even spikes. | Faster printing on supports and light details, automatic gentle protection on heavy suction cups and large flat surfaces — zero manual babysitting. |
| **Dynamic Tilt Move** *(Adaptive Tilt Angle)* | Detects the exact angle where the cured layer separates from the FEP/PFA film (`Sep°`) and reverses the vat tilt early (down to `45°` instead of doing a full `140°` stroke every time). Uses live submerged-plate buoyancy compensation, an automatic **Geometry Gate** (accounts for part width and multi-part island layouts across the plate so outer models always clear the film), and an optional **Snap-Off Finish** burst for tiny micro-supports. | **Cuts tilt travel time roughly in half** on small and medium prints while keeping full peel safety across full multi-part plates. |
| **Z Single Rise** | Stock firmware splits every layer step into two separate, ultra-slow Z moves (`0.05 mm/s`), wasting ~3–4 seconds of dead time per layer. **Z Single Rise** merges them into **one smooth, continuous Z lift during the vat return** at your chosen real speed (`0.05–5.0 mm/s`, default `1.0 mm/s`). | Removes thousands of pointless Z pauses over a tall print without changing peel gentleness. |
| **Custom 2-Stage Tilt, Slow Layers & Quiet Stepper** | Full manual control over Stage 1 & Stage 2 release/return speeds (`°/s`) and angles for bottom vs. normal layers, per-job **Slow Layers** ranges (with optional end-of-range beep), **Wait Times Dry-Run Tester** (measures real resin settling without UV), and opt-in **Quiet Tilt** (`~31 kHz` silent stepper drive). | Dial in difficult engineering/flexible resins and quiet down vat movement. |

### 2. Built-In Elephant's Foot Compensation (On-Printer, Better Than Any Slicer)

* **True 2-Stage Inside-Out Core + Edge Exposure** *(default mode, applied automatically to bottom + transition layers)* — Desktop slicers can only bake a single static image per layer into `.goo`/`.ctb` files: **shrinking (eroding)** the contour weakens bed adhesion and erases thin supports/details, while **pixel dimming** suffers from nonlinear LCD gamma and still cures the outer rim at the same time as the core. Because this CFW operates directly on the live LCD RLE stream, it splits every bottom and transition layer into **two real time-separated exposures**:
  1. **Stage 1 (Core Curing):** The printer first exposes only the inner core of the bottom layer (leaving the outer edges blank) for 22.5 s. This allows the model to anchor firmly to the build plate from the inside out, while any excess squeezed resin can escape freely outward instead of being trapped behind a cured perimeter wall.
  2. **Stage 2 (Edge Curing):** Next, the full contour is restored, and just the outer edges are cured for the final 2.5 s (matching your normal layer exposure time). Together, both stages add up to your set 25 s bottom exposure. This eliminates "elephant's foot" (bottom flare/over-exposure) while keeping full bed adhesion and razor-sharp fine details.
* **No Re-Slicing + Multiple Modes & 6-Zone EFC Calibration** — Works live on any already-sliced `.goo` / `.ctb` file with automatic exposure-matched tapering across transition layers. Also includes **1-Stage Erosion**, **1-Stage Edge Dimming**, and a **6-Zone Calibration** mode to test 6 different inset values (`µm`) in a single print.

### 3. Exposure, Resin Profiles & Vat Control

* **Resin Profiles (with UV Power % & Wait Limits)** — Store reusable profiles per resin and layer thickness (`µm`): bottom/normal exposure times, wait limits, and **per-resin UV Power (`30–100%`)** for high-reactivity or clear resins that over-cure at 100% lamp power. Decouples resin tuning from already-sliced `.goo` / `.ctb` files.
* **Live Manual Exposure Override** — Adjust bottom or normal exposure times before starting a job or **live mid-print** without re-slicing.
* **Automated Resin Mixing & Smart Vat Heating** — Pre-print Z-axis resin stirring on **all models** (`16K`, `12K`, `Mars 5 Ultra`) with slow first-stroke obstacle protection so cold, viscous resin doesn't trip the foreign-matter guard. On **Saturn 4 Ultra 16K** (built-in vat heater): thermostat-controlled pre-heating (up to `50 °C`), in-print temperature hold, and *Wait & Heat*.
* **Silent Smart UV Cooling Fan** — Set custom fan speed (`20–100%` while printing, `0%` when idle) with automatic spin-up kickstart and post-print shutoff. Driven at **25 kHz ultrasonic frequency** on 12K / Mars 5 Ultra to completely eliminate the stock 200 Hz fan whine.
* **Flex Plate Compensation (`+3.0 mm`) & Force Calibration Wizard** — One-click Z-offset and resin-level compensation for magnetic flex plates, plus a guided 5-step strain-gauge & build-plate weight wizard.

### 4. Modern Local Web Dashboard, Full-Print Telemetry, Privacy & Reliability (`http://<printer-ip>/`)

* **6-Tab Responsive Dashboard** — Clean **Overview**, **Telemetry**, **Print Tuning**, **Files & Exposure**, **Calibration**, and **System** tabs with unified `[ − | value | + ]` stepper controls, Dark / Carbon & Amber / low-glare Warm Sand light themes, automatic **2K / 4K monitor scaling**, rich hover tooltips on every control, and drag-and-drop card layout.
* **Full-Print Telemetry & Algorithm Inspector (`Telemetry` Tab)** — Synchronized dual multi-axis timeline for both **Live prints** (streaming from layer 1) and **Post-Print Replay** (any archived job in `sglog/` or drag-and-drop local `.csv` + `.peel.csv`). Plots the full **40 Hz min/max strain-gauge force envelope** (no peel spike is ever lost) alongside layer height, decoded solid area (`cm²`), island zones, peel chord, Dynamic Wait, layer cycle time, cure time, release/return speeds, Smart Peel stop/separation/gate angles, Dynamic Lift factor, Auto-Slow start speed, vat temp (16K), and CPU load. Includes **drag-to-zoom** across both charts, overview minimap, 5 instant view presets (`Overview`, `Peel & Force`, `Wait & Settle`, `Speeds & Tilt`, `Geometry`), automatic **anomaly jump pills** (Top-3 peaks, Max Wait, No-Peel, Slowed), a per-layer **Algorithm Inspector**, filterable layer table, and **1-click PNG export** — backed by automatic per-job `.peel.csv` archival.
* **Live Force Chart & Layer Preview** — Real-time force graph (`15 s` to `10 min` live window + **Per-Layer Peak Force `g` vs. Area `cm²` history**), crisp `640×360` live layer preview showing lit area (`cm²`, `%`, and `Islands / Mixed / Solid` geometry badge), and an on-demand live camera stream (uses zero CPU when closed).
* **Large File Uploads (>2 GB) & Lower Printer CPU Load** — Fixes the stock 2 GB upload cutoff on huge high-resolution `.goo`/`.ctb` files, fixes the stock low-resin pause/resume bug, and cuts idle printer CPU load so the touchscreen and network stay snappy.
* **Automatic Settings & Wi-Fi Corruption Guard** — Protects your printer against the infamous stock firmware bug where calibration, Z-zero, UI preferences, or saved Wi-Fi credentials randomly reset to factory defaults: validates settings checksums on every boot and automatically keeps rolling backups with self-healing restore.
* **100% Local by Default + Live Elegoo Cloud Toggle** — Blocks background Elegoo Cloud telemetry and accidental firmware OTA popups out of the box. Need the **Elegoo Matrix mobile app**? Flip the **Elegoo Cloud** switch in *System → Diagnostics & Services* to enable or block cloud access **live, without rebooting**.
* **1-Click WebGUI OTA Auto-Update & Diagnostics** — Automatically detects new GitHub releases from your browser (printer stays 100% offline), shows an **`Update vX.Y.Z`** pill in the header, and installs the verified `.tar.gz` bundle for your exact target in one click (keeping all profiles and passwords). Also includes a **1-click diagnostic logs bundle** and clean return-to-stock.
  **Before posting diagnostic bundles publicly**, review their contents and remove any remaining personal data. Older exports may contain Wi-Fi names and passwords, cloud user IDs, and Agora tokens or licenses.

---

## Exposure Calibration Studio — Built-In Browser STL Slicer & Self-Labelling Plates

![Exposure Calibration Studio — built-in STL slicer, selectable layer height, 6 exposure zones and self-labelling plates](docs/img/calibration_studio.png)

![Real print of an STL file sliced directly in the browser with auto-generated 3D nameplate tab (#1 1.85s · 35um · UV100%)](docs/img/calibration_print_result.jpg)

*Real printed result: an `.stl` calibration model sliced directly in the browser at native pixel resolution (no desktop slicer used), complete with the automatically fused 3D nameplate tab (`#1 1.85s · 35um · UV100%`).*

Finding the exact exposure time for a new resin or layer thickness normally means opening a desktop slicer, duplicating models, slicing custom files, and trying to remember which test piece came from which corner of the plate. The **Calibration** tab replaces that entire workflow right inside your browser:

* **Drop in any `.stl` file directly from your disk** (or tile an existing `.goo` already on the printer) — the dashboard slices the 3D model **right in your browser** at your printer's exact native pixel resolution (`15120×6230` on 16K, `11520×5120` on 12K, `8520×4320` on Mars 5 Ultra). No desktop slicer needed.
* **Pick any layer thickness when slicing an STL** — freely set the layer height you want to test (e.g. `25 µm`, `35 µm`, `50 µm`); the slicer recalculates the exact layer stack on the fly and pulls matching base exposure, bottom layers, UV power, and wait time straight from your **Resin Profile**.
* **Up to 6 independent exposure times in a single print (`1 / 2 / 3 / 4 / 6` tiles)** — copies are automatically arranged across the build plate with safety margins. Your base exposure is anchored on the middle tile and stepped up/down by `ΔT` (e.g. `1.45 s` → `2.45 s` in `0.20 s` steps, with every tile individually editable).
* **Self-labelling test plates (*Side Nameplate Tab*)** — the slicer automatically fuses a small nameplate tab onto the edge of every tile with **raised, readable 3D text showing its tile number, exact exposure time, layer height, and UV power** (e.g. `#1 1.45s · 35um · UV100%`). Even after washing and curing all 6 pieces together in one basket, you can never mix them up.
* **1-Click Print & Selective Zone Vat Clean** — hit **Generate, Upload & Print** to slice, send, and start the test immediately. Afterwards, **Spot Clean Zones** lets you cure and peel *only* the screen zones you actually used instead of wasting a full-vat exposure sheet, and your normal Resin Profile is restored automatically for your next print.

---

Full end-user manual: [`docs/user_manual.html`](docs/user_manual.html).

> [!NOTE]
> **Not affiliated with, endorsed, or supported by Elegoo.** This repository contains **no Elegoo binaries** — every initial USB image is built locally from your own printer's stock firmware. Use at your own risk (`GPL-3.0-or-later`, no warranty). Read **[Safety](#safety)** before flashing.

---

## Quick Start — Windows App (Saturn 4 Ultra 12K/16K & Mars 5 Ultra)

Download **`Saturn4Ultra-Mars5Ultra-CFW-Builder.exe`** from the dedicated [**Windows CFW Builder Release (`cfw-builder`)**](https://github.com/Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/releases/tag/cfw-builder):

![Saturn 4 Ultra & Mars 5 Ultra CFW Builder (Windows)](docs/screenshots/windows_builder.png)

* **Always up to date (no `.exe` re-downloads):** On startup, the builder automatically checks GitHub for newer CFW releases, binary delta patches (`win_patches.zip`), and newly added printer models or stock firmware revisions (you can also trigger this anytime with **Sync GitHub**). Verified patches are cached locally, and `V1.4.7` is built into the `.exe` as a rock-solid offline fallback (so even without internet you get a working CFW with 1-click WebGUI OTA built in).

1. Run **`Saturn4Ultra-Mars5Ultra-CFW-Builder.exe`** — verify the **GitHub** status pill in the header (`GitHub ✓` = synced with latest release, or offline fallback), then enter your printer's IP address (or click **Auto-Discover LAN**).
2. Click **Connect & Check** — detects your exact printer model, mainboard revision (`Rev A` vs `Rev B`), stock firmware version, and whether CFW is already installed (with a direct **Open WebGUI** shortcut). *(If your printer runs a newer stock firmware not yet in the manifest, the app clearly flags it and lets you click **Sync GitHub** or **Dump Stock Firmware & Report** for porting.)*

> [!IMPORTANT]
> **Saturn 4 Ultra 16K — 40 Hz Strain Gauge (Recommended):** On 16K printers, a **40 Hz Strain Gauge** option and a **Recover 5 Hz** selector appear automatically. **40 Hz is recommended** for the best Dynamic Wait, Dynamic Lift, Smart Peel accuracy, and force filtering — and you can also switch `5 Hz ↔ 40 Hz` anytime directly in the WebGUI under **System → Diagnostics & Services** without returning to the builder.
3. Click **Download Stock & Build CFW** — pulls and verifies your printer's own cached stock firmware (saving a backup copy on your PC) and builds a SHA-256/MD5-verified `ChituUpgrade.bin` in seconds using the latest synced CFW version. *(Offline mode is also available via **Local Stock .bin…**, and if a newer OTA-only `.tar.gz` exists on GitHub it is automatically saved alongside `ChituUpgrade.bin`.)*
4. Insert a **FAT32** USB stick, select it in the app, and click **Copy to USB & Verify MD5** — writes `ChituUpgrade.bin` and reads it back from the USB stick to guarantee an exact checksum match.
5. Safely eject the USB stick, plug it into the printer to install the update, unplug the stick, and perform a **full physical power cycle** (rear power switch OFF, wait a few seconds, then ON).
6. Open `http://<printer-ip>/` in your browser. **Initial password:** `saturn4` (Saturn 4 Ultra) or `mars5` (Mars 5 Ultra) — change it right away under **System → Account → Change password**.

*(If a brand-new printer has never run an official Wi-Fi update yet and has no cached stock image on internal storage, either run the official OTA update once from the touchscreen first or use **Local Stock .bin…** with the official firmware file for your exact revision.)*

### Updating CFW Over Wi-Fi (Already on CFW)

Once CFW is installed, you never need a USB stick for updates again:

#### Option 1 — 1-Click WebGUI OTA Auto-Update *(V1.4.0+)*
1. Open your printer's dashboard at `http://<printer-ip>/`. Your browser automatically checks GitHub for newer releases (even when the **printer itself has no internet access** — toggleable under **System → Printer & Firmware → Auto-check for CFW updates**, or trigger anytime via **Check updates**).
2. When a new version is available, a green **`Update vX.Y.Z`** pill appears in the top-right header. Click it to view the release notes, open the GitHub Release, or click **Download & Install** — your browser downloads the exact `cfw_update_<your_target>.tar.gz` package for your printer and sends it straight to the printer.
3. The printer verifies your target/board revision and every file's MD5 checksum, creates an automatic backup, asks for your printer password, and installs in place while **keeping your password, calibration, and all Resin / Tuning Profiles**. If native components changed, the header pill turns red (**`RESTART PRINTER`**) until you perform a **full physical power cycle**.

![WebGUI 1-Click OTA Auto-Update](docs/img/ota_update.png)

#### Option 2 — Manual Wi-Fi Upload *(All CFW versions)*
1. Download **`cfw_update_<your_target>.tar.gz`** from the [**Latest GitHub Release**](https://github.com/Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/releases/latest).
2. Open your printer's dashboard at `http://<printer-ip>/` → **System → Printer & Firmware → Upload…** and pick the `.tar.gz` file.
3. Confirm with your printer password and perform a **full physical power cycle** if prompted.

---

## Supported Printers & Firmware Revisions

All 6 targets share the same feature set (vat heating controls appear automatically on Saturn 4 Ultra 16K, which has a built-in heater). Both the Windows Builder and the WebGUI Wi-Fi updater check your printer's hardware identity and block mismatched packages automatically.

Full per-printer hardware specifications: **[`docs/printers/README.md`](docs/printers/README.md)**.

| Target Package | Printer & Board Revision | Required Stock FW | Status |
|---|---|---|---|
| `s4u16k_revA` | **Saturn 4 Ultra 16K (Rev A)** | `V1.5.9` | **Supported** (built-in vat heater) |
| `s4u16k_revB` | **Saturn 4 Ultra 16K (Rev B)** | `V1.5.7B` | **Supported** (built-in vat heater) |
| `s4u12k_revA` | **Saturn 4 Ultra 12K (Rev A)** | `V1.5.3` | **Supported** |
| `s4u12k_revB` | **Saturn 4 Ultra 12K (Rev B)** | `V1.5.4B` | **Supported** |
| `m5u_revA` | **Mars 5 Ultra 9K (Rev A)** | `V1.4.3` | **Supported** *(first live peel-floor verification in progress)* |
| `m5u_revB` | **Mars 5 Ultra 9K (Rev B)** | `V1.5.1B` | **Supported** *(first live peel-floor verification in progress)* |

> [!WARNING]
> **Never install an image or update bundle meant for another printer model or board revision (`Rev A` vs `Rev B`)!**
> * **Saturn 4 Ultra 12K** and **Mars 5 Ultra** share similar mainboards, but have different LCD resolutions (`11520×5120` vs `8520×4320`) and Z heights (`220 mm` vs `165 mm`).
> * Across every model, **Rev A** and **Rev B** control the UV lamp through different hardware drivers — installing the wrong revision leaves the UV light dark. Always pick the package matching your exact printer and stock firmware (`V1.x.x` = Rev A, `V1.x.xB` = Rev B).

---

## Safety

* **Bootloader & OS untouched (`customer`-volume only):** Only the `/customer` application partition is updated. The bootloader, partition table, Linux kernel, and base system stay 100% stock.
* **No hardware modifications:** Never open the printer or touch internal ports. Standard USB update is the only initial installation and recovery path. Always keep the backup copy of your stock `ChituUpgrade.bin` saved by the Windows Builder.
* **Always verify USB stick integrity before flashing:** Copy via the Windows Builder's **Copy to USB & Verify MD5** (or verify `MD5SUMS` manually on the FAT32 USB drive) before plugging it into the printer.
* **Full power cycle after updates:** Always flip the physical power switch OFF, wait a few seconds, and turn it back ON after flashing USB firmware or installing a Wi-Fi CFW update — a soft reboot causes a false force-sensor self-check warning on startup.
* **LAN security:** Telnet (`port 23`) is **OFF by default** (toggleable under *System → Developer* behind your password). Keep the printer on a trusted home/studio network.
* **Easy return to stock:** Click **System → Settings → Return to stock firmware** in the WebGUI, or flash your original stock `ChituUpgrade.bin` from a FAT32 USB stick at any time.

---

## Adding Another Printer or Firmware Revision

Have an Elegoo printer or newer stock firmware revision that isn't listed above yet? **Do not force-flash another revision's file.**

1. **Windows App (easiest, 100% read-only):** Open `Saturn4Ultra-Mars5Ultra-CFW-Builder.exe` → **Connect & Check** → click **Dump Stock Firmware & Report (for Porting)** and attach the generated `board_report_*.txt` to a [GitHub Issue](https://github.com/Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/issues).
2. **Linux / Command Line:** Run the read-only survey script in [`board-report/`](board-report/) and see **[`docs/printers/README.md`](docs/printers/README.md)**.

---

## Building from Source & Developer Documentation (Linux / WSL2)

For developers who want to audit the code or build images manually on Linux / WSL2 (`ext4` filesystem required — do not unpack on `/mnt/c` NTFS):

* **System architecture & reverse-engineering notes:** [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) and [`docs/printers/README.md`](docs/printers/README.md)
* **Full Linux / WSL2 build instructions:** [`docs/BUILDING.md`](docs/BUILDING.md)
* **WebGUI design system rules:** [`GUI_STYLE.md`](GUI_STYLE.md)

```bash
# Check toolchain prerequisites (arm-linux-gnueabihf-gcc, fakeroot, mtd-utils, python3, ubi_reader)
tools/setup_env.sh --check

# 1. Unpack your printer's stock firmware (example: Saturn 4 Ultra 12K Rev B)
python3 tools/unpack.py work/s4u12k_v1.5.4B.bin work/s4u12k_v154B --extract-fs

# 2. Set your initial dashboard/root password (git-ignored)
tools/mkshadow.sh work/s4u12k_v154B

# 3. Build USB image (ChituUpgrade.bin) + Wi-Fi update bundle (cfw_update_<target>.tar.gz)
WORK=work/s4u12k_v154B VARIANT=normal tools/build_mod.sh mod_12k_revB

# 4. Verify all 6 targets & binary signatures
python3 tools/targets.py list
python3 tools/analysis/check_addrs.py
```
