# GUI Design System & Style Rules (`GUI_STYLE.md`)

> **Single Source of Truth:** the **Overview** tab (`mods/src/www/html/01_header.html`, `02_status.html`, `#forcecard` in `04_force.html`) and the shared design-system stylesheet **[`mods/src/www/css/00_design_system.css`](mods/src/www/css/00_design_system.css)**.

---

## HARD RULE — ZERO AD-HOC STYLES

1. **No inventing styles:** When adding new tabs, cards, controls, or editing existing views, it is **strictly forbidden** to invent new colors (hex/rgb/rgba), margins, border-radii, font sizes, or one-off component classes.
2. **Overview & `00_design_system.css` blocks only:** Every new or refactored view MUST be built exclusively from the CSS tokens (`var(--*)`) and component classes defined in this document and in `mods/src/www/css/00_design_system.css`.
3. **Global change propagation:** Any change to a token (surface, border, radius, button, parameter capsule) in `00_design_system.css` must propagate automatically across the **entire interface** — components must never override tokens with hardcoded local values.
4. **Ask before extending the system:** If a new feature genuinely requires a new token, color, variant, or UI building block not listed below, **you MUST inform the user and obtain explicit approval first**, then add the new block to `00_design_system.css` and document it in `GUI_STYLE.md`.
5. **Dynamic responsiveness (Reflow-Safe):** Every view MUST scale automatically from narrow phones (`360 px`) to 4K monitors (`3440 px`, without CSS `zoom`). Adding or removing any option, capsule, or card MUST NOT break the grid or cause horizontal overflow — always use fluid containers (`.sg-cap-grid`, `.sg-stack`, `flex-wrap: wrap`, `minmax(0, 1fr)`).
6. **Top-of-card placement for toggleable / button-activated features (`/learn`):** New features activated by a switch or toggle button (e.g., `Quiet Tilt PWM`, `Z Single Rise`, `Auto-Slow on area jump`) MUST be placed **at the very top of their card** (directly below the card header / top control bar, above sub-tabs and collapsible parameter drawers) so they are immediately visible and reachable without scrolling.
7. **Mandatory `#sgtip` tooltips (ZERO native `title=` attributes):** Every tooltip in the WebGUI MUST use `#sgtip` (`FEATURE_TIPS` in `mods/src/www/js/11_cards_ux.js`, `window.sgSetTip(...)`, or `data-tip-t` / `data-tip-d`). Native browser `title="..."` / `.title = ...` tooltips are strictly forbidden (checked by `tools/audit_gui.py`).

---

## 1. Color Palette (Midnight = Default, Carbon, Graphite, Warm Paper, Warm Sand)

Always use CSS variables from `00_design_system.css`. Available themes via `:root[data-theme="..."]` (selected from the `#themebtn` popover picker): **Midnight** (default), **Carbon** (`carbon`), **Graphite** (`obsidian`, neutral achromatic soft-dark without green container fills, natural green force curve), **Warm Paper** (`silver`, warm matte alabaster mid-light without green container fills, natural green force curve), and **Warm Sand** (`light`).

### Surfaces & Borders
| Token | Dark (default) | Light (Warm Sand) | Usage |
|---|---|---|---|
| `--bg` | `#0b0e14` | `#e6decb` (+ warm sand gradient `160deg, #eee7da -> #dad0bc`) | Page background |
| `--card` | `#121721` | `#f3ede0` (warm parchment, zero harsh `#fff`) | Card background (`.card`), dialogs, `.navtabs` bar |
| `--card2` | `#181f2c` | `#e9e1d0` | Nested surface: KPI tiles `.stat`, capsules `.sg-cap`, rows `.frow`, `.seg` track |
| `--fill1` | `#1b2230` | `#dfd5c2` | Progress/meter tracks (`.meter`, `.prog`), neutral pills |
| `--input` | `#0e1217` | `#efe8da` | Recessed text/select input background |
| `--input2` | `#0a0d11` | `#e6dcc9` | Deep input / code / preview surface |
| `--line` / `--cardbd` | `#232b3b` | `#cfc4ae` | Standard `1px solid` border for cards, tiles, dividers |
| `--bd2` | `#2a3240` | `#c4b89f` | Inner control border (`.sg-step`, `dialog`) |
| `--bd3` | `#384354` | `#b2a48a` | Hover / focus border |

### Text Hierarchy
| Token | Dark | Light | Usage |
|---|---|---|---|
| `--ink` | `#eef2f6` | `#262119` | Primary text, KPI values, titles, active labels, capsule numbers |
| `--ink2` | `#a9b4c4` | `#52493b` | Secondary text, card headers `.cal-head .label`, inactive tab labels |
| `--muted` | `#8b96a8` | `#726756` | Descriptions (`.sub`), small labels (`.label`), capsule units |

### Interactive Controls & Semantic Accents
| Role | Tokens (Dark) | Usage |
|---|---|---|
| **Neutral button** | `--btnbg` `#1a2230`, `--btnhov` `#232e42`, `--btnbd` `#2d394e` | Standard `.btn`, `−`/`+` buttons in `.sg-step-btn` |
| **Active tab / selection** | `--amberbg` `#33240f`, `--amberbd` `#b47418`, `--ambertxt` `#fbbf24` | Active `.navtabs` tab, active `.seg button.on`, active `.pc-step.on` |
| **ON / Success / Primary** | `--gfill` `#22c55e`, `--gtxt` `#4ade80`, `--onbg` `#122b1d`, `--onbg3` `#153121`, `--gbd` `#4ade8055` | `.btn.primary`, active switches (`--swon`), green `.dot.ok`, progress fills |
| **Warning / Attention** | `--warn` `#f59e0b`, `--warnbg` `#271f0e`, `--cbg` `#362712` | Warnings, edited states (`EDITED`) |
| **Error / Stop / Danger** | `--bad` `#ef4444`, `--dangerbg` `#3b181b`, `--errtxt` `#fca5a5` | `.btn.danger`, `.err-line`, `.toast.err`, `.dot.bad` |
| **Slow / Info section (blue)** | `--blue` `#60a5fa`, `--cblue` `#38bdf8`, `--lobg` `#122238`, `--lotagtxt` `#93c5fd` | `.sg-section-bar.lo`, area/lift telemetry, Tilt Speed Stage 2 |
| **Fast section (amber)** | `--hibg` `#32200e`, `--dhi` `#553515`, `--hitagtxt` `#fdba74` | `.sg-section-bar.hi` |
| **Special accent (purple)** | `--pu` `#c084fc`, `--pubg` `#261a38` | Slow Layers / Tilt telemetry |
| **Switch OFF** | `--swoff` `#334155`, `--knob` `#f8fafc`, `--knobon` `#ffffff` | Disabled / OFF toggle switch |

---

## 2. Typography

| Token / Class | Size | Weight | Extra Properties | Usage |
|---|---|---|---|---|
| `--font-sans` | `15px` (`--fs-base`) | `400` | `line-height: 1.35`, Roboto / Segoe UI / system-ui | Base `html, body` |
| `--font-mono` | `12–13px` | `400` | `"Roboto Mono", ui-monospace, monospace` | Parameter codes, layer lists |
| `h1` (`--fs-title`) | `20px` | `700` | `letter-spacing: .1px` | Printer name in header |
| `.status` (`--fs-status`) | `22px` | `700` | — | Card primary state (`Idle`, `Printing`, `On/Off`) |
| `.hero` (`--fs-hero`) | `34px` | `700` | `line-height: 1`, `tabular-nums` | Primary live readout (force `g`) |
| `.cal-head .label` | `12px` (`--fs-label`) | `600` | `uppercase`, `letter-spacing: .7px`, `--ink2` | Card section header |
| `.label` | `12px` (`--fs-label`) | `400` | `uppercase`, `letter-spacing: .6px`, `--muted` | Field / KPI label |
| `.sub` / `.btn` / `.sg-cap-name` | `13px` (`--fs-sm`) | `400–500` | — | Helper text, buttons, parameter names |
| `.sg-step-val` / `.sv` | `16px` (`--fs-val`; `18px` @ 2K, `21px` @ 4K) | `400` (regular, no bold!) | `font-variant-numeric: tabular-nums`, `color: var(--ink)` | Numeric values in capsules (only color exception: Stage 1 `--gtxt` / Stage 2 `--cblue` in Tilt Speed) |
| `.stat b` | `14–15px` | `600` | `font-variant-numeric: tabular-nums` | KPI values on Overview tiles |
| `.build` / `.sg-cap-sub` | `11px` (`--fs-xs`) | `500` | — | Version badge, subtitles, helper labels |

---

## 3. Spacing & Border Radii

### Spacing Scale (`--sp-*`)
- `--sp-1`: `4px` — tight internal spacing (e.g., label ↔ value)
- `--sp-2`: `6px` — header button gap (`.hbtns`), pill gaps (`.clpills`)
- `--sp-sm`: `8px` — standard grid gap (`.sg-cap-grid`, `.stats`, `.pc-body`, `.actions`)
- `--sp-3`: `10px` — intra-card section spacing
- `--sp-md`: `12px` — card `margin-bottom`, section dividers (`padding-top: 12px; border-top: 1px solid var(--line)`)
- `--sp-lg`: `16px` — card `padding` (`.card`) and grid `column-gap`
- `--sp-xl`: `24px` — horizontal padding of `.screen` on desktop

### Radius Scale (`--r-*`)
- `--r-xs`: `6px` — inner `.seg button`, `.sg-step-btn`, `.build` badge, thumbnails
- `--r-ctl`: `8px` — `.btn`, `.seg`, inner `.sg-step` track, `.dfield` inputs, toasts
- `--r-tile`: `9px` — KPI tiles (`.stat`, `.force-hero`), feature rows (`.frow`), `.pc-btn`
- `--r-md`: `10px` — capsule containers (`.sg-cap`, `.sg-cap-row`), `.navtabs`, header icon buttons (`.themebtn`, `.loginbtn`), preview frame (`.jthumbwrap`)
- `--r-card`: `14px` — main cards (`.card`) and `<dialog>` modals
- `--r-pill`: `999px` — full pills (`.dlpill`, `.ftag`, `.wtoggle`, scrollbar)

---

## 4. Grid Layout & Responsive Scaling

- **`.screen` & `.layout` containers (HiDPI / 4K-first, no CSS `zoom`):**
  - Mobile (`< 900px`): `max-width: 640px`, `padding: 18px 16px 28px`, 1-column layout.
  - Tablet / Laptop (`900–1199px`): `max-width: 1440px`, `padding: 18px 24px 32px`, 2-column layout (`var(--grid-2col)` = `repeat(2, minmax(0, 1fr))`).
  - Desktop Wide (`>= 1200px`, `body.wide-on`): full-width `.screen` (`max-width: none; width: 100%`) so the top `header` spans the entire viewport without black side bars; `.layout` stays centered (`max-width: 2100px` / `2600px` @ `2200px` / `3440px` @ `3000px`). Single-card **Calibration Zone** views stay compactly centered (`1520px` / `1840px` @ `2200px` / `2160px` @ `3000px`) so every wizard fits on one screen without vertical scrolling. All 2-column tabs (**Print Tuning**, **System**, and any future 2-column tab) MUST use the shared `var(--grid-2col)` 50/50 split with `var(--sp-lg)` column gap — never per-tab asymmetric ratios.
  - Automatic HiDPI / 2K / 4K scaling (`>= 1600px`, `>= 2200px`, `>= 3000px`, no CSS `zoom` so `<canvas>` coordinates stay exact): scales `--fs-*`, `--ctl-h` (`38px -> 40px -> 44px -> 48px`), `--svg-max-w` (`660px -> 720px -> 800px -> 920px`), and `--svg-max-h` (`460px -> 500px -> 580px -> 680px`).
  - **No fixed `px` caps on diagrams/SVGs or controls:** SVGs inside `.lvl-svgwrap` MUST use `width: 100%; height: auto; max-width: var(--svg-max-w); max-height: var(--svg-max-h);` so SVG typography stays proportional to `--fs-*` across all DPI breakpoints, and control heights MUST derive from `var(--ctl-h)`.
  - **Calibration Zone LTR convention:** `.lvl-grid` always places `.lvl-dock` (controls/instructions) on the left and `.lvl-visual` (live SVG/canvas preview) on the right.
- **Inside cards (always dynamic and reflow-safe):**
  - `.sg-cap-grid` — `grid-template-columns: repeat(auto-fit, minmax(min(100%, var(--cap-min, 170px)), 1fr)); gap: var(--sp-sm);`
  - `.sg-stack` — vertical stack (`flex-direction: column; gap: var(--sp-sm)`) for `.sg-cap-row` and `.frow` lists.
  - Every grid child uses `min-width: 0` so text and numbers never force horizontal overflow.

---

## 5. Mandatory Component Catalog

### A. Card & Card Header
```html
<section class="card" id="...">
  <div class="cal-head">
    <div style="min-width: 0">
      <div class="label">CARD TITLE</div>
      <div class="status">Primary State</div> <!-- optional -->
    </div>
    <span class="hbtns">
      <button class="qbtn" data-q="..." aria-expanded="false">?</button>
    </span>
  </div>
  <!-- card body -->
</section>
```

### B. Parameter Capsule with `−` / `+` and Label (Standard for All Numeric Variables)
All numeric parameters (times, temperatures, speeds, thresholds, percentages, layer counts) MUST use one of these capsule variants:

**1. Row variant (`.sg-cap-row`)** — label on the left, `[ − | value | + ]` capsule on the right (wraps cleanly below `< 420px`):
```html
<div class="sg-cap-row">
  <div class="sg-cap-label">
    <span class="sg-cap-name">Light PWM</span>
    <span class="sg-cap-sub">Optional description</span>
  </div>
  <div class="sg-step">
    <button type="button" class="sg-step-btn" data-sgstep="-1" aria-label="Decrease">−</button>
    <span class="sg-step-val"><input type="number" value="85"><em>%</em></span>
    <button type="button" class="sg-step-btn" data-sgstep="1" aria-label="Increase">+</button>
  </div>
</div>
```

**2. Grid tile variant (`.sg-cap` inside `.sg-cap-grid`)** — centered label above full-width `[ − | value | + ]` capsule:
```html
<div class="sg-cap-grid">
  <div class="sg-cap">
    <span class="sg-cap-name">Bottom exposure</span>
    <div class="sg-step">
      <button type="button" class="sg-step-btn" data-sgstep="-1" aria-label="Decrease">−</button>
      <span class="sg-step-val"><input type="number" value="28.0"><em>s</em></span>
      <button type="button" class="sg-step-btn" data-sgstep="1" aria-label="Increase">+</button>
    </div>
  </div>
</div>
```

**3. Dual-value variant (`.sg-step-pair`)** — two linked values inside one capsule (e.g., `Pre-heat / Print` or `Angle / Speed`):
```html
<div class="sg-step">
  <button type="button" class="sg-step-btn" aria-label="Decrease">−</button>
  <div class="sg-step-pair">
    <span class="sg-step-val"><input type="number" value="30"><em>°C</em></span>
    <span class="sg-step-val"><input type="number" value="28"><em>°C</em></span>
  </div>
  <button type="button" class="sg-step-btn" aria-label="Increase">+</button>
</div>
```
*(Capsule standard: `background: var(--card)` inside `var(--card2)` tile, `padding: 3px; gap: 3px`, rounded `−`/`+` buttons (`var(--btnbg)`), centered label and centered regular-weight (`font-weight: 400`) value in `var(--ink)`, native browser `input[type="number"]` spinner arrows disabled globally. The sole color exception for capsule digits is Tilt Speed: Stage 1 `--gtxt`, Stage 2 `--cblue`. Disabled state: `.sg-step.dis`.)*

### C. Section / Stage Bar (`.sg-section-bar`)
- `.sg-section-bar` (neutral), `.sg-section-bar.lo` (blue — e.g., `SLOW STAGE`), `.sg-section-bar.hi` (amber — e.g., `FAST STAGE`), `.sg-section-bar.ok` (green).

### D. Buttons & Action Bars
- `.btn` — neutral action
- `.btn.primary` — primary / save action (`Apply`, `Save & Use`)
- `.btn.danger` — destructive / stop action (`Stop`, `Delete`)
- `.btn.sm` (+ `.active` / `.paused`) — compact header / chart button
- `.sg-btn-attn` — reusable attention-pulse modifier for buttons signaling required/important action (e.g., `Home` when unhomed). Pulses over `1.4s` between `var(--onbg)`/`var(--gbd)`/`var(--gtxt2)` and saturated `var(--gfill)`/`var(--gtxt2)`/`var(--on-danger)` with `box-shadow: 0 0 28px 6px var(--gbd)` (works across Dark, Light, and Carbon themes; disables animation under `prefers-reduced-motion`). Never use `--onbg3` for green pulse (it is amber in Carbon).
- `.sg-btn-attn-blue` — blue variant of `.sg-btn-attn` for optional/recommended setup actions (e.g., `Calibrate` before force-sensor calibration is saved). Pulses between `var(--lobg)`/`var(--dlo)`/`var(--lotagtxt)` and saturated `var(--blue)`/`var(--lotagtxt)`/`var(--on-danger)` with `var(--area-tint)` glow.
- `.actions` / `.fbtns` — right-aligned wrapping button row (`flex-wrap: wrap; gap: var(--sp-sm)`)

### E. Switches, Segments, KPI Tiles, Pills, Tables & Dialogs
- **Inline switch:** `.hsw` (`<label class="hsw"><span>Name</span><input type="checkbox" role="switch"></label>`) or `.frow` + `.fsw` (for feature lists like Quick Features)
- **Segmented control:** `.seg > button` + `.on` (mode / range / step picker)
- **KPI tile:** `.stat > .label + b`
- **Status pill / badge:** `.dlpill` (`.on` green, `.lo` blue, `.red` amber/warning, `.bad` red/danger) or `.ftag` (`.custom` / `.stock`)
- **Colored pill/button hover rule:** hovering any tinted pill or action button must keep its own hue and only intensify its border/surface/text contrast (e.g., amber → stronger amber, green → stronger green, red → stronger red) — never switch hue on hover (watch out for `--onbg3`, which is amber in Carbon).
- **Progress / usage bars:** `.meter > div` or `.prog > div`
- **Data tables:** `.fxt` / `.res` (`11–12px` uppercase `--muted` headers, `tabular-nums` cells, `1px solid var(--line)` dividers)
- **Feedback messages:** `.toast` (`.err`), `.err-line`, `.fxwarn`
- **Modals:** native `<dialog>` with `.actions` footer

### F. Step-by-Step Guided Wizard (Inline Calibration & Tutorial Standard)
All future multi-step tutorials and calibration wizards MUST follow this inline pattern (reference implementations: `#lvlcard` in `mods/src/www/html/05_files_sys.html` / `14_leveling.js` and `#calforcehub` in `05_files_sys.html` / `08_layout_cal.js`; styles in `mods/src/www/css/02_cards.css`):

1. **Inline card, never a `<dialog>` popup:** Render the wizard directly inside its tab card (under `#calhubbar` centered sub-tabs when part of Calibration). If the tool has 2 modes, put a `.lvl-modebar` (`.lvl-mbtn` cards with `.lvl-mico` + `.lvl-mtxt`) directly under `.cal-head`.
2. **Step 1 is always `Prepare`:** Every wizard begins with a `Prepare` step (checklist of prerequisites, safety notes, and any setup parameters) before moving to measurement/action steps.
3. **Top Stepper Rail (`.lvl-stepper`):**
   - Equal-width pill rail (`background: var(--input); border: 1px solid var(--line); border-radius: var(--r-md)`).
   - **States:**
     - Completed (`.lvl-step.done`): green fill (`var(--onbg)`), green border (`var(--gbd)`), solid green `✓` circle (`var(--gfill)`), `var(--gtxt)`, `opacity: 1`.
     - Current (`.lvl-step.cur`): amber fill (`var(--amberbg)`), amber border (`var(--amberbd)`), solid amber numbered circle (`var(--ambertxt)`), `var(--ambertxt)`, `opacity: 1`.
     - Upcoming (default): transparent background/border, muted numbered circle (`var(--fill1)` / `var(--bd2)`), `opacity: .75`.
   - **Non-clickable (sequential flow):** Render rail steps as `<div>` elements (`cursor: default`, no hover box, no click handler) so users cannot jump ahead or skip steps — navigate strictly via Back / Next / step action buttons.
4. **Hero Visual Stage + Action Dock (`.lvl-grid`):**
   - Responsive 2-column layout (`1.35fr / 0.95fr`, single column below `880px`).
   - **Left (`.lvl-visual`):** recessed `var(--input)` canvas with `.lvl-vbar` (`.lvl-vtag` uppercase amber step kicker + right-side `.dlpill` status badge) and `.lvl-svgwrap` containing a dedicated token-colored SVG diagram for every step.
   - **Right (`.lvl-dock`):** `var(--card2)` panel with `.lvl-h3` step title, `.cal-wiz-list` numbered instructions (**always** wrap each `<li>` body in a single `<span>...</span>` because `.cal-wiz-list li` is a 2-column CSS grid), contextual `.lvl-panel` (live KPIs, parameter capsules, or helper tools), and `.lvl-dockfoot` navigation/action buttons.
5. **Memoized polling updates:** Never overwrite stepper, SVG, or instruction `innerHTML` unconditionally on 4 Hz `live.json` ticks — guard each DOM update with a state key (`_railKey`, `_artKey`, `lastSvgKey`) to prevent hover/animation flicker.

```html
<div class="lvl-shell">
  <div class="lvl-stepper" role="tablist">
    <div class="lvl-step done"><span class="lvl-step-n">✓</span><span class="lvl-step-l">Prepare</span></div>
    <div class="lvl-step cur" aria-current="step"><span class="lvl-step-n">2</span><span class="lvl-step-l">Step 2</span></div>
    <div class="lvl-step"><span class="lvl-step-n">3</span><span class="lvl-step-l">Step 3</span></div>
  </div>
  <div class="lvl-grid">
    <div class="lvl-visual">
      <div class="lvl-vbar">
        <span class="lvl-vtag">Step 2 of N · Title</span>
        <span class="dlpill">Status</span>
      </div>
      <div class="lvl-svgwrap"><!-- step SVG --></div>
    </div>
    <div class="lvl-dock">
      <div>
        <h3 class="lvl-h3">Step instruction title</h3>
        <ol class="cal-wiz-list"><li><span>Action item with <b>emphasis</b>.</span></li></ol>
      </div>
      <div class="lvl-panel"><!-- live KPIs / inputs / controls --></div>
      <div class="lvl-dockfoot">
        <div class="lvl-navrow">
          <button type="button" class="btn">← Back</button>
          <button type="button" class="btn primary">Next →</button>
        </div>
      </div>
    </div>
  </div>
</div>
```
