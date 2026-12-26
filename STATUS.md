# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.5.3` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,372/1,372 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **WebGUI Simulator default & EFC timeline diagram polish** — fixed Dynamic Wait (`04_heat_wait.js`) and Dynamic Lift (`06_sys_tilt.js`) so `Live layers` only auto-opens during active printing (`L.job.active`), keeping `Simulator` default when idle; rebuilt `#efcdiag` (`07_expo_flex.js`, `05_files_sys.html`) with a live proportional exposure timeline pulled from the active Resin Profile, multi-group `[data-p~="..."]` spotlight (Stage 2 highlights Core + Edge together; Step 3 highlights the compensated flush wall), and scoped `.tune-about > b:first-child` (`02_cards.css`).
- **SEO & GitHub Pages overhaul** — added `tools/build_pages.py` (~1,785-word Midnight Glass landing page, 12 screenshots, `manual.html`, `SoftwareApplication`+`FAQPage` JSON-LD, 2-URL sitemap) wired into `.github/workflows/publish-updates.yml`; published live `Patrykvel/patrykvel.github.io` (root `/robots.txt`, `/sitemap.xml`, GSC file) and `Patrykvel/Patrykvel` Profile README; expanded repo topics to 20/20.
- **LUMEN v1.0 plan & `docs/` cleanup** — added hybrid LUMEN v1.0 implementation plan (`docs/plans/plan_lumen_format.md`), merged 16K 40 Hz gauge notes into `docs/strain_gauge_board_fw.txt`, refreshed `docs/plans/plan_pro_features{,_PL}.md` to `V1.5.3`, updated `docs/ARCHITECTURE.md` index, and removed unused `docs/chart_preview.html` + 7 legacy `docs/img/*.png` (~2.4 MB).
- **README.md overhaul & `V1.5.3` Midnight Glass screenshots** — rebuilt landing page with compact hero, Stock vs. CFW table, 11 expandable `<details>` module cards, FAQ/Troubleshooting, and 15 freshly captured & cropped Midnight Glass screenshots (`overview`, `telemetry_studio`, authentic 4K `telemetry_4k_export`, `mod_*`, `calibration_studio` with loaded STL, `bed_leveling` + Step 7 `HH:MM` `bed_leveling_adjust`, `force_sensor`, `system_themes`, `mobile_cockpit`, `mobile_library`); removed 5 legacy Dec `ui_*.png` shots.
- **Telemetry 4K PNG export refresh** — updated `exportPng()` in `13_telemetry.js` to match the frosted-glass GUI design and dynamically pull all theme tokens (`--glass-card*`, `--glass-rim`, `--accent-bar`), live `#telkpis` tiles, `#teltsplit` Time Split bar, header/pane pills, and printer/build metadata straight from the DOM.

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Live print on `192.168.1.42` after power cycle: verify `640×360` preview, `chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, Resin Profile `UV %`.
2. Package 6-target release bundles only when explicitly requested.
