# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.4.9` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,372/1,372 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **GOO resin warning** — print dialog defaults to the active resin profile and shows a differing profile name from local GOO files; header fixtures and WebGUI checks passed, printer test pending.
- **Dashboard URL & 12K Rev B update** — stable bookmarks, single retry timer and no false update confirmation. Node checks and all 20 bundle checksums passed (out/s4u12k_revB_weburl_20261223). Hardware test pending.
- **Diagnostic export privacy** — masks Wi-Fi append commands, cloud user IDs and Agora records in exported logs, and warns before public sharing in the WebGUI and contributor docs. Synthetic GNU/BusyBox tests, BusyBox archive check and WebGUI audit passed. Printer test pending.
- **16K telemetry** — shared live vat temperature with Overview, preserved cursor and pinned readings, replaced incorrect watts with heater ON/OFF from heat.on and heat_on (Node fixtures, WebGUI build and audit passed, hardware untested).
- **Calibration wizard popup & `Calibrate Gauge Sensor` button (`04_force.html`, `06_dialogs.html`, `03_layout.css`, `00_design_system.css`, `08_layout_cal.js`, `11_cards_ux.js`, `GUI_STYLE.md`):** replaced inline `#calcard` with modal step-by-step `<dialog id="caldlg">` tutorial (7 screens, consistent side-view SVG arm/plate/right-side lock/centered weight illustrations, live stability & expected-gram readout, `Weight 1–3` labels, `#sgtip` tips), renamed button to `Calibrate Gauge Sensor`, and added `.sg-btn-attn-blue` pulse until calibration is saved (`build_www.py --check`, `audit_gui.py`, `node --check` PASS).
- **`sgwebd.tcl` `/tmp/sgweb/index.html` redirect stub (`sgwebd.tcl`):** when serving full live-deployed `/customer/mod/www/index.html` (> 4096 B) or without `app.gz.bin`, `ensure_www` now atomically writes a 75 B `location.replace("/customer/mod/www/index.html")` stub to `/tmp/sgweb/index.html` so stale `?v=...` bookmarks and browser Back navigation no longer hit `:3030` `not found`.

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Live print on `192.168.1.42` after power cycle: verify `640×360` preview, `chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, Resin Profile `UV %`.
2. Package 6-target release bundles only when explicitly requested.
