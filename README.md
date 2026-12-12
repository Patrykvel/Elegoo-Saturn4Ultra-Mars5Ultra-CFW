# saturn-4-Ultra-12K-16K-CFW – Open Custom Firmware for Elegoo Saturn 4 Ultra (12K / 16K) & Mars 5 Ultra

An unofficial, **customer-volume-only** firmware modification for **Elegoo tilt-release resin printers** running the SigmaStar SSC011A / SSD202D (Infinity2M) Linux platform and stock `chitu` application:
* **Elegoo Saturn 4 Ultra 16K** (`Rev A` & `Rev B`)
* **Elegoo Saturn 4 Ultra 12K** (`Rev A` & `Rev B`)
* **Elegoo Mars 5 Ultra 9K** (`Rev A` & `Rev B` — *support currently being added / entering live hardware testing*)

Forked from `saturn4-fw` and redesigned around a unified **hardware capability layer (`SG_*`)** with automatic printer & board-revision detection (`tools/targets.py`) and per-model documentation in **[`docs/printers/`](docs/printers/README.md)**.

It adds a self-contained web dashboard served directly by the printer along with closed-loop peel control, monitoring, and safety tools that the stock firmware does not have. Everything runs locally on the printer: open `http://<printer-ip>/` from any browser on your LAN (PC, Mac, Linux, Android, iOS) — zero cloud required.

> [!NOTE]
> **Work in Progress — Elegoo Mars 5 Ultra Support:** Native support for **Mars 5 Ultra Rev A (`V1.4.3`) and Rev B (`V1.5.1B`)** has been ported and binary-verified in `main` (7" 9K `8520×4320` RLE pipeline, CS1237 40 Hz force tap, `165 mm` Z/vat Flex Plate defaults, CPU busy-loop patch, and 100% `chitu` signature verification). Public release packages and Windows Builder support for Mars 5 Ultra will follow after live print validation.

> **Not affiliated with, endorsed, or supported by Elegoo.** This repository contains **no Elegoo binaries** — every CFW image is built locally from your own printer's stock firmware. Use at your own risk (`GPL-3.0-or-later`, no warranty). Read **[Safety](#safety)** before flashing.

---

## Quick Start — Windows App (Recommended for Saturn 4 Ultra 12K & 16K)

Download **`Saturn4Ultra-CFW-Builder.exe`** from the [**Latest GitHub Release**](https://github.com/Patrykvel/saturn-4-Ultra-12K-16K-CFW/releases/latest):

![Saturn 4 Ultra CFW Builder (Windows)](docs/screenshots/windows_builder.jpg)

1. Run **`Saturn4Ultra-CFW-Builder.exe`** and enter your printer's IP address (or click **Auto-Discover LAN**).
2. Click **Connect & Check** — the app performs a read-only probe of your printer's model, board revision, and stock firmware version.
3. Click **Download Stock & Build CFW** — it downloads and verifies your printer's own cached stock firmware (saving a backup copy on your PC) and builds a verified, customer-volume-only `ChituUpgrade.bin` in seconds. *(Offline mode is also available via **Local Stock .bin…**.)*
4. Insert a **FAT32** USB stick, select it in the app, and click **Copy to USB & Verify MD5** — the app writes `ChituUpgrade.bin`, flushes buffers, and reads the file back from the USB stick to guarantee a 100% MD5 match.
5. Safely eject the USB stick, flash it on the printer, unplug the stick, and perform a **full physical power cycle** (power switch OFF, then ON).
6. Open `http://<printer-ip>/` in your browser. **Initial password:** `saturn4` — change it immediately under **Account → Change password**.

*(If a brand-new printer has never run an official Wi-Fi OTA update yet and has no cached stock image on eMMC, run an official OTA update from the printer screen first, or use **Local Stock .bin…** with the official image for your exact revision.)*

### Updating CFW Over Wi-Fi (Already on CFW)

Once CFW is installed, you no longer need a USB stick for updates:

1. Download **`cfw_update_<your_target>.tar.gz`** (~270 KB) from the [**Latest GitHub Release**](https://github.com/Patrykvel/saturn-4-Ultra-12K-16K-CFW/releases/latest).
2. In the printer WebGUI, open **Settings → Update CFW…** and select the `.tar.gz` file.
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

## Features

All features are controlled from the web dashboard at `http://<printer-ip>/` (viewing is open on your LAN; any setting change requires your printer password). Every print-altering feature starts **OFF by default** so a fresh install behaves like stock until you enable what you want.

### Print Controls (Web Dashboard)

#### Resin & Heating
* **Resin mixing** — Automated Z-axis build-plate stirring cycle before printing (configurable duration and Z travel range, e.g. `10 min · Z 3–33 mm`) to remix settled pigments on all supported printers (`16K`, `12K`, and `Mars 5 Ultra`).
* **Vat heating** *(Saturn 4 Ultra 16K only)* — Pre-heat the resin vat before printing and maintain target resin temperature during prints, including *Wait & Heat*.

#### Exposure & Resin Profiles
* **Manual Exposure** — Override bottom and normal layer exposure times before a print or safely **live mid-print** without re-slicing.
* **Resin profiles** — Save and switch reusable per-resin, per-layer-thickness profiles (storing exposure times and optional bottom/normal **max wait before print**, decoupling wait times from sliced files; accepts both `.` and `,` decimals).
* **Multi Exposure** — Run 4 independent UV exposure times per screen quadrant in a single calibration print across `15120×6230` (16K), `11520×5120` (12K), and `8520×4320` (Mars 5 Ultra 9K) panels.

#### Cooling
* **Smart UV / Cooling Fan** — Manual UV cooling fan controller (`20–100%` while printing, `0%` idle) driven at **25 kHz ultrasonic PWM** on SoC-PWM boards (`12K` & `Mars 5 Ultra`) to eliminate 200 Hz PWM whine, with automatic `100%` spin-up kickstart, post-print auto-off, and a 10 s idle test mode (`OFF` = stock `100%`).

#### Tilt, Wait & Closed-Loop Peel Automation
* **Tilt Custom Speed & Quiet Tilt PWM** — Independent two-stage tilt release and return speeds (`deg/s`) for the first `N` base/transition layers vs. normal layers, active in **both Normal and Fast print modes**, plus a fix for stock two-stage release/return behavior, a tilt-move test tool, and an opt-in **Quiet Tilt PWM** toggle (`PWM_FREQ 1 → 0`, `~31 kHz` StealthChop) to eliminate standstill hiss and motion resonance.
* **Dynamic Wait** — Monitors live strain-gauge force after Z retraction and starts UV exposure as soon as resin squeeze-out settles below your force-change threshold (e.g. `g` over `s`, down to `0.6 s` minimum wait), with a layer-`N` split for bottom vs. normal layers and *gauge sync*.
* **Dynamic Lift** — Closed-loop peel-force speed control (Normal and Fast modes): starts safely at the lowest speed (`10 °/s`) and ramps up (`+5%`) while peak peel force stays below your limit or steps down (`−20%`) on heavy pulls. Shares the unified **Option A** separation detector with Dynamic Tilt.
* **Dynamic Tilt** — Adaptive tilt-angle shortening sharing the **unified separation detector** with Dynamic Lift: once peel separation (`Sep°`) is confirmed (`Peel rebound 10–80%`, default `35%`, with per-printer build-plate buoyancy filtering + optional 3-mode Geometry Gate `Off` / `Multi-part` / `Always`), Dynamic Lift accelerates to fast speed and Dynamic Tilt brakes smoothly at `max(Gate°, Sep° + Follow-through°)` (default `+12°`, with a secondary-pull guard). Logs every layer and live config to `peel_log.csv` (1-click download in the UI).
* **Slow Layers & Beep Alert** — Mark specific layer ranges per print file (e.g. heavy cross-sections or support transitions) to drop automatically to slow tilt speeds, with an optional audible beep before slow layers begin.

### Monitoring, Dashboard & Safety

| Area | Capabilities |
|---|---|
| **Live Layer Preview** | Real-time preview of the active layer in the Status card (streaming SPI RLE downsampler, zero extra flash wear), **Layer / 3D** toggle, full-plate zoom modal, exact lit cross-section area (`cm²` & `%`), exposure tooltip, and live layer cycle time |
| **Force & Telemetry** | Live build-plate force (`g`), per-print CSV job logs, calibration wizard, auto-tare, peel peak & separation angle per layer (`16K` UART `/dev/ttyS1` ~5 Hz; `12K` & `Mars 5 Ultra` `/dev/cs1237_device` 40 Hz with spike filter), Z-axis height monitor |
| **Camera & Large Uploads** | On-demand live camera relay (`sgcam`, RTSP → fragmented MP4, zero CPU when closed) and 64-bit **>2 GB** dashboard file upload (`.ctb` / `.goo`) |
| **Setup & Tuning** | CPU busy-loop patch (`patch_cpu.py`, idle/print UI sleep control + low-resin resume fix), per-model **Flex Plate (`+3.0 mm`)** compensation, Wait Times Testing wizard, machine-settings CRC editor & rolling backups, full settings snapshots & per-file profiles |
| **Operations & Recovery** | Standalone Windows CFW Builder (`.exe`), Wi-Fi **WebGUI CFW updater** (`Settings → Update CFW…`), opt-in **Telnet (port 23)** toggle in Developer (`OFF` by default), print alert pop-ups, *Return to stock firmware* button, per-module kill switches |

Full end-user manual (with screenshots): [`docs/user_manual.html`](docs/user_manual.html).

---

## Dashboard Screenshots

The dashboard in the dark theme (default) and the light theme, during a print with the live camera view enabled:

![Dashboard, dark theme](docs/screenshots/dashboard_dark.png)

![Dashboard, light theme](docs/screenshots/dashboard_bright.png)

---

## Safety

* **Customer-volume-only:** Only the `/customer` UBI volume is replaced. Bootloader (`CIS`, `IPL`, `IPL_CUST`, `U-Boot`), partition layout, kernel, and `rootfs` stay 100% stock (`tools/pack.py` refuses to touch boot-critical chunks).
* **Never open the printer or touch UART / JTAG / NAND.** The official USB firmware update is the sole entry and recovery path. Always keep your printer's original stock `ChituUpgrade.bin` backup on hand.
* **Never cross-flash between printer models (`S4U 16K`, `S4U 12K`, `Mars 5 Ultra`) or between `Rev A` and `Rev B`.**
* **Always verify MD5 on the USB stick before flashing:** U-Boot's `crccheck` is a no-op, so a corrupt FAT32 copy can break `/customer`. Compare the file on the USB stick against `out/<name>/MD5SUMS` (or use the Windows app's **Copy to USB & Verify MD5**).
* **Always perform a full physical power cycle after flashing or updating `libsgtap.so`** (power switch OFF, wait a few seconds, then ON) — a soft reboot causes a false strain-gauge self-check warning.
* **Telnet (port 23) is OFF by default** and can be toggled anytime from the **Developer** card (protected by your password). Keep the printer on a trusted LAN (stock `chitu` serves read-only files on `:3030` without authentication).
* **Return to stock:** Use **Settings → Return to stock firmware** (verifies the cached stock image on eMMC and sets `EMMCUpgradeEnable=1` for U-Boot recovery), or flash your stock `ChituUpgrade.bin` via FAT32 USB stick.

---

## Adding Another Printer or Board Revision

Have an Elegoo printer or firmware revision that isn't in [`tools/targets.py`](tools/targets.py) yet? **Do not flash an image built for another target.**

1. **Using the Windows App (easiest):** Run `Saturn4Ultra-CFW-Builder.exe` → **Connect & Check** → click **Dump Stock Firmware & Report (for Porting)** (100% read-only) and open a [GitHub Issue](https://github.com/Patrykvel/saturn-4-Ultra-12K-16K-CFW/issues) with `board_report_*.txt`.
2. **Command line / Forking:** Run the read-only survey tool in [`board-report/`](board-report/) and follow the step-by-step porting guide in **[`docs/printers/README.md`](docs/printers/README.md)**.

---

## Architecture & Building from Source (Linux / WSL2)

### Repository Structure
* `mods/src/sgtap/` — **`libsgtap.so`** (`LD_PRELOAD` hook library for `chitu`) + **`sgcam`** (RTSP → fMP4 camera relay). All printer-specific addresses, struct offsets, `SG_*` hardware capability flags, and startup machine-code signatures live in [`sgaddr.h`](mods/src/sgtap/sgaddr.h) (feature modules contain zero model `#ifdef`s) and are verified across all 6 stock binaries (`1,312/1,312` words) by `tools/analysis/check_addrs.py`.
* `mods/customer/` — Overlay merged into `/customer`: `app0.sh`, `mod/hook.sh`, `mod/www/index.html`, `mod/sgwebd.tcl`, `mod/cfw_update.sh`, `mod/machlib.tcl`, `mod/machguard.tcl`, `mod/TARGET`, and `mod/stock_restore.sh`.
* `tools/` — `targets.py` (6-target registry & detector), `fetch_stock.py`, `unpack.py`, `pack.py`, `build_volume.py`, `patch_cpu.py`, `build_mod.sh`, `analysis/check_addrs.py`, and `win_builder/`.
* `docs/` — [`ARCHITECTURE.md`](docs/ARCHITECTURE.md) (system overview & full doc index), [`BUILDING.md`](docs/BUILDING.md), **[`printers/`](docs/printers/README.md)** (per-printer specs & Feature Impact Map), and `docs/*.txt` (subsystem reverse-engineering notes).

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

---

## License

`GPL-3.0-or-later`, see [`LICENSE`](LICENSE). This modification is an independent work loaded alongside Elegoo's proprietary application and contains no Elegoo code or assets.
