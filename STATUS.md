# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.4.9` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,372/1,372 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **Configuration Profiles v2 (`#sgprof 2` key=value) + redesigned card UI + 50/50 2-col layout + retired Tare-in-wait** — fixed 71-field `SETTINGS`/`profiles/*.txt` snapshots being silently dropped by `05_settings.js` `snapParse()` after `vat` (`ext8`) was added; migrated `sgwait.c` & `05_settings.js` to extensible `#sgprof 2` `key=value` format (forward/backward compatible), added `vat`/`Failed Print Alert`, `dl` auto-slow, and `peel` snap to profile save/restore/UI, rebuilt `#setcard` (2×2 grouped tiles, live diff without false legacy diffs, `Changes only` filter, header `+ Save as…`, inline `Save settings` / `Restore` / `Remove` pills without hover flicker, separated Backup/Maintenance footer), unified all 2-column tabs to shared `--grid-2col` (50/50) token, and removed the redundant `Tare (in the wait)` button/setting (forced `0` in `sgwait.c`).
- **Telemetry anomaly cleanup + Force Sensor terminology** — removed noisy `hi_force` (`>P90`) anomaly ticks in `13_telemetry.js` (replaced layer table filter with `Slowing ↓`), excluded burn-in/base layers from `Jump to event: Peak` pills, unified `Strain Gauge` → `Force Sensor` across WebGUI HTML/JS, and reformatted `Force Sensor Sample Rate` / `Diagnostics` / `40 Hz Mode` tooltips with `--gtxt`/`--warn` status rows.
- **CS1237 IRQ-safe patch + 16K HEAT vat guard + `/api/diag` redaction + auto-reload update UX** — added `tools/patch_cs1237.py` + `cs1237_fix.ko` (12K/M5U raw 40 Hz mode, verified 341,987 frames / 0 spikes / 37.1 Hz / 0 `nopeel` on full 12K Rev B print) with green/amber gauge pill; skipped Vat Debris Guard probe during 16K pre-print `HEAT` phase; redacted `wlan connected ... ssid` and RTM IDs in `/api/diag`; added auto hard-reload across all tabs/devices after WebGUI/CFW/OTA updates with post-reload confirmation popup, printer-side `/tmp/cfw_need_reboot` flag in `/api/ping`, and Carbon `--focus-ring` amber fix.
- **Tilt Control algorithm fixes + CS1237 fast-peel filter + WebGUI** — fixed submerged buoyancy `pmin` vs `wait tare` (`cur_air_ref`), isolated DL peak from post-`vfast`/snap drag (`pre_vfast_min_g`), guarded `snap` against `sec_pull` with frozen `reb_end`, separated `sep_deg` from `vfast_deg`, widened CS1237 Stage-1 glitch threshold during `lift`/`drop`/`rest` (`650k`/`800k`, fixing 78 dropped fast peels at 70 °/s), rotated `PRINT PREVIEW` 180°, and fixed `Early bare-plate` false positive (`13_telemetry.js`). Host tests 14/14 `sgpeeltest` + `sgdltest` passed; 1,622-layer 12K Rev B print verified (62.8% stroke saved, 0 false drops, 0 negative `reb_end`).
- **WebGUI hover colors** — updated Carbon button and update badge styles, telemetry pills and style guide. Generated dashboard matches sources.

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Live print on `192.168.1.42` after power cycle: verify `640×360` preview, `chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, Resin Profile `UV %`.
2. Package 6-target release bundles only when explicitly requested.
