# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.5.2` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,372/1,372 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **Telemetry toolbar tweak** — moved Refresh job logs (`↻`, `#telrel`) next to the job selector dropdown (`#teljob`) in the Telemetry source bar.
- **Release V1.5.2 published** — full frosted-glass WebGUI redesign across all 6 tabs (6 Dark/Light themes + `Auto (System)`, floating desktop sidebar with docked Status/Print Preview/Plate Control, mobile dock + Live Activity pill + PWA Wake Lock, interactive 4-tab Print Tuning Studio, upgraded Files & Resins, 2× HiDPI Exposure Studio previews with auto-fit tab lettering, symmetric 50/50 Zone Tools, decluttered Telemetry & unified frosted tiles), added clean full-res Overview screenshot (`docs/img/v152_overview.png`), and built/verified/published all 6 targets + `win_patches.zip` + `MD5SUMS`.
- **WebGUI consistency audit, Zone Tools & Telemetry tile unification** — unified remaining opaque `--card2`/`--card`/`--input` surfaces across all 6 tabs to Overview's frosted `--glass-card2`/`--glass-pill` + `--glass-spec-soft` tokens, aligned Telemetry KPIs & Algorithm Inspector cards 1:1 with Overview `.stat` tiles, redesigned Zone Tools (`Spot Vat Clean` + `6-Zone LCD Screen Test`) into symmetric 50/50 16:9 panels, boosted active selector contrast, restyled `.loginbtn`, moved Dynamic Wait to the first/default Print Tuning tab, and eliminated all raw CSS `font-size` values.
- **WebGUI button hierarchy, studio previews & sidebar typography** — decoupled primary CTA buttons to consistent solid blue + white text across all 6 themes while shifting active tabs/segments to neutral frosted glass, rebuilt Exposure Studio build-plate & nameplate canvases in 2× HiDPI anodized studio aluminum, and stepped up desktop sidebar typography.
- **Release V1.5.1 published** — fixed default uncalibrated CS1237 force sensor scale (`SG_GAUGE_K_DEFAULT = 400.0` counts/g for 12K & Mars 5 Ultra vs `100.33` on 16K, #15), added iOS 17.1+ `ManagedMediaSource` camera support + instant stream cleanup (#14), fixed Bed Leveling puck `.goo` transition layer variable (`transN`), and published all 6 targets + `win_patches.zip` + `MD5SUMS`.

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Live print on `192.168.1.42` after power cycle: verify `640×360` preview, `chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, Resin Profile `UV %`.
2. Package 6-target release bundles only when explicitly requested.
