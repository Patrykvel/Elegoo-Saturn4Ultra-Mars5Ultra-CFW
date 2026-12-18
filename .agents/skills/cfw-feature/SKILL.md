---
name: cfw-feature
description: >-
  Cross-layer checklist and engineering constraints for adding or modifying CFW
  features spanning C (mods/src/sgtap/), Jim Tcl (sgwebd.tcl), modular WebGUI
  (mods/src/www/), and all 6 printer targets. Use when implementing a new feature,
  command, setting, or UI card in this repository.
---

# CFW Cross-Layer Feature Checklist

Use this workflow whenever a change touches C modules (`mods/src/sgtap/`), `sgwebd.tcl`, or the dashboard (`mods/src/www/`).

## 1. Pre-Flight Architecture Check

1. Read `docs/printers/README.md` (6-target `SG_*` capability matrix and Feature Impact Map) before designing or editing any hardware, C, or UI feature.
2. Never put printer-model `#ifdef`s in feature modules (`sgheat.c`, `sgweb.c`, `sgpeel.c`, `sgtilt.c`, `sglayer.c`, `sgdisp.c`, etc.). Gate behavior strictly on `SG_*` capability macros defined in `mods/src/sgtap/sgaddr.h` (e.g., `SG_HAS_HEATER`, `SG_GAUGE_CS1237`, `SG_UV_PWM_FPGA`, `SG_Z_MAX_MM`, `SG_PEEL_PEAKMIN`).
3. Never read `mods/customer/mod/www/index.html` in full — edit the modular sources under `mods/src/www/{css,html,js}/` and assemble via `python3 tools/build_www.py`.

## 2. Native C Layer (`mods/src/sgtap/`)

For any new patch point or `sg*.c` module follow the `sgtap-module-safety` skill (full checklist); for host tests see `host-tests`.

- **ABI & libc (`glibc 2.28`):**
  - Compiled with `-std=gnu11 -U_TIME_BITS -U_FILE_OFFSET_BITS -nostdlib -Wl,-z,defs`.
  - **Never use** `strtol`, `strtoull`, `atoi`, `sscanf`, or `scanf` (GCC 15 maps them to `__isoc23_*`, absent in `glibc 2.28`). Use existing helpers in `sgtap.c` / `sgweb.c`.
  - Keep 32-bit `time_t` and `off_t` compatibility; zero compiler warnings.
- **Process & Patch Safety:**
  - `chitu` daemonizes (`fork` + `setsid`) and spawns commands with `vfork`. Never start worker threads at library init — start them from the writer tick, once per process.
  - Any new memory patch point must be addressed via `sgaddr.h` across all 6 targets, validated with a fixed `*_sig[]` word table at startup, and verified with `python3 tools/analysis/check_addrs.py`.
- **Command & Telemetry Wiring (`sgweb.c`):**
  - Expose new state in `/tmp/sgweb/live.json` (watch buffer sizes; `live.json` is emitted at 4 Hz).
  - Add command parsing in `sgweb.c` and guard unsafe actions (idle/homed/printing checks as appropriate).

## 3. Helper Daemon (`mods/customer/mod/sgwebd.tcl`)

- Every new write command sent from the dashboard to `:8080` **must** be added to the command whitelist in `mods/customer/mod/sgwebd.tcl`.
- Validate parameters in Tcl as well as C; keep Jim Tcl 0.80 syntax compatible.

## 4. Modular WebGUI (`mods/src/www/`) & Design System (`GUI_STYLE.md`)

- **Strict Design System (`GUI_STYLE.md` + `mods/src/www/css/00_design_system.css`):**
  - Read `GUI_STYLE.md` before creating or editing any WebGUI tab, card, dialog, or control. **Overview** is the single visual Source of Truth.
  - **Zero ad-hoc styles:** never invent hex/rgb/rgba colors, custom margins, border-radii, font sizes, or one-off component classes — exclusively use `var(--*)` tokens and existing classes (`.card`, `.cal-head`, `.sg-cap-grid`, `.sg-cap`, `.sg-cap-row`, `.sg-step`, `.sg-section-bar`, `.btn`, `.hsw`, `.hmpill`, `.dlpill`, `.seg`, `dialog`) so Dark + Warm Sand Light themes and mobile/2K/4K responsive scaling (no CSS `zoom`) stay consistent. Ask explicit user approval before introducing any new token or primitive.
  - **Numeric parameters:** always use unified `[ − | value | + ]` `.sg-step` capsules inside `.sg-cap` or `.sg-cap-row` (regular `font-weight: 400`, `var(--ink)`).
  - **Top-of-card placement:** toggleable or button-activated features must sit at the **top of their card** (directly below the card header, above sub-tabs and collapsible drawers).
- **Modular sources & safety:**
  - Edit `mods/src/www/css/*.css`, `mods/src/www/html/*.html`, `mods/src/www/js/*.js` (never edit generated `mods/customer/mod/www/index.html` directly).
  - Controls that perform writes must be disabled when logged out (wire into `WRITE_SEL` / `WRITE_CARDS` in `03_api.js`).
  - Hide controls for absent hardware capabilities (e.g., heater controls when `has_heater == 0`).
  - **Mandatory `#sgtip` tooltips:** every new feature, toggle, button, or setting must have a descriptive tooltip entry in `FEATURE_TIPS` (`mods/src/www/js/11_cards_ux.js`).
- **JS globals & pitfalls (`/learn`):**
  - Use `curStatus()`, `heat()`, `wait()`, and `snap` for live state — there is **no** global `live` variable.
  - Use `window.SG_TARGET` (`{tid, name, lcdW, lcdH, zMax, mmW, mmH, mirx, miry}`) and `window.SG_VERSION` for target/version metadata.
  - Always guard native `<dialog>` opens with `if (!dlg.open) dlg.showModal();`.
- Rebuild and verify no duplicate element IDs (sandboxed, ~0.2 s):
  ```bash
  python3 tools/build_www.py && md5sum mods/customer/mod/www/index.html
  ```

## 5. Verification

1. Verify WebGUI assembly & duplicate IDs (sandboxed; note `node` and host `gcc` are not installed on this machine):
   ```bash
   python3 tools/build_www.py --check
   ```
2. Run address/signature verification if `sgaddr.h` or `*_sig[]` changed (sandboxed):
   ```bash
   python3 tools/analysis/check_addrs.py
   ```
3. **During iteration / live-deploy on `s4u12k_revB`:** build **ONLY** the owner's target (sandboxed, ~3 s):
   ```bash
   WORK=work/s4u12k_v154B AA=1 tools/build_sgtap.sh
   ```
   Only run the 6-target `AA=1` fleet cross-build when explicitly preparing a release or multi-target verification (skip `AA=0` unless `sgnoaa.c` changed):
   ```bash
   for W in work/s4u16k_v159 work/s4u16k_v157B work/s4u12k_v153 work/s4u12k_v154B work/m5u_v143 work/m5u_v151B; do
     WORK="$W" AA=1 tools/build_sgtap.sh || exit 1
   done
   ```
4. Follow the `live-deploy` skill to test on `192.168.1.42` before committing or releasing, and update `STATUS.md` (max 80 lines) when finishing the task.
