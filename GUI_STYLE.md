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

## 1. Color Palette & Frosted Glass Material

Always use CSS variables from `00_design_system.css`. Available themes via `:root[data-theme="..."]` (selected from `#themebtn`, plus `Auto (System)`): **Midnight Glass** (default frosted dark), **Carbon Amber** (`carbon`), **Space Graphite** (`obsidian`, neutral achromatic dark), **Silver Frost** (`glass-light`, crisp cool frosted glass), **Titanium Mist** (`silver`, neutral brushed-aluminum porcelain glass), and **Sandstone Glass** (`light`, warm eye-care parchment glass).

### Surfaces, Frosted Glass & Borders
| Token | Dark (Midnight) | Usage |
|---|---|---|
| `--bg` / `--bg-mesh` | `#080b12` + ambient radial mesh | Page background |
| `--glass-card` / `--card` | `rgba(26,32,46,0.74)` / `#181d29` | Main cards (`.card`), dialogs, `.calhub-bar` (with `--glass-blur-card` + `--shadow-card`) |
| `--glass-card2` / `--card2` | `rgba(38,46,65,0.56)` / `#212838` | Nested frosted containers: `.stat`, `.sg-cap`, `.fgrp-box`, `.tune-vis`, `.lvl-visual`, `.lvl-dock`, `.tune-about` (with `--glass-spec-soft`) |
| `--tile-foot-bg` | `rgba(8,12,22,0.34)` | Recessed telemetry footer strip inside KPI instrument tiles (`.fhero-foot`, `.fstat-foot`, `.fstat-phys`, `.fstat-wave .curve-meta`) |
| `--tile-tint-warn` / `--tile-tint-bad` | subtle radial amber / red tint over `--glass-card2` | Subtle top-left status glow for `.force-hero.is-warn/.is-bad` and `.stats.fstats .stat.is-warn/.is-bad` |
| `--force-hero-w` / `--strip-wave-h` | `192px` / `64px` (scales at 1600 / 2200 / 3000px) | Fixed width of `.force-hero` (prevents layout jitter) and fixed height of `#curvesvg` inside `.force-strip` |
| `--glass-chrome` | `rgba(22,27,40,0.72)` | Floating desktop sidebar, mobile bottom dock, glass popovers (`.sgsel-pop`, `.tel-pop`, `#sgtip`) |
| `--glass-pill` | `rgba(255,255,255,0.07)` | Recessed tracks: `.seg`, `.lvl-stepper`, sidebar `.chips` & `.hdrmeters`, `.sgsel-btn`, `.tel-lbtn` |
| `--canvas-bg` | `rgba(9,12,20,0.86)` | Deep telemetry stage for all live canvases and preview SVGs (`.tcurve-wrap`, `.chart`, `.tel-cwrap`, `.tel-miniwrap`) |
| `--input` / `--input2` | `#0e131e` / `#0a0e16` | Recessed numeric stepper tracks (`.sg-step`, `.step`), text inputs, code blocks |
| `--line` / `--bd2` / `--bd3` | `rgba(255,255,255, 0.11 / 0.16 / 0.26)` | Standard card/row dividers, inner control borders, hover/focus borders |

### Text Hierarchy
| Token | Dark (Midnight) | Usage |
|---|---|---|
| `--ink` | `#f5f7fb` | Primary text, KPI values, titles, active labels, capsule numbers |
| `--ink2` | `#b4bece` | Secondary text, card headers `.cal-head .label`, `.lvl-vtag`, inactive tab labels |
| `--muted` | `#8a95a8` | Descriptions (`.sub`), small labels (`.label`), capsule units |

### Interactive Controls & Semantic Accents
| Role | Tokens (Dark) | Usage |
|---|---|---|
| **Neutral button** | `--btnbg` / `--btnhov` / `--btnbd` (`--glass-btn-hov`) | Standard `.btn`, `−`/`+` buttons in `.sg-step-btn` |
| **Active tab / selection** | `--act-bg`, `--act-bd`, `--act-txt`, `--act-sh` | Active `.navtabs`, `.seg button.on`, `.lvl-mbtn.on`, `.lvl-step.cur` |
| **Primary CTA** | `--btn-pri-bg`, `--btn-pri-bd`, `--btn-pri-txt` (`#0a84ff`) | `.btn.primary` (`Apply`, `Save Result`, `Generate & Print`) |
| **ON / Success** | `--gfill` `#30d158`, `--gtxt` `#4ee373`, `--onbg`, `--gbd` | Active switches (`--swon`), `.dlpill.on`, `.lvl-step.done`, green `.dot.ok` |
| **Warning / Attention** | `--warn` `#ff9f0a`, `--ambertxt` `#ffb340`, `--amberbg`, `--amberbd` | Warnings, `.dlpill.red`, Peel Limit, edited states |
| **Error / Stop / Danger** | `--bad` `#ff453a`, `--dangerbg`, `--errtxt` `#ff8982` | `.btn.danger`, `.err-line`, `.toast.err`, `.dot.bad` |
| **Info / Blue** | `--blue` `#0a84ff`, `--cblue` `#64d2ff`, `--lobg`, `--dlo`, `--lotagtxt` | `.dlpill.lo`, area/lift telemetry, Stage 2 / outer edge |
| **Special accent (purple)** | `--pu` `#bf5af2`, `--pubg`, `--dpu` | Dynamic Wait / Tilt telemetry, Edge Dim mode |
| **Switch OFF** | `--swoff`, `--knob` `#ffffff`, `--sw-on-bg`, `--sw-off-bg` | Unified pill toggle switches in `00_design_system.css` |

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
  - **Desktop Sidebar & Mobile Bottom Dock (`01_header.html`, `01_base.css`):**
  - Desktop (`>= 1024px`): fixed floating frosted-glass sidebar (`header.app-sidebar`) with top brand + single-row connection capsule (`.chips`: `Printer · Force sensor · Controls`), vertical tab nav, scrollable live `.sbdock` (docked Status, Print Preview, Plate Control), compact single-row `CPU · RAM · DISK` capsule (`.hdrmeters`, mirroring `.chips`, no `#pclock` bar), and bottom `Logged in` + theme picker actions.
  - Mobile / Tablet (`< 1024px`): floating glass bottom dock (`.navtabs`) with dedicated `Camera` tab, plus Live Activity pill (`.la-pill`) during prints and PWA Wake Lock button.
- **No fixed `px` caps on diagrams/SVGs or controls:** SVGs inside `.lvl-svgwrap` and `.lvl-visual .tcurve-wrap` MUST use `width: 100%; height: auto; max-width: var(--svg-max-w); max-height: var(--svg-max-h);` so SVG typography stays proportional to `--fs-*` across all DPI breakpoints, and control heights MUST derive from `var(--ctl-h)`.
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

### E. Switches, Segments, KPI Tiles, Pills, Tables, Selects & Dialogs
- **Clean full-width switch row (preferred standard):** use `.fgrp-box > .tune-row` with `<div class="minw0"><label class="tune-title" for="id">Title</label><div class="sub">Plain description</div></div>` + `<label class="hsw hsw-bare"><input type="checkbox" id="id" role="switch"></label>`. Always use `.hsw.hsw-bare` (not bare `.hsw`, which adds `border-top` and `margin-top: 14px`) and avoid wrapping subtitles inside `<label data-sgtip><span>Title <span class="sub-xs">...</span></span></label>` (which triggers dotted underline across the subtitle).
- **Segmented control:** `.seg > button` + `.on` (use `.seg.full` inside `.lvl-panel` so segments stretch edge-to-edge cleanly).
- **Info / explanation card:** `.tune-about` (`<b>Heading</b>Plain-English explanation`) placed below parameters in the left column or below the visual stage — never bare `.tnote` on modern Studio/Calibration views.
- **Custom glass `<select>`:** all native `<select>` elements are automatically enhanced by `11_cards_ux.js` into `.sgsel-btn` + `.sgsel-pop` (`max-width: min(max(btnW, 640px), 100vw - 16px)`).
- **KPI tile:** `.stat > .label + b`
- **Status pill / badge:** `.dlpill` (`.on` green, `.lo` blue, `.red` amber/warning, `.bad` red/danger) or `.ftag` (`.custom` / `.stock`). **All chart & diagram header bars** (`.lvl-vbar`, `.tune-vis > .wrow`, `.dw-guide > .wrow`, `.tel-pane-head`) MUST use `.label` / `.lvl-vtag` on the left and a `.dlpill` summary badge on the right (`align-items: center`).
- **Colored pill/button hover rule:** hovering any tinted pill or action button must keep its own hue and only intensify its border/surface/text contrast (e.g., amber → stronger amber, green → stronger green, red → stronger red) — never switch hue on hover (watch out for `--onbg3`, which is amber in Carbon).
- **Progress / usage bars:** `.meter > div` or `.prog > div`
- **Data tables:** `.fxt` / `.res` (`11–12px` uppercase `--muted` headers, `tabular-nums` cells, `1px solid var(--line)` dividers)
- **Feedback messages:** `.toast` (`.err`), `.err-line`, `.fxwarn`, `.mxban`
- **Modals:** native `<dialog>` with `.actions` footer
- **Plain human-friendly copy:** avoid developer jargon or unexplained acronyms in UI labels (`1..N`, `Bot + Trans`, `Smart Peel`, `EFC` in headings, `raw/g` without context). Use clear English (`Custom layer count`, `Dynamic Tilt`, `First layers (raft)`, etc.).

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
   - Responsive 2-column layout (`.lvl-dock` on the left, `.lvl-visual` on the right; single column below `880px`).
   - **Right (`.lvl-visual`):** frosted `var(--glass-card2)` container with `.lvl-vbar` (`.lvl-vtag` uppercase label + right-side `.dlpill` status badge) and `.tcurve-wrap` (`background: var(--canvas-bg); contain: layout paint;`) containing a token-colored SVG diagram (using a **consistent `viewBox`** across all wizard steps so the stage never jumps in height or font scale).
   - **Left (`.lvl-dock`):** `var(--glass-card2)` panel with `.lvl-h3` step title, `.cal-wiz-list` numbered instructions (**always** wrap each `<li>` body in a single `<span>...</span>` because `.cal-wiz-list li` is a 2-column CSS grid), contextual `.lvl-panel` (live KPIs, parameter capsules, or helper tools), optional `.tune-about`, and `.lvl-dockfoot` navigation/action buttons (kept visible across all steps, including summary).
5. **Memoized polling updates & Chromium `backdrop-filter` animation safety:**
   - Never overwrite stepper, SVG, or instruction `innerHTML` unconditionally on 4 Hz `live.json` ticks — guard each DOM update with a state key (`_railKey`, `_artKey`, `lastSvgKey`, `dataset.dkey`, `dataset.bkey`) to prevent hover/animation flicker.
   - **Never animate CSS `opacity` on SVG elements inside a `backdrop-filter` card** (causes adjacent glass bars like `#calhubbar` to flicker in Chromium). Use native SVG `<animate>` inside a `contain: layout paint` container (`.lvl-visual .tcurve-wrap`) instead, honoring `prefers-reduced-motion`.

### G. Telemetry-Studio Charts & Live Preview Diagrams (Standard)
All interactive preview SVGs (Print Tuning, Calibration) and Canvas charts (Overview, Telemetry) share one unified visual language:

1. **SVG Preview Diagrams (`#dwdiag`, `#tcurve`, `#dldiag`, `#spdiag`, `#efcdiag`, `#efccalsvg`, `#lvlsvg`, `#calart`):**
   - Rendered inside `.tcurve-wrap` (`var(--canvas-bg)`, `1px solid var(--line)`, `--r-md`, `--glass-spec-soft`) — avoid nested card-inside-card boxes inside SVGs.
   - Use shared SVG helpers in `04_heat_wait.js` (`sgDgDefs`, `sgDgGrid`, `sgDgDot`, `sgDgPill`, `sgDgCurve`) for soft vertical gradients, haloed dots, frosted glass pills, and smooth curves.
   - **Vertical `<line>` gradients:** always set `gradientUnits="userSpaceOnUse"` on gradients applied to strictly vertical `<line>` elements (`width === 0` makes `objectBoundingBox` gradients invisible).
   - **Interactive `.dw-steps[data-for="<svgId>"]` tiles:** 3 hover-linked tiles below the diagram. Hovering a tile highlights matching `.dg-p[data-p="1|2|3"]` groups with a **glow only** (`drop-shadow` + `.dg-zone` opacity boost `.28 → .44` + `.dg-stroke` width boost) — **never dim** sibling elements.
2. **Canvas Telemetry Engine (`SGChartFx` in `02_chart.js`, shared by Overview & Telemetry):**
   - All canvas colors come from CSS variables via `SGChartFx.rgba(col, alpha)` (works safely with both `#hex` and `rgb()`/`rgba()` across all 6 themes); axis fonts scale via `SGChartFx.fontPx(delta)` from `--fs-label`.
   - Dashed subtle horizontal grid (`[2, 4]`) with solid `0 g` baseline; gradient stage bands (`drawStages`: vertical fade + `2px` top accent + frosted phase pills); glowing dual-gradient force curve (`drawForceCurve`); frosted rounded pills (`SGChartFx.pill` / `rrect`) for `Peel Limit`, layer bounds (`L42`), anomaly tags, and crosshair axis readouts; haloed `SGChartFx.glowDot` markers on `DW settled`, live head dot, and synchronized crosshair intersections; structured `.tip` tooltip (`.tip-h` + `.tip-r` + `.tip-dot`); minimap with dimmed exterior and rounded drag handles.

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
