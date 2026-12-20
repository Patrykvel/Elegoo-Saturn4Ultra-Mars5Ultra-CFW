---
name: gui-consistency
description: Offline-first UI/UX audit and design-system workflow for mods/src/www/ (tokens, reflow, dark/warm-sand light theme, tooltips).
---

# WebGUI Consistency & UX Skill

Use when improving layout, visual polish, spacing, contrast, or responsiveness in `mods/src/www/`. This project runs **offline vanilla HTML/CSS/JS** compiled by `python3 tools/build_www.py` — never introduce React, Tailwind, CDNs, external fonts, or CSS `zoom`.

## 1. Source of Truth & Baseline

1. Read `GUI_STYLE.md` and `mods/src/www/css/00_design_system.css` before editing. The **Overview** tab is the visual Source of Truth.
2. Run the audit script before and after edits to track drift numerically:
   ```bash
   python3 tools/audit_gui.py
   ```
   Use `--detail` when locating specific raw colors or overrides.
3. Never read generated `mods/customer/mod/www/index.html` in full — edit only `mods/src/www/{css,html,js}/`.

## 2. Hard Design-System Rules

- **Colors:** Use `var(--*)` tokens from `00_design_system.css`. Never add raw `#hex` or `rgba()` values in `01_base.css`, `02_cards.css`, `03_layout.css`, HTML, or JS. Verify both Dark (default) and Light (`:root[data-theme="light"]`, Warm Sand).
- **Scale:** Map typography to `--fs-xs` / `--fs-label` / `--fs-sm` / `--fs-base` / `--fs-val` / `--fs-title` / `--fs-status` / `--fs-hero` and radii to `--r-xs` / `--r-ctl` / `--r-tile` / `--r-md` / `--r-card` / `--r-pill`. Avoid off-scale values (`12.5px`, `17px`, `7px`, `11px`).
- **Spacing & Inline Styles:** Use `--sp-*` tokens and reusable layout classes instead of repeated `style="margin-top: ..."` attributes in HTML/JS.
- **Ask before adding tokens:** Do not invent new colors, surface levels, or one-off components without explicit user approval; when approved, define them in `00_design_system.css` and document them in `GUI_STYLE.md`.

## 3. UX & Structural Checks (Per Card / Tab)

1. **Hierarchy:** One clear primary state per card (`.cal-head` → `.label` + `.status` / `?` button). Toggleable features sit **at the top of the card** above drawers and sub-tabs.
2. **Controls:** All numeric inputs use `.sg-step` inside `.sg-cap` or `.sg-cap-row` (regular-weight tabular digits, no native spinners).
3. **States:** Every interactive element must show distinct `hover`, `focus-visible`, `active`, and `disabled` states using tokens (no silent grey-on-grey).
4. **Reflow:** Verify zero horizontal overflow at `360px` (mobile), `900px` (tablet), `1280px` (desktop), and wide `>= 1920px` monitors using fluid containers (`.sg-cap-grid`, `.sg-stack`, `flex-wrap: wrap`, `min-width: 0`).
5. **Tooltips:** Every new feature, switch, or control needs a `#sgtip` entry in `FEATURE_TIPS` (`mods/src/www/js/11_cards_ux.js`).
6. **Hardware Gating:** Keep absent-hardware controls hidden (e.g. `has_heater == 0` on 12K).

## 4. Safe Iteration Loop

1. Work on a single scoped slice per commit (e.g., tokens & undefined vars → one CSS file → one tab's HTML inline styles).
2. Verify build & duplicate DOM IDs:
   ```bash
   python3 tools/build_www.py --check
   python3 tools/audit_gui.py
   ```
3. Never touch `libsgtap.so` or `sgwebd.tcl` during pure UI refreshes; deploy only `www/` files via the `live-deploy` skill after user approval (no printer power cycle needed for pure WebGUI updates).
