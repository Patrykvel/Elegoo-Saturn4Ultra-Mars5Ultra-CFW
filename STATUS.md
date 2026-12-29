# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `feat/full-auto-tilt` (rebased onto `main` `16176a2`) | **Mod version:** `RELEASE V1.5.4` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`docs/plans/project-plan.md`](docs/plans/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,372/1,372 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **Rebased `feat/full-auto-tilt` onto `main` `16176a2` (V1.5.4+) (2026-12-28)** — fast-forwarded branch base to `main` (LUMEN v1.0, OrbitOS Non-Commercial License 2.0, camera auto-takeover, 16K 40 Hz auto-unlock, OrbitOS V1.5.4) and re-applied all local Full Auto Tilt / Waveform / audit edits cleanly.
- **Tilt automation fixes** — [audit and follow-up](docs/tilt_automation_audit.md). ADC freshness, late pull, Auto-N/profile and RLE timing, suction gate, soft return, Wait and FEP feedback. Job-bound Auto-Pause, SDCP confirmation in WebGUI.
- **Tilt diagnostics** — 18 decision codes in CSV and WebGUI, consistent Layer 381 across Overview, Wait and Telemetry. Wait/Squish waveform up to 35 × 100 ms from −250 ms to Wait end or +3.2 s. Partial detachment deferred to plan B.2 pending 2–3 clean logs.
- **Full Auto Tilt Control** — Manual/Full Auto overlay, Delicate/Balanced/Tough (50/70/100 °/s), adaptive wait, raft exit, overhang guard and return. 40-bin release waveform, Chatter fix, live curve and peel limit, printer-tagged compressed logs.
- **LUMEN v1.0 Format Support (`main`)** — streaming pure-C LUMEN codec (`sglumen`), virtual `.goo` in RAM, burst-synced `sglumen_rt.c` SPI injection + `MULTI_SECTOR`, `/api/lumen/*`, and WebGUI integration.

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Live print on `192.168.1.42` after power cycle: verify `640×360` preview, `max_isl_cm2`/`isl_cnt`/`max_isl_ymax`/`chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, Resin Profile `UV %`.
2. Rebuild/test the 6-target Full Auto Tilt bundles on the new `V1.5.4+` base when requested.
3. **Rebuild Windows CFW Builder `.exe` (`cfw-builder` release)** after publishing the next signed CFW release (`v1.5.5+`): run `gh workflow run build-windows-app.yml -f patches_release_tag=v<X.Y.Z>`.
