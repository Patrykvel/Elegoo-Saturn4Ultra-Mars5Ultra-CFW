# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.4.0` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,360/1,360 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **WebGUI design-system & theme refresh (`feat/ui-refresh`):** `gui-consistency` skill + `tools/audit_gui.py` (0 hex/rgba/missing tokens), unified switches & utility classes (-118 inline HTML styles), 3 themes (`Dark`, `Carbon & Amber`, refined `Warm Sand`), global `#sgtip` on `#themebtn`, `@container` 2×2 `Tilt Control` fix, balanced 3×2 Resin Profiles grid, Force header & 44 px mobile touch polish.
- **16K 40 Hz & gauge diagnostics:** auto-1 ms `GPOLL` (`sgsys.c`), auto-skip `gsync` at ≥20 Hz (`sgtilt.c`), `patch_gauge_40hz.py --dump-bl` + `Dump BL`/`Download BL` WebGUI flow, `recover` date fix (`2026-12-21`), `#gpill`/`#gdiagpill` no longer hidden by rare CRC errs, `build-test-image` skill.
- **Live strain gauge telemetry badge (`#gpill` + `#gdiagpill`):** `sg_gauge_stats()` in `sglog.c` (unfiltered raw `uniq` flag before `median3`) → `live.json` `"gauge"` → Force chart & Diagnostics UI, verified live on `192.168.1.42` (~37 Hz).
- **Skills `sgtap-module-safety`, `add-target-address`, `host-tests` + slimmed `AGENTS.md`/`STATUS.md`, `CLAUDE.md` removed (start cost ~11k → ~2.5k tokens).**
- **`tools/deploy_live.py` + `live-deploy` skill:** one-session build + atomic telnet deploy to `192.168.1.42` (git-change detection, MD5 skip/verify, backup, `--dry-run/--watch/--bg`); password never stored.
- **RELEASE V1.4.0:** WebGUI auto-update badge + 1-click installer (`#upddlg`, `cfwStageAndApply()`), GitHub Pages mirror workflow (`publish-updates.yml`), all 6 bundles published to release `v1.4.0`.

## Known Gaps
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Live print on `192.168.1.42` after power cycle: verify `640×360` preview, `chord_mm`/`mono` in `peel_log.csv`, Auto-Slow transitions, Resin Profile `UV %`.
2. Package 6-target release bundles only when explicitly requested.
