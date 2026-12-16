# Elegoo-Saturn4Ultra-Mars5Ultra-CFW — Open Custom Firmware for Elegoo Saturn 4 Ultra (12K / 16K) & Mars 5 Ultra

**Closed-loop dynamic resin printing and a modern local web dashboard** for Elegoo tilt-release printers (`Saturn 4 Ultra 16K`, `Saturn 4 Ultra 12K`, and `Mars 5 Ultra 9K`, both `Rev A` and `Rev B`). Uses your printer's built-in strain gauge to run **Dynamic Wait**, **Dynamic Tilt Speed (Dynamic Lift)**, **Dynamic Tilt Move**, and **40 Hz Live Force Telemetry** — 100% local on your LAN, customer-volume-only, zero cloud required.

> **Try the Interactive Force Chart Demo (Live 40 Hz + Per Layer `g` / `cm²`):**  
> [**▶ Open Live Interactive Chart Preview**](https://htmlpreview.github.io/?https://github.com/Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/blob/main/docs/chart_preview.html) *(source: [`docs/chart_preview.html`](docs/chart_preview.html))*

---

## Exposure Calibration Studio — a Slicer Built Into the WebGUI

![Exposure Calibration Studio — built-in STL slicer, 6 exposure zones and self-labelling plates](docs/img/calibration_studio.png)

Pick an `.stl` straight from your disk (or tile a `.goo` already on the printer) and the dashboard slices it **in your browser** at the printer's native LCD resolution — no external slicer needed.

* **You choose the layer thickness** — for an STL the layer height is free (e.g. `35 µm`, `50 µm`), and the resin profile for that thickness fills in exposure, bottom layers and wait time automatically.
* **1 / 2 / 3 / 4 / 6 tiles**, auto-fitted to the plate with a 2 mm margin, each cured with its **own exposure time** (base anchored on the middle tile, step `ΔT`, every value editable).
* **Self-labelling plates** — a *Side Nameplate Tab* is added to every tile with raised text (`#1  1.45s / 35µm · UV100%`), so you always know which plate got which exposure.
* **One click:** *Generate, Upload & Print*, or *Generate & Upload Only*; **Spot Clean Zones** cures only the zones you used. Multi Exposure turns itself off and your previous Resin Profile is restored when the job ends.

---

## Dashboard Screenshots

![Overview — Live Printing, 40 Hz Force Stages & Dynamic Wait](docs/screenshots/ui_1_overview_printing.png)

![Print Tuning — Tilt Control & Dynamic Wait After Retract](docs/screenshots/ui_2_print_tuning.png)

![Files & Exposure — Print Files, Manual Exposure, Multi Exposure & Resin Profiles](docs/screenshots/ui_3_files_exposure.png)

![System — Settings Profiles, Machine Settings, WebGUI CFW Updater & Developer Tools](docs/screenshots/ui_4_system.png)

---

## What This CFW Adds

Stock firmware runs blind, fixed timers and full `140°` tilt strokes on every layer. This CFW reads the printer's **built-in strain gauge** (`40 Hz` CS1237 on 12K / Mars 5 Ultra; `5 Hz` UART on 16K) and **live LCD SPI layer stream** to automate every phase of the layer cycle in real time. Every print-altering feature starts **OFF by default** so a fresh install behaves like stock until you enable what you want.

### Closed-Loop Dynamic Modes

| Dynamic Mode | What It Does | Why It Matters |
|---|---|---|
| **Dynamic Wait** | Watches resin squeeze-out force after Z retract and fires UV exposure the exact moment force settles below your threshold (down to `0.6 s`), with an optional **Early Layers (`1..N`)** raft override. | Eliminates blooming and elephant's foot while **saving hours per print** compared to fixed slicer wait times. |
| **Dynamic Tilt Speed** *(Dynamic Lift)* | Closed-loop peel-force speed controller (Normal & Fast modes): automatically ramps tilt release speed up on light layers and slows down proportionally when peel force approaches your **Max peel force** limit (`g`), with `cm²` jump feed-forward. | Faster prints on small cross-sections, gentle protection on heavy suction layers — no manual babysitting. |
| **Dynamic Tilt Move** *(Adaptive Angle)* | Detects the exact angle where the layer separates from the FEP (`Sep°`) and brakes the tilt early (down to `45°` instead of a full `140°` stroke), with live submerged-plate buoyancy compensation, an optional multi-part **Geometry Gate**, opt-in **Snap-off finish** (`final 12°` fast stage-2 burst to cleanly break tiny details free), and `peel_log.csv` logging. | Cuts tilt travel time in half on small/medium parts while keeping full safety on multi-part plates and delicate micro-details. |
| **Tilt Custom Speed & Slow Layers** | Independent 2-stage release/return speeds (`deg/s`) and angles for base (`1..N`) vs. normal layers, per-file **Slow Layers** ranges with optional beep alert, and opt-in **Quiet Tilt PWM** (`~31 kHz` StealthChop). | Full manual control over tilt kinematics in both Normal and Fast print modes, with quieter stepper operation. |

### Exposure, Resin & Hardware Controls

* **Live Manual Exposure** — Override bottom and normal layer exposure times before a print or **live mid-print** without re-slicing.
* **Resin Profiles** — Reusable per-resin, per-layer-thickness profiles storing exposure times and optional bottom/normal **max wait before print** (decoupling wait times from `.goo` / `.ctb` files).
* **Multi Exposure & Calibration Studio** — Run **up to 6 independent UV exposure times per screen zone** in a single calibration print, generated by the built-in STL slicer with selectable layer height (`15120×6230` 16K, `11520×5120` 12K, `8520×4320` Mars 5 Ultra).
* **Resin Mixing & Vat Heating** — Automated Z-axis resin stirring before printing on all models (`16K`, `12K`, `Mars 5 Ultra`), plus pre-heat, in-print heating, and *Wait & Heat* on **Saturn 4 Ultra 16K** (built-in vat heater).
* **Smart UV / Cooling Fan** — Configurable UV cooling fan speed (`20–100%` while printing, `0%` idle) driven at **25 kHz ultrasonic PWM** on 12K / Mars 5 Ultra to eliminate 200 Hz PWM whine, with `100%` spin-up kickstart and post-print auto-off.
* **5-Step Strain-Gauge & Build-Plate Calibration Wizard** — Guided calibration persisting `k` and build-plate weight (`PLATE`) to auto-tune peel buoyancy thresholds.
* **Flex Plate Compensation (`+3.0 mm`)** — One-click Z-position and resin-volume compensation for magnetic flex plates.

### Modern Web Dashboard & Telemetry (`http://<printer-ip>/`)

| Area | Capabilities |
|---|---|
| **4 Hz / 40 Hz Force Telemetry** | Real-time force chart (`Live` `15 s / 30 s / 2 min / 10 min` with `Pause`, exact `25 ms` stage bands, `Dynamic Lift` limit + `75–100%` deadband, and `Dynamic Wait` settled markers) + **`Per Layer` trend view** (`Peak Peel Force g` vs. `Cross-Section Area cm²`). |
| **Customizable Tabbed UI** | Clean 4-tab layout (**Overview**, **Print Tuning**, **Files & Exposure**, **System**), persistent `Hide / Show` per card, **drag-and-drop card reordering** (`⋮⋮`), dark/light themes, and header `CPU / RAM / DISK` telemetry pills. |
| **Live Layer Preview & Camera** | Streaming SPI RLE layer preview with **Layer / 3D** toggle, zoom modal, exact lit area (`cm²` & `%`), and on-demand RTSP → fMP4 live camera relay (`sgcam`, zero CPU when closed). |
| **Operations & Safety** | 64-bit **>2 GB** file uploads, CPU busy-loop patch + low-resin resume fix, Wi-Fi **WebGUI CFW updater** (`Settings → Update CFW…`), opt-in **Telnet (port 23)** (`OFF` by default), machine-settings CRC editor & rolling backups, and 1-click *Return to stock firmware*. |

Full end-user manual: [`docs/user_manual.html`](docs/user_manual.html).

> [!NOTE]
> **Not affiliated with, endorsed, or supported by Elegoo.** This repository contains **no Elegoo binaries** — every CFW image is built locally from your own printer's stock firmware. Use at your own risk (`GPL-3.0-or-later`, no warranty). Read **[Safety](#safety)** before flashing.

---

## Quick Start — Windows App (Saturn 4 Ultra 12K/16K & Mars 5 Ultra)

Download **`Saturn4Ultra-Mars5Ultra-CFW-Builder.exe`** from the [**Latest GitHub Release**](https://github.com/Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/releases/latest):

![Saturn 4 Ultra & Mars 5 Ultra CFW Builder (Windows)](docs/screenshots/windows_builder.png)

1. Run **`Saturn4Ultra-Mars5Ultra-CFW-Builder.exe`** and enter your printer's IP address (or click **Auto-Discover LAN**).
2. Click **Connect & Check** — performs a read-only probe of your printer's model, board revision, and stock firmware version. *(Mars 5 Ultra is currently marked **Experimental**; official Mars firmware is available from the [Elegoo Mars Firmware Download Center](https://wiki.elegoo.com/en/download-center/firmware/mars).)*
3. Click **Download Stock & Build CFW** — downloads and verifies your printer's own cached stock firmware (saving a backup copy on your PC) and builds a verified, customer-volume-only `ChituUpgrade.bin` in seconds. *(Offline mode is also available via **Local Stock .bin…**.)*
4. Insert a **FAT32** USB stick, select it in the app, and click **Copy to USB & Verify MD5** — writes `ChituUpgrade.bin`, flushes buffers, and reads it back from the stick to guarantee a 100% MD5 match.
5. Safely eject the USB stick, flash it on the printer, unplug the stick, and perform a **full physical power cycle** (power switch OFF, then ON).
6. Open `http://<printer-ip>/` in your browser. **Initial password:** `saturn4` (Saturn 4 Ultra) or `mars5` (Mars 5 Ultra) — change it immediately under **Account → Change password**.

*(If a brand-new printer has never run an official Wi-Fi OTA update yet and has no cached stock image on eMMC, run an official OTA update from the printer screen first, or use **Local Stock .bin…** with the official image for your exact revision.)*

### Updating CFW Over Wi-Fi (Already on CFW)

Once CFW is installed, you no longer need a USB stick for updates:

1. Download **`cfw_update_<your_target>.tar.gz`** (~270 KB) from the [**Latest GitHub Release**](https://github.com/Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/releases/latest).
2. In the printer WebGUI, open **System → Settings → Update CFW…** and select the `.tar.gz` file.
3. The printer verifies idle state, exact target/board/stock-version match (blocking cross-flashing), and every file's MD5, creates an automatic backup, and updates in place while **preserving your password and all settings/profiles**.

---

## Supported Printers & Firmware Revisions

All supported printers share the same feature set (vat heating is available only on Saturn 4 Ultra 16K, which has a built-in heater). Both the build pipeline (`tools/targets.py`) and the WebGUI updater enforce a strict 5-field identity check and reject unknown or mismatched images.

Full per-printer hardware specifications, binary maps, and the `SG_*` capability matrix: **[`docs/printers/README.md`](docs/printers/README.md)**.

| Target ID | Printer & Board Revision | Stock FW | `cbd_board_name` | Stock `.bin` MD5 | Spec | Status |
|---|---|---|---|---|---|---|
| `s4u16k_revA` | **Saturn 4 Ultra 16K (Rev A)** | `V1.5.9` | `zhinengpai-3dbs009` | `2fa5c763a49e565b963ec0cf87704762` | [16K Spec](docs/printers/saturn_4_ultra_16k.md) | **Supported** (vat heater, SoC UV PWM0) |
| `s4u16k_revB` | **Saturn 4 Ultra 16K (Rev B)** | `V1.5.7B` | `zhinengpai-3dbs009s` | `769c9b1068e9c6d71318a1c49b72208d` | [16K Spec](docs/printers/saturn_4_ultra_16k.md) | **Supported** (vat heater, FPGA UV PWM0) |
| `s4u12k_revA` | **Saturn 4 Ultra 12K (Rev A)** | `V1.5.3` | `zhinengpai-3ds006` | `4d4c681251e0639aa9abee708ccb9b5c` | [12K Spec](docs/printers/saturn_4_ultra_12k.md) | **Supported** (SoC UV PWM0) |
| `s4u12k_revB` | **Saturn 4 Ultra 12K (Rev B)** | `V1.5.4B` | `zhinengpai-3ds006s` | `aefc7970734a940e05863824bade1987` | [12K Spec](docs/printers/saturn_4_ultra_12k.md) | **Supported** (FPGA UV PWM0) |
| `m5u_revA` | **Mars 5 Ultra 9K (Rev A)** | `V1.4.3` | `zhinengpai-3ds006` | `cd77c955050bfbf5a5c3f29394e15695` | [M5U Spec](docs/printers/mars_5_ultra.md) | **In Progress** *(ported in `main`, testing)* |
| `m5u_revB` | **Mars 5 Ultra 9K (Rev B)** | `V1.5.1B` | `zhinengpai-3ds006s` | `ef430ddac8e5a9c03e068ae242c6985b` | [M5U Spec](docs/printers/mars_5_ultra.md) | **In Progress** *(ported in `main`, testing)* |

> [!WARNING]
> **Never cross-flash images between printer models or board revisions!**
> * **Saturn 4 Ultra 12K** and **Mars 5 Ultra** share the same physical mainboards (`zhinengpai-3ds006` / `3ds006s`), but have different LCD resolutions (`11520×5120` vs `8520×4320`) and Z strokes (`220 mm` vs `165 mm`).
> * Across every model, **Rev A** drives the UV lamp via SoC `pwm0` (`hw_id=0`) while **Rev B** drives it via FPGA PWM 0 (`hw_id=4`) — flashing the wrong revision leaves the UV lamp dark. Always build from **your own printer's** stock firmware.

---

## Safety

* **Customer-volume-only:** Only the `/customer` UBI volume is replaced. Bootloader (`CIS`, `IPL`, `IPL_CUST`, `U-Boot`), partition layout, kernel, and `rootfs` stay 100% stock (`tools/pack.py` refuses to touch boot-critical chunks).
* **Never open the printer or touch UART / JTAG / NAND.** The official USB firmware update is the sole entry and recovery path. Always keep your printer's original stock `ChituUpgrade.bin` backup on hand.
* **Never cross-flash between printer models (`S4U 16K`, `S4U 12K`, `Mars 5 Ultra`) or between `Rev A` and `Rev B`.**
* **Always verify MD5 on the USB stick before flashing:** U-Boot's `crccheck` is a no-op, so a corrupt FAT32 copy can break `/customer`. Compare the file on the USB stick against `out/<name>/MD5SUMS` (or use the Windows app's **Copy to USB & Verify MD5**).
* **Always perform a full physical power cycle after flashing or updating `libsgtap.so`** (power switch OFF, wait a few seconds, then ON) — a soft reboot causes a false strain-gauge self-check warning.
* **Telnet (port 23) is OFF by default** and can be toggled anytime from the **System → Developer** card (protected by your password). Keep the printer on a trusted LAN (stock `chitu` serves read-only files on `:3030` without authentication).
* **Return to stock:** Use **System → Settings → Return to stock firmware** (verifies the cached stock image on eMMC and sets `EMMCUpgradeEnable=1` for U-Boot recovery), or flash your stock `ChituUpgrade.bin` via FAT32 USB stick.

---

## Adding Another Printer or Board Revision

Have an Elegoo printer or firmware revision that isn't in [`tools/targets.py`](tools/targets.py) yet? **Do not flash an image built for another target.**

1. **Using the Windows App (easiest):** Run `Saturn4Ultra-Mars5Ultra-CFW-Builder.exe` → **Connect & Check** → click **Dump Stock Firmware & Report (for Porting)** (100% read-only) and open a [GitHub Issue](https://github.com/Patrykvel/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/issues) with `board_report_*.txt`.
2. **Command line / Forking:** Run the read-only survey tool in [`board-report/`](board-report/) and follow the step-by-step porting guide in **[`docs/printers/README.md`](docs/printers/README.md)**.

---

## Architecture & Building from Source (Linux / WSL2)

### Repository Structure
* `mods/src/sgtap/` — **`libsgtap.so`** (`LD_PRELOAD` hook library for `chitu`) + **`sgcam`** (RTSP → fMP4 camera relay). All printer-specific addresses, struct offsets, `SG_*` hardware capability flags, and startup machine-code signatures live in [`sgaddr.h`](mods/src/sgtap/sgaddr.h) (feature modules contain zero model `#ifdef`s) and are verified across all 6 stock binaries (`1,312/1,312` words) by `tools/analysis/check_addrs.py`.
* `mods/src/www/` — Modular dashboard sources (`css/`, `html/`, `js/`, `template.html`) automatically assembled into `mods/customer/mod/www/index.html` by `tools/build_www.py` (with duplicate-ID validation) during every build.
* `mods/customer/` — Overlay merged into `/customer`: `app0.sh`, `mod/hook.sh`, `mod/www/index.html`, `mod/sgwebd.tcl`, `mod/cfw_update.sh`, `mod/machlib.tcl`, `mod/machguard.tcl`, `mod/TARGET`, and `mod/stock_restore.sh`.
* `tools/` — `targets.py` (6-target registry & detector), `build_www.py`, `fetch_stock.py`, `unpack.py`, `pack.py`, `build_volume.py`, `patch_cpu.py`, `build_mod.sh`, `analysis/check_addrs.py`, and `win_builder/`.
* `docs/` — [`ARCHITECTURE.md`](docs/ARCHITECTURE.md) (system overview & full doc index), [`BUILDING.md`](docs/BUILDING.md), [`chart_preview.html`](docs/chart_preview.html) (interactive telemetry chart demo), **[`printers/`](docs/printers/README.md)** (per-printer specs & Feature Impact Map), and `docs/*.txt` (subsystem reverse-engineering notes).

### Prerequisites (Native Linux / WSL2 `ext4` — never `/mnt/c` NTFS)
`arm-linux-gnueabihf-gcc`, `fakeroot`, `mtd-utils` (`mkfs.ubifs`), Python 3, and `ubi_reader` (`tools/setup_env.sh --check` / `--all`).

### Build Commands

```bash
# 0. Optional: pull & verify your printer's cached stock ChituUpgrade.bin over LAN (read-only)
python3 tools/fetch_stock.py <printer-ip>

# 1. Unpack stock firmware into work/<dir> (on native Linux/WSL ext4)
python3 tools/unpack.py work/s4u16k_v1.5.9.bin  work/s4u16k_v159  --extract-fs   # Saturn 4 Ultra 16K Rev A
python3 tools/unpack.py work/s4u16k_v1.5.7B.bin work/s4u16k_v157B --extract-fs   # Saturn 4 Ultra 16K Rev B
python3 tools/unpack.py work/s4u12k_v1.5.3.bin  work/s4u12k_v153  --extract-fs   # Saturn 4 Ultra 12K Rev A
python3 tools/unpack.py work/s4u12k_v1.5.4B.bin work/s4u12k_v154B --extract-fs   # Saturn 4 Ultra 12K Rev B
python3 tools/unpack.py work/m5u_v1.4.3.bin     work/m5u_v143     --extract-fs   # Mars 5 Ultra Rev A
python3 tools/unpack.py work/m5u_v1.5.1B.bin    work/m5u_v151B    --extract-fs   # Mars 5 Ultra Rev B

# 2. Create YOUR root / dashboard password once (writes git-ignored mods/customer/mod/shadow)
tools/mkshadow.sh work/s4u12k_v154B   # any unpacked work/<target> directory

# 3. Build — auto-detects target & outputs ChituUpgrade.bin (USB) + cfw_update_<target>.tar.gz (WebGUI)
WORK=work/s4u16k_v159  VARIANT=normal tools/build_mod.sh 1_mod_16k_revA_normal
WORK=work/s4u16k_v157B VARIANT=normal tools/build_mod.sh 2_mod_16k_revB_normal
WORK=work/s4u12k_v153  VARIANT=normal tools/build_mod.sh 3_mod_12k_revA_normal
WORK=work/s4u12k_v154B VARIANT=normal tools/build_mod.sh 4_mod_12k_revB_normal
WORK=work/m5u_v143     VARIANT=normal tools/build_mod.sh 5_mod_m5u_revA_normal
WORK=work/m5u_v151B    VARIANT=normal tools/build_mod.sh 6_mod_m5u_revB_normal

# 4. Verify checksums, target registry & all 1,312 binary signature words
python3 tools/targets.py list
python3 tools/analysis/check_addrs.py
```
