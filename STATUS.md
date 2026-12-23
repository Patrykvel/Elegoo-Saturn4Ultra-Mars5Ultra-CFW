# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.4.9` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,372/1,372 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **Dashboard URL & 12K Rev B update** — stable bookmarks, single retry timer and no false update confirmation. Node checks and all 20 bundle checksums passed (out/s4u12k_revB_weburl_20261223). Hardware test pending.
- **GOO resin warning** — print dialog defaults to the active resin profile and shows a differing profile name from local GOO files; header fixtures and WebGUI checks passed, printer test pending.
- **16K Rev A telemetry test update** — built RELEASE=1 GAUGE40=0 USB image and WebGUI bundle in out/s4u16k_revA_telemetry_20261223; round-trip and MD5 checks passed. Hardware test pending.
- **16K live force history** — the first rise in the Dec 23 16K log occurred during stepped Z leveling. Diagnostic data confirms 39.5 distinct samples/s. The live feed now holds about 2 s at 40 Hz, up from 0.5 s on UART. Delayed-poll simulation and 12K Rev B AA build passed. 16K hardware verification pending.
- **Telemetry peel peak markers** — Time and Layer charts default to per-layer detector peaks independent of the force envelope. Live reads the matching job log, CSV replay handles delayed Dynamic Lift results, and merged exports preserve the first and last layers. Verified on all 100 layers of the 16K Rev A print from 2026-12-23, with simulated live refresh and WebGUI build/audit checks.

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Live print on `192.168.1.42` after power cycle: verify `640×360` preview, `chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, Resin Profile `UV %`.
2. Package 6-target release bundles only when explicitly requested.
