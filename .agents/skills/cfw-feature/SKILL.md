---
name: cfw-feature
description: Cross-layer checklist for CFW features spanning mods/src/sgtap/, sgwebd.tcl, mods/src/www/, and all 6 printer targets.
---

# CFW Cross-Layer Feature Checklist

Use when a change touches C modules (`mods/src/sgtap/`), `sgwebd.tcl`, `sgcam.c`, or the dashboard (`mods/src/www/`).

## 1. Pre-Flight

1. Read `docs/printers/README.md` (`SG_*` capability matrix and Feature Impact Map) before designing any hardware, C, or UI feature.
2. Never use printer-model `#ifdef`s in feature modules — gate behavior strictly on `SG_*` macros from `mods/src/sgtap/sgaddr.h`.
3. Never read generated `mods/customer/mod/www/index.html` in full — edit `mods/src/www/{css,html,js}/` and rebuild via `python3 tools/build_www.py`.

## 2. Native C Layer (`mods/src/sgtap/`)

Follow `sgtap-module-safety` for any patch point or `sg*.c` module, `rle-display-pipeline` for SPI/LCD/RLE modules, and `host-tests` for unit tests. Keep `glibc 2.28` ABI (no `strtol`/`strtoull`/`atoi`/`sscanf`/`scanf`, 32-bit `time_t`/`off_t`, zero warnings) and fork/vfork safety (start threads only from the writer tick).

- **Telemetry & Commands (`sgweb.c`):** expose new state in `/tmp/sgweb/live.json` (4 Hz, watch buffer sizes) and guard unsafe actions (idle/homed/printing checks).
- **Camera relay (`sgcam.c`):** standalone executable (not part of `libsgtap.so`), cross-compiled via `WORK=work/s4u12k_v154B tools/build_sgcam.sh`.

## 3. Helper Daemon (`mods/customer/mod/sgwebd.tcl`)

- Add every new write command sent to `:8080` to the command whitelist in `sgwebd.tcl`.
- Validate parameters in Tcl as well as C; stay compatible with Jim Tcl 0.80.
- **Diagnostic bundle redaction (`/api/diag`):** never leak Wi-Fi SSID/PSK, cloud/RTM user IDs, or Agora tokens/licenses. If touching `/api/diag` or `redact_sed`, update and run `python3 -m unittest tools/test_diag_redaction.py`.
- **Resin Profiles v2 (`#sgprof 2`):** any new per-resin parameter must be wired into `#sgprof 2` save/load/diff across `sgwebd.tcl` and `mods/src/www/js/05_settings.js`.

## 4. Modular WebGUI (`mods/src/www/`)

- **Design system:** read `GUI_STYLE.md` and `mods/src/www/css/00_design_system.css` before editing UI (see also `gui-consistency`). Overview is the Source of Truth — use `var(--*)` tokens and existing classes only (no ad-hoc colors/margins/radii/CSS `zoom`). Ask before adding new tokens or primitives.
- **Controls:** numeric inputs use `.sg-step` inside `.sg-cap` / `.sg-cap-row`; toggleable features sit at the top of their card; write controls join `WRITE_SEL` / `WRITE_CARDS` in `03_api.js`; hide absent hardware controls (e.g. `has_heater == 0`).
- **Tooltips:** every new feature/toggle/button/setting requires a descriptive `#sgtip` entry in `FEATURE_TIPS` (`mods/src/www/js/11_cards_ux.js`).
- **JS globals, `esbuild` & `/customer` budget:** use `curStatus()`, `heat()`, `wait()`, and `snap` (there is no global `live`); read target/version from `window.SG_TARGET` and `window.SG_VERSION`; guard modal opens with `if (!dlg.open) dlg.showModal();`. Packaged builds run `tools/minify_www.py --gz-stub` (`esbuild` + gzip → `app.gz.bin` ~189 KB on ~828 KB free `/customer`), so keep JS/CSS `esbuild`-safe and lean.
- **JS file map (`mods/src/www/js/`):** `01_core` boot/theme/nav · `02_chart` `SGChartFx` & Overview force chart · `03_api` SDCP WS & `:8080` auth/write · `04_heat_wait` Heat/Mix & Dynamic Wait · `05_settings` Settings & `#sgprof 2` Resin Profiles · `06_sys_tilt` System meters, Tilt, Dynamic Lift/Tilt, Vat Guard · `07_anti_warp` Anti-Warp settings & flatness test UI · `07_expo_flex` Exposure, EFC, XY, Flex Plate, UV Fan · `08_layout_cal` Layout, Force Sensor cal, Camera (`#camcard`/`#camfs`) · `09_files_hist` Files & Print History · `10_mach_ui` Machine settings & UI sleep · `11_cards_ux` Cards UX & `FEATURE_TIPS` · `12_calibration` Exposure Studio & shared `.goo` V3.0 helpers (`buildGooV3Header`, `gooFinalizeRle`, `gooLayerExpo`, `buildGooLayerRec`, `GOO_V3_EOF`) · `13_telemetry` Telemetry Studio charts · `14_leveling` Calibration Hub sub-tabs & Bed Leveling wizard.

## 5. Verification

1. WebGUI build, duplicate DOM IDs, JS syntax, design audit (`--strict`), `gz-stub` size & `.goo` V3.0 RLE smoke tests:
   ```bash
   bash tools/check_www.sh
   ```
2. Signature check (if `sgaddr.h` or `*_sig[]` changed): `python3 tools/analysis/check_addrs.py`
3. Host tests for any touched algorithm/redaction (`sgdltest`, `sgpeeltest`, `sgefctest`, `sgxytest`, `test_diag_redaction.py` — see `host-tests`).
4. Iteration build (**owner's target only**, ~3 s): `WORK=work/s4u12k_v154B AA=1 tools/build_sgtap.sh` (and `tools/build_sgcam.sh` if `sgcam.c` changed).  
   6-target `AA=1` cross-build only for a release or explicit multi-target verification (skip `AA=0` unless `sgnoaa.c` or `#ifdef SGTAP_AA` changed).
5. Update `STATUS.md` (one line). **Do not ask whether to deploy to the printer** (`AGENTS.md` #6; deploy only when explicitly requested, via `live-deploy`).
