# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.4.0` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`openspec/project-plan.md`](openspec/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,360/1,360 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **Touchscreen Confirm dialog sync & remote dismiss:** added `GET /api/popup` (`/dev/fb0` single-button green Confirm modal check) and `POST /api/popup/dismiss` (`/dev/input/event0` touch tap, 260 ms hold > `U_DEF_PRINT`) in `sgwebd.tcl`, plus `#alertdlg` / `#popbar` UI with **Confirm & dismiss on printer** button and `#sgtip` tooltips in WebGUI; verified live on `192.168.1.42` (`Stop printing` dialog).
- **EFC inside-out 2-Stage + Files & Exposure cross-column DnD:** switched 2-Stage EFC (`sgefc.c`) to Core-first → Edge-second (pre-swaps eroded core during Wait Before Print with short-wait `W_WAIT` guard, restores unmodified SPI stream for Stage 2), updated WebGUI guide/tooltip, and unlocked cross-column card drag-and-drop with `sgCols` persistence in Files & Exposure (`11_cards_ux.js`, `03_layout.css`).
- **Elephant Foot Compensation (Issue #4):** pure C isotropic bitmask RLE engine (`sgefcalg.h`, ~124 KB ws on 16K; host `sgefctest` passed), `sgefc.c` (`2-Stage Core+Edge`, `Erosion`, `Edge Dim`, `6-Zone Calibration`, auto bottom+transition, kill switch `sgefc_disable`), `sgwebd.tcl` whitelist, dedicated `#efcdlg` WebGUI modal with per-mode guides, `#sgtip` tooltips, and 1-click auto-generated 6× `10×10×5 mm` labeled `.goo` calibration cubes (`12_calibration.js`; `build_www.py --check` + `audit_gui.py` clean; `s4u12k_revB` `AA=0`/`AA=1` built with 0 warnings).
- **Telemetry & Algorithm Inspector (`#telstudio`) + per-job `.peel.csv` archival:** Athena-2-style synchronized dual-chart tab (`Live` + `Job Replay` + drag&drop CSV, 40 Hz min/max force envelope, 5 presets, drag-to-zoom, minimap, anomaly jump pills, Algorithm Inspector, filterable layer table, `#sgtip` tooltips), per-job `<ts>_<file>.peel.csv` archival (`sgtilt.c` + `sgwebd.tcl`), `audit_gui.py` hex=0/rgb=0/undef=0, `s4u12k_revB` `libsgtap.so` built clean.
- **Tilt Control algorithm hardening:** Auto-Slow cancels tail recovery on `>= low` force, uses `eff` ratio & 1-layer `base_ds` soft-handoff (`sgdl.c`), `sec_pull` `nrise` debounce + follow-through shift + `SP_STOP_MARGIN=6°` (`sgpeel.c`), `<20 ms` duplicate poll filtering (`sglog.c`), 2-stage snap-off without DL + per-layer exposure geometry latch + `R_VACTUAL==0` brake check (`sgtilt.c`); host `sgdltest` & `sgpeeltest` passed, `s4u12k_revB` `libsgtap.so` built clean.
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
