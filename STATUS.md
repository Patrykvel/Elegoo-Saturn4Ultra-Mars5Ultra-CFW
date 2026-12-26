# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.5.1` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,372/1,372 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **WebGUI button hierarchy, studio previews & sidebar typography** — decoupled primary CTA buttons (`.btn.primary`, `.ib.pri`) to consistent solid blue + white text across all 6 themes while shifting active tabs/segments/mode-cards (`--act-*`) to neutral frosted glass and quieting `.lvl-vtag`; rebuilt Exposure Studio build-plate (`#calcv`, 2× HiDPI) & nameplate (`#callblcv`) canvases with fixed Dark/Light anodized studio aluminum & clean embossed lettering (decoupled from per-profile colors); stepped up desktop sidebar header chips, nav items, docked status/preview, meters, and clock typography; verified `build_www.py --check`, `audit_gui.py` (0 errors, 0 undefined vars), and `node --check`.
- **Modern WebGUI redesign across all 6 tabs** — rebuilt the dashboard with a unified frosted-glass design system (6 Dark/Light themes + `Auto (System)` with theme-synced accents & primary buttons, floating desktop sidebar with docked Status/Print Preview/collapsible Plate Control, mobile floating dock + Live Activity pill, PWA Wake Lock & dynamic title, frosted custom `<select>` dropdowns); redesigned Print Tuning Studio (4 unified tabs with interactive live preview diagrams, hover-linked step cards, human-language guides, and Flex Plate moved to Printer & Firmware), Files & Resins (search, sort, storage bar, drag-and-drop upload, `Files | History` & `Resin Profiles | Manual Exposure` switchers, 2×4 thickness grid), Telemetry (`Overlays ▾` & `Export ▾` popovers, unified KPI/Time Split/Event panel, collapsible Scatter plot, uncrowded X-axis layer labels), Calibration Zone (4×2 & mirrored exposure grids, concise EFC guides, switch-style spacers), and System (`.fgrp-box` lists, expandable Cooling Fan slider in Quick Features, persistent OTA progress modal); verified `build_www.py --check`, `audit_gui.py` (0 errors, 0 undefined vars), and `node --check`.
- **Exposure Studio nameplate preview & footer polish** — upgraded `#callblcv` to 2× HiDPI CAD preview with true physical mm aspect ratio, cached 16-slice top-down 3D model relief, properly clipped anti-aliased embossed tab text (fixing `putImageData` corner overwrite), and dimension callouts; removed manual `#callblsz` text-size stepper in favor of automatic max-fit text sizing; restyled `.calban` as a neutral recessed metadata strip and balanced the generate/upload action buttons (`lvl-grow`).
- **Release V1.5.1 published** — fixed default uncalibrated CS1237 force sensor scale (`SG_GAUGE_K_DEFAULT = 400.0` counts/g for 12K & Mars 5 Ultra vs `100.33` on 16K, eliminating ~4× inflated readings & false Vat Debris Guard/Test trips on uncalibrated units, #15), added iOS 17.1+ `ManagedMediaSource` camera support + HTTP stream abort/cleanup on error in WebGUI & `:8091/` standalone player (#14), fixed Bed Leveling puck `.goo` transition layer variable (`transN`), and built/verified/published all 6 targets + `win_patches.zip` + `MD5SUMS`.
- **Release V1.5.0 published** — built and round-trip verified all 6 targets + 4× 16K gauge variants + `win_patches.zip` (`10.8 MB`) + `MD5SUMS` (`ALL 6 TARGETS VERIFIED PASS`), added 4 Midnight-theme WebGUI screenshots (`docs/img/v150_*.png`), and published GitHub Release `v1.5.0`.

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Live print on `192.168.1.42` after power cycle: verify `640×360` preview, `chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, Resin Profile `UV %`.
2. Package 6-target release bundles only when explicitly requested.
