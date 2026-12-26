# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.5.2` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,372/1,372 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **Skills refresh, new `rle-display-pipeline` skill & pre-release guards** — updated 8 `.agents/skills/` docs and added `rle-display-pipeline`; added `node --check` JS syntax verification in `tools/build_www.py`, `--strict` mode in `tools/audit_gui.py`, and wired `audit_gui --strict`/`sgefctest`/`sgxytest`/`test_diag_redaction.py` into `tools/release.sh`.
- **Telemetry-studio charts, Calibration polish, faster leveling probe & gz-stub live deploy** — redesigned Print Tuning, Elephant Foot (accurate 2-stage Core→Full masks, removed redundant 6-zone toggle), Bed Leveling (native SVG pulse, no `#calhubbar` flicker), Force Sensor (unified 620×240 stage + linear-fit plot), Overview & Telemetry charts (`SGChartFx` gradient stages, glow curves, crosshair dots, rounded pills, brush minimap, `Dynamic Tilt` naming), added 6-Zone EFC status badge, compacted sidebar CPU/RAM/DISK capsule (removed `#pclock`), widened job dropdown, sped up `sglevel.c` probing (7/3/0.15 mm/s, +0.8 mm corner window) & fixed `lvlprobe save` return check, and switched `deploy_live.py` to `app.gz.bin` + stub.
- **Leveling guide Klipper clock notation & multi-turn spiral** — added Klipper-style `HH:MM` (turns:minutes, 6° = 1 min) next to degrees in Step 7 screw badges and replaced clamped `>= 360°` arcs with a multi-turn spiral arrow ending on the exact remainder stop ray.
- **Mobile Camera tab & fullscreen** — added a dedicated mobile/tablet (`< 1024px`) `Camera` tab in the bottom glass dock showing only `#camcard` (auto-start on entry, auto-stop on exit) plus a fullscreen toggle button (`#camfs`, native Fullscreen API + iOS/PWA viewport fallback).
- **Release V1.5.2 published** — full frosted-glass WebGUI redesign across all 6 tabs (6 Dark/Light themes + `Auto (System)`, floating desktop sidebar with docked Status/Print Preview/Plate Control, mobile dock + Live Activity pill + PWA Wake Lock, interactive 4-tab Print Tuning Studio, upgraded Files & Resins, 2× HiDPI Exposure Studio previews with auto-fit tab lettering, symmetric 50/50 Zone Tools, decluttered Telemetry & unified frosted tiles), added clean full-res Overview screenshot (`docs/img/v152_overview.png`), and built/verified/published all 6 targets + `win_patches.zip` + `MD5SUMS`.

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Live print on `192.168.1.42` after power cycle: verify `640×360` preview, `chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, Resin Profile `UV %`.
2. Package 6-target release bundles only when explicitly requested.
