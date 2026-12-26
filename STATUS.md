# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.5.3` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,372/1,372 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **LUMEN v1.0 plan & `docs/` cleanup** — added hybrid LUMEN v1.0 implementation plan (`docs/plans/plan_lumen_format.md`), merged 16K 40 Hz gauge notes into `docs/strain_gauge_board_fw.txt`, refreshed `docs/plans/plan_pro_features{,_PL}.md` to `V1.5.3`, updated `docs/ARCHITECTURE.md` index, and removed unused `docs/chart_preview.html` + 7 legacy `docs/img/*.png` (~2.4 MB).
- **README.md overhaul & `V1.5.3` Midnight Glass screenshots** — rebuilt landing page with compact hero, Stock vs. CFW table, 11 expandable `<details>` module cards, FAQ/Troubleshooting, and 15 freshly captured & cropped Midnight Glass screenshots (`overview`, `telemetry_studio`, authentic 4K `telemetry_4k_export`, `mod_*`, `calibration_studio` with loaded STL, `bed_leveling` + Step 7 `HH:MM` `bed_leveling_adjust`, `force_sensor`, `system_themes`, `mobile_cockpit`, `mobile_library`); removed 5 legacy Dec `ui_*.png` shots.
- **Telemetry 4K PNG export refresh** — updated `exportPng()` in `13_telemetry.js` to match the frosted-glass GUI design and dynamically pull all theme tokens (`--glass-card*`, `--glass-rim`, `--accent-bar`), live `#telkpis` tiles, `#teltsplit` Time Split bar, header/pane pills, and printer/build metadata straight from the DOM.
- **Mobile Cockpit & full mobile audit (`mob-compact`)** — single-row header with tappable status dots, Status card with inline Print Preview thumb (`#mobpvslot`) + single-line `CPU/RAM/Disk` pills, Live Force above Quick Features with fixed-width `#gmob` + 3×2 KPIs + collapsible `⚙` options, 2-col Quick Features, 1-row sub-tab hubs (`#ttabs`/`#calhubseg`/`#fileshubbar` + `Library` dock icon/label), Resin Profile layer height in `µm`, Telemetry 4-row toolbar + 2×4 KPIs + 2-axis wide mobile chart + top-chart fullscreen (`#telfs`), 1-screen Bed Leveling & Force Sensor wizards, touch-safe `#sgtip`, and 2-col Landscape Cockpit.
- **Light themes overhaul, Carbon/Graphite CTA fix & `GUI_STYLE.md` sync** — brightened & separated all 3 light themes (`Silver Frost`, `Titanium Mist`, `Sandstone Glass`) with crisp frosted elevation, WCAG AA chart/axis contrast, fixed `silver` `--onbg3` and `--st2`/`--st4` stage colors, split `calStudioPalette()` per light theme, matched `carbon`/`obsidian` `.btn.primary` to amber/gold focus rings, and synced `GUI_STYLE.md`.

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Live print on `192.168.1.42` after power cycle: verify `640×360` preview, `chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, Resin Profile `UV %`.
2. Package 6-target release bundles only when explicitly requested.
