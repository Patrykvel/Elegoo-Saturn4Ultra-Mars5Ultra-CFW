---
name: gui-consistency
description: Offline-first UI/UX audit and design-system workflow for mods/src/www/ (tokens, reflow, dark/warm-sand light themes, mobile dock/camera, tooltips).
---

# WebGUI Consistency & UX Skill

Use when improving layout, visual polish, spacing, contrast, or responsiveness in `mods/src/www/`. This project runs **offline vanilla HTML/CSS/JS** compiled by `python3 tools/build_www.py` and minified via `tools/minify_www.py --gz-stub` (`esbuild` + gzip → `app.gz.bin` for `/customer` flash budget) — never introduce React, Tailwind, CDNs, external fonts, or CSS `zoom`.

## 1. Source of Truth & Baseline

1. Read `GUI_STYLE.md` and `mods/src/www/css/00_design_system.css` before editing. The **Overview** tab is the visual Source of Truth.
2. Run the audit script before and after edits to track drift numerically:
   ```bash
   python3 tools/audit_gui.py
   ```
   Use `--detail` when locating specific raw colors or overrides.
3. Never read generated `mods/customer/mod/www/index.html` in full — edit only `mods/src/www/{css,html,js}/`.

## 2. Hard Design-System Rules

- **Colors & Glass:** Use `var(--*)` frosted-glass and semantic tokens from `00_design_system.css` (`--glass-card`, `--glass-card2`, `--glass-pill`, `--glass-spec-soft`, `--canvas-bg`). Never add raw `#hex` or `rgba()` values in `01_base.css`, `02_cards.css`, `03_layout.css`, HTML, or JS. For Canvas 2D alpha fills, use `SGChartFx.rgba(col, a)` so every theme (Midnight, Carbon, Graphite, Glass Light, Warm Paper, Warm Sand) renders cleanly.
- **Scale:** Map typography to `--fs-xs` / `--fs-label` / `--fs-sm` / `--fs-base` / `--fs-val` / `--fs-title` / `--fs-status` / `--fs-hero` (and `SGChartFx.fontPx()` on Canvas) and radii to `--r-xs` / `--r-ctl` / `--r-tile` / `--r-md` / `--r-card` / `--r-pill`. Avoid off-scale values (`12.5px`, `17px`, `7px`, `11px`).
- **Spacing & Inline Styles:** Use `--sp-*` tokens and reusable layout classes instead of repeated `style="..."` attributes in HTML/JS.
- **Ask before adding tokens:** Do not invent new colors, surface levels, or one-off components without explicit user approval; when approved, define them in `00_design_system.css` and document them in `GUI_STYLE.md`.

## 3. UX, Chart & Structural Checks (Per Card / Tab)

1. **Hierarchy & Headers:** One clear primary state per card (`.cal-head` → `.label` + `.status` / `.dlpill`). Toggleable features sit **at the top of the card** above drawers and sub-tabs. Every chart/diagram header uses `.label` / `.lvl-vtag` on the left and a `.dlpill` summary badge on the right (`align-items: center`).
2. **Controls & Switches:** All numeric inputs use `.sg-step` inside `.sg-cap` or `.sg-cap-row` (tabular digits, no native spinners). Full-width switches use `.fgrp-box > .tune-row` with `.minw0 > label.tune-title + .sub` and `<label class="hsw hsw-bare">` (never bare `.hsw` inside panels or subtitles nested in `<label data-sgtip><span>`). Use `.seg.full` inside `.lvl-panel` and `.tune-about` for explanation cards.
3. **Telemetry-Studio Charts & SVGs:** Wrap live/preview SVGs in `.tcurve-wrap` (`var(--canvas-bg)`, `contain: layout paint`), use consistent `viewBox` across wizard steps, avoid box-in-box nesting, memoize 4 Hz redraws with `dataset.dkey`/`bkey`, keep `.dw-step` hover highlights **glow-only** (no dimming), use `gradientUnits="userSpaceOnUse"` on vertical SVG lines, and use native SVG `<animate>` (never CSS `opacity` keyframes) inside `backdrop-filter` cards to prevent Chromium flicker. Reuse `SGChartFx` for Canvas charts.
4. **States, Reflow & Mobile/PWA:** Distinct `hover`, `focus-visible`, `active`, and `disabled` states using tokens; zero horizontal overflow from `360px` to `3440px` (`min-width: 0`, `.sg-cap-grid`, `.sg-stack`, `flex-wrap: wrap`). Keep the `< 1024px` bottom glass dock, Live Activity pill, dedicated mobile `Camera` tab (`#camcard` auto-start/stop, `#camfs` Fullscreen API + iOS/PWA viewport fallback, `ManagedMediaSource` camera support), and PWA Wake Lock working cleanly.
5. **Human Copy & Tooltips:** Write clear, plain English labels (no dev jargon like `1..N`, `Bot + Trans`, or outdated `Smart Peel`). Every new feature, switch, or control needs a `#sgtip` entry in `FEATURE_TIPS` (`mods/src/www/js/11_cards_ux.js`) or `data-tip-t`/`data-tip-d` (zero native `title=`).
6. **Hardware Gating:** Keep absent-hardware controls hidden (e.g. `has_heater == 0` on 12K/M5U).

## 4. Safe Iteration Loop

1. Work on a single scoped slice per commit (e.g., tokens & undefined vars → one CSS file → one tab's HTML inline styles).
2. For procedural `.goo` calibration generators in `mods/src/www/js/12_calibration.js`, reuse the shared V3.0 helpers (`buildGooV3Header`, `gooFinalizeRle`, `gooLayerExpo`, `buildGooLayerRec`, `GOO_V3_EOF`) instead of duplicating header/record serialization.
3. Run the one-command WebGUI verification (rebuilds `index.html`, runs `build_www.py --check`, `audit_gui.py --strict`, `minify_www.py --gz-stub` flash size check, duplicate DOM IDs, JS syntax, and `.goo` V3.0 RLE smoke tests across 12K/16K/M5U):
   ```bash
   bash tools/check_www.sh
   ```
   (Pass `--no-build` to verify without rebuilding `index.html`.)
4. Never touch `libsgtap.so` or `sgwebd.tcl` during pure UI refreshes; deploy only `www/` (`app.gz.bin` + stub) via `live-deploy` when explicitly asked (safe even during an active print, and no printer power cycle needed).
