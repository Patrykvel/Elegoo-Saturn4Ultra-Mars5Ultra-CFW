# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.5.3` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,372/1,372 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **Vat Debris Guard / Test safe retract + 16K pre-heat guard (`sgvat.c`)** — replaced hardcoded `50.0 mm` retract with upward-only `vat_safe_lift_z()` (`max(min_z, z_now + 20 mm)` clamped to `Z_max - 2 mm`, never below `z_now`, eliminating `Z_STOP` chatter) and added 2-tier impact protection during 16K pre-print `HEAT` (`ph == 11`: `1800 g / 0.10 s` above `Z_base + 10 mm`, `3200 g / 0.10 s` near bottom + keep-lifted lock). Verified `s4u12k_revB` `AA=1` ARM build.
- **Z-Axis Lift & Homing Control (`sgmach.c`, `sgheat.c`, `sgweb.c`, `sgwebd.tcl`, WebGUI)** — added live & persistent (`H_SAVEMACH` + auto-backup `/api/zmotion`) settings in Machine Settings (`#machcard`) for post-print/pause/stop/manual Z speed (`1–12 mm/s`), post-print lift mode (`Relative +mm` / `Always to Top`, `10–maxz mm`), and Z homing speed (`2–10 mm/s`, updating both `SG_MACH + 0x30` and live `z_axis + 0x28`; final touch stays `1.0 mm/s`), plus wired WebGUI `Home Z` and `zmove` to the live speeds. Verified `build_www.py --check`, `audit_gui.py --strict`, and `s4u12k_revB` `AA=1` ARM build.
- **RLE Connected-Island Metrics (`max_island_cm2`, `island_count`, `max_island_ymax`) + `0 s` Wait Pre-Arm** — added zero-malloc scanline Union-Find with live-slot recycling (`mods/src/sgtap/sglayer_cc.h`, ~52 KB BSS) in `sglayer.c` for 16K/12K/M5U; wired into `sgpeel.c`, `sgdl.c`, `sgwait.c` (plus `prearm_wait()` so `0.0 s` slicer `rest_time_after_drop` files reliably catch Dynamic Wait Override & Resin Profile exposure), `peel_log.csv` (+3 trailing cols), `live.json` (`limg`), and WebGUI (Live Force pill, Layer Preview modal, Telemetry Studio `Max Island`/`Islands` + Inspector). Verified on host (`sglayertest` 12K/16K/M5U + ASan/UBSan, `sgpeeltest`, `sgdltest`), `build_www.py --check`, `audit_gui.py --strict`, and `s4u12k_revB` `AA=1` ARM build.
- **WebGUI Simulator default & EFC timeline diagram polish** — fixed Dynamic Wait (`04_heat_wait.js`) and Dynamic Lift (`06_sys_tilt.js`) so `Live layers` only auto-opens during active printing (`L.job.active`), keeping `Simulator` default when idle; rebuilt `#efcdiag` (`07_expo_flex.js`, `05_files_sys.html`) with a live proportional exposure timeline pulled from the active Resin Profile, multi-group `[data-p~="..."]` spotlight (Stage 2 highlights Core + Edge together; Step 3 highlights the compensated flush wall), and scoped `.tune-about > b:first-child` (`02_cards.css`).
- **SEO & GitHub Pages overhaul** — added `tools/build_pages.py` (~1,785-word Midnight Glass landing page, 12 screenshots, `manual.html`, `SoftwareApplication`+`FAQPage` JSON-LD, 2-URL sitemap) wired into `.github/workflows/publish-updates.yml`; published live `Patrykvel/patrykvel.github.io` (root `/robots.txt`, `/sitemap.xml`, GSC file) and `Patrykvel/Patrykvel` Profile README; expanded repo topics to 20/20.

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Live print on `192.168.1.42` after power cycle: verify `640×360` preview, `max_isl_cm2`/`isl_cnt`/`max_isl_ymax`/`chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, Resin Profile `UV %`.
2. Package 6-target release bundles only when explicitly requested.
