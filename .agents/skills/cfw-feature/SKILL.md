---
name: cfw-feature
description: Cross-layer checklist for CFW features spanning mods/src/sgtap/, sgwebd.tcl, mods/src/www/, and all 6 printer targets.
---

# CFW Cross-Layer Feature Checklist

Use when a change touches C modules (`mods/src/sgtap/`), `sgwebd.tcl`, or the dashboard (`mods/src/www/`).

## 1. Pre-Flight

1. Read `docs/printers/README.md` (`SG_*` capability matrix and Feature Impact Map) before designing any hardware, C, or UI feature.
2. Never use printer-model `#ifdef`s in feature modules — gate behavior strictly on `SG_*` macros from `mods/src/sgtap/sgaddr.h`.
3. Never read generated `mods/customer/mod/www/index.html` in full — edit `mods/src/www/{css,html,js}/` and rebuild via `python3 tools/build_www.py`.

## 2. Native C Layer (`mods/src/sgtap/`)

Follow the `sgtap-module-safety` skill for any patch point or new `sg*.c` module (and `host-tests` for unit tests). Keep `glibc 2.28` ABI (no `strtol`/`strtoull`/`atoi`/`sscanf`/`scanf`, 32-bit `time_t`/`off_t`, zero warnings) and fork/vfork safety (start threads only from the writer tick).

- **Telemetry & Commands (`sgweb.c`):** expose new state in `/tmp/sgweb/live.json` (4 Hz, watch buffer sizes) and guard unsafe actions (idle/homed/printing checks).

## 3. Helper Daemon (`mods/customer/mod/sgwebd.tcl`)

- Add every new write command sent to `:8080` to the command whitelist in `sgwebd.tcl`.
- Validate parameters in Tcl as well as C; stay compatible with Jim Tcl 0.80.

## 4. Modular WebGUI (`mods/src/www/`)

- **Design system:** read `GUI_STYLE.md` and `mods/src/www/css/00_design_system.css` before editing UI. Overview is the Source of Truth — use `var(--*)` tokens and existing classes only (no ad-hoc colors/margins/radii/CSS `zoom`). Ask before adding new tokens or primitives.
- **Controls:** numeric inputs use `.sg-step` inside `.sg-cap` / `.sg-cap-row`; toggleable features sit at the top of their card; write controls join `WRITE_SEL` / `WRITE_CARDS` in `03_api.js`; hide absent hardware controls (e.g. `has_heater == 0`).
- **Tooltips:** every new feature/toggle/button/setting requires a descriptive `#sgtip` entry in `FEATURE_TIPS` (`mods/src/www/js/11_cards_ux.js`).
- **JS globals & pitfalls:** use `curStatus()`, `heat()`, `wait()`, and `snap` (there is no global `live`); read target/version from `window.SG_TARGET` and `window.SG_VERSION`; guard modal opens with `if (!dlg.open) dlg.showModal();`.

## 5. Verification

1. WebGUI assembly & duplicate ID check: `python3 tools/build_www.py --check`
2. Signature check (if `sgaddr.h` or `*_sig[]` changed): `python3 tools/analysis/check_addrs.py`
3. Iteration build (**owner's target only**, ~3 s): `WORK=work/s4u12k_v154B AA=1 tools/build_sgtap.sh`  
   6-target `AA=1` cross-build only for a release or explicit multi-target verification (skip `AA=0` unless `sgnoaa.c` changed).
4. Live-deploy via `live-deploy` skill (approval required) and update `STATUS.md` (one line).
