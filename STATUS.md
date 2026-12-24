# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.4.9` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,372/1,372 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **WebGUI hover colors** — updated Carbon button and update badge styles, telemetry pills and style guide. Generated dashboard matches sources.
- **12K Rev B + 16K Rev A WebGUI updates** — automatic reload after helper readiness, existing RESTART PRINTER badge preserved. Six Node simulations passed. Identical dashboard and 20/22 file checksums verified respectively (out/{s4u12k_revB,s4u16k_revA}_restart_20261224). Hardware test pending.
- **Screen-only dry run & SPI layer capture** — `<sglog>/DRYRUN` cuts UV within ms for one job (`sgmx.c`, `mx.dry`), and `sgspi.c` now coalesces chunked `SG_SPI_RAW_STREAM` `FPGADUMP` bursts on 12K/M5U. Hardware-verified 1:1 X/Y `.goo`→SPI order on live 12K Rev B (`fpga_img_1769541_121p.bin`, all 6 zones pixel-exact) and host-verified `sgefcalg.h` erosion on real 12K SPI dump; printer `sgcap/` cleaned up and procedure documented in `docs/exposure_lcd_pipeline.txt`.
- **EFC / Multi Exposure** — calibration masks now follow GOO labels on all six targets (`bdb7095`). Host checks passed for EFC, MX 2/3/4/6/8 and unchanged LCD digit masks; live 12K Rev B SPI capture confirmed 1:1 GOO→SPI X/Y order (no mirroring).
- **Dashboard URL & 12K Rev B update** — stable bookmarks, single retry timer and no false update confirmation. Node checks and all 20 bundle checksums passed (out/s4u12k_revB_weburl_20261223). Hardware test pending.
- **GOO resin warning** — print dialog defaults to the active resin profile and shows a differing profile name from local GOO files; header fixtures and WebGUI checks passed, printer test pending.

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Live print on `192.168.1.42` after power cycle: verify `640×360` preview, `chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, Resin Profile `UV %`.
2. Package 6-target release bundles only when explicitly requested.
