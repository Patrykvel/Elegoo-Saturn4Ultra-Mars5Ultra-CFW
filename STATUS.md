# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.4.9` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,372/1,372 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **16K telemetry** — shared live vat temperature with Overview, preserved cursor and pinned readings, replaced incorrect watts with heater ON/OFF from heat.on and heat_on (Node fixtures, WebGUI build and audit passed, hardware untested).
- **Calibration wizard popup & `Calibrate Gauge Sensor` button (`04_force.html`, `06_dialogs.html`, `03_layout.css`, `00_design_system.css`, `08_layout_cal.js`, `11_cards_ux.js`, `GUI_STYLE.md`):** replaced inline `#calcard` with modal step-by-step `<dialog id="caldlg">` tutorial (7 screens, consistent side-view SVG arm/plate/right-side lock/centered weight illustrations, live stability & expected-gram readout, `Weight 1–3` labels, `#sgtip` tips), renamed button to `Calibrate Gauge Sensor`, and added `.sg-btn-attn-blue` pulse until calibration is saved (`build_www.py --check`, `audit_gui.py`, `node --check` PASS).
- **`sgwebd.tcl` `/tmp/sgweb/index.html` redirect stub (`sgwebd.tcl`):** when serving full live-deployed `/customer/mod/www/index.html` (> 4096 B) or without `app.gz.bin`, `ensure_www` now atomically writes a 75 B `location.replace("/customer/mod/www/index.html")` stub to `/tmp/sgweb/index.html` so stale `?v=...` bookmarks and browser Back navigation no longer hit `:3030` `not found`.
- **Boot & pre-print strain-gauge zero guard (`sgaddr.h`, `sgvat.c`, `sgweb.c`, `sgwebd.tcl`, `02_status.html`, `01_core.js`, `03_api.js`, `11_cards_ux.js`):** verified `chitu`'s live calibrated zero word (`SG_Z_ARMED + 4`, `raw/100`) across all 6 targets (`1,372/1,372` sig words), added 2 Hz idle (`sgzchk_tick`) + 20 Hz pre-print homing (`sgzchk_preprint`) drift detection against live `SG_MS_FOREIGN` & `w_plate_g` to auto-recalibrate corrupted boot zeros (or disarm during top-Z homing) before stock `sg_trig` aborts a print, exposed `live.json` `"zchk"` + manual `"sgzero"` command (kill switch `/customer/mod/zguard_disable`), and added `#zchkbar` warning/confirmation banner with `#sgtip` tooltips (`check_addrs.py` 6/6, `s4u12k_revB` `AA=1` 0 warnings, `build_www.py --check`, `audit_gui.py`, `node --check` PASS).
- **Boot-ID reboot detection for `RESTART PRINTER` badge (`sgweb.c`, `05_settings.js`, `03_api.js`):** exposed kernel `/proc/sys/kernel/random/boot_id` (8 hex chars, read once in `sgweb_init()`) as `live.json` `"boot"` (after `"seq"`, keeping `"now"` inside `head -c 90`), switched `cfwGetReboot()`/`cfwSetReboot()` to clear `K_UPD_REBOOT` on `boot` change (fixing 40 Hz stuck `RESTART PRINTER` badge when post-reboot `seq` exceeds pre-update `seq`, with backfill if set before first poll and seamless clearing when upgrading from older `libsgtap.so`), and reset live chart buffer on `boot` change in `pollLive()` (`s4u12k_revB` `AA=1` 0 warnings, `build_www.py --check`, `audit_gui.py`, `node --check` PASS).

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Live print on `192.168.1.42` after power cycle: verify `640×360` preview, `chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, Resin Profile `UV %`.
2. Package 6-target release bundles only when explicitly requested.
