# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.5.7` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`, key-only SSH `s4u12k` → `root@192.168.1.42`)
**Plan:** [`docs/plans/project-plan.md`](docs/plans/project-plan.md) · **Custom Print Loop:** [`docs/plans/plan_custom_print_loop_PL.md`](docs/plans/plan_custom_print_loop_PL.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Tilt Physics / resin / UV:** [Findings and validation notes (EN)](docs/tilt_physics_notes.md) · [PL](docs/tilt_physics_notes_PL.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,534/1,534 sig words verified; `SG_HAS_CPL=1` on 6/6). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **Project audit, 7 bug fixes, dead `STAGE3` cleanup, layer time breakdown & v2.3 plan** — fixed `CPL_S2_WAIT` missing `SG_PO_STATE=2` (`sgcpl_fsm.h`), `sgtilt.c` `RAMPMODE=1` braking race, `sgcpl.c` `STAGE3` `s3_phase` mirror + `SG_AXIS_IDLE(0)` 16K heater gate, beveled-raft `trans_layers` guard + Lookahead in Manual v2, `/api/diag` config coverage, `sgmxmask.h` `static inline`, `cplcard` `CARD_MANUAL`, `snap.man`; removed dead `sgcpl_on_stage3()` runtime code (`-470` lines), tightened `minify_www.py` (`zopfli` auto-use + HTML whitespace strip), added `wait_ms/expo_ms/peel_ms/ret_ms` (`peel_log.csv` + `live.json` `peel.lt`), promoted Mars 5 Ultra to live-verified, and added `plan_tilt_physics_v2.3` (EN/PL).
- **Tilt Physics v2.2 complete (Stages 0–4)** — verified geometry-independent viscosity estimator live on `s4u16k_revB` (`Conjure Sculpt Beige`, `40 µm`, `35 °C`, `600` l.: `visc_idx = 1.93–2.08× [Heavy]` across `20→12 cm²`, locked `2.04×` across `275` small-island layers, `RAMPMODE=1` braking med `0.30°`/max `1.20°`, slow-peel heating active, `WAIT_MAX=0`, `pull_guard=0`, SIL replay `lim_eff_mae=0.5 g`) and `cpl on`↔`cpl off` parity on `s4u12k_revB`, retrained Tilt Sim Lab 12K ML (`9` sessions / `12,999` rows, `5` groups), and closed out EN/PL docs (`plan_tilt_physics_v2.2`, `tilt_log_cases` Case #7, `tilt_physics_notes`).
- **WebGUI Resin Profiles accordions & file layer-height badges** — added `/api/file_meta` (`sgwebd.tcl`) + `µm` pills in Files (`09_files_hist.js`, `03_layout.css`), collapsible Resin Profile thickness rows closed by default (`07_expo_flex.js`, `02_cards.css`) with automatic expansion of the active print's thickness from print start (`rpJobThUm()` using `lh_um` before layer 1 and live `R.th` during exposure); verified `build_www.py` + `check_www.sh`.
- **CPL real-resin suction-cup validation, Geometry-Aware Wait cap & Z-motion code-only decision (`s4u12k_revB`)** — completed 240-layer `suction_cup_40x40x12mm.lumen` (`CPL ON` + `Hybrid Z-Lift 3 mm` + `Z-Squish 600 g`: `done=240/240`, `la chk=240/240 mis=0`, Z `max_err=0.60 µm`, `err=0`), added native Normal-mode `STAGE3` Hybrid Z-Lift, real `axis[1]` `tdeg` + `|tdeg|>2°` UV interlock, non-freezing `SGZC_ABORT_FORCE` (`5000 g` cap), boot-race fix in `sgcpl_init()`, capped small-island Geometry-Aware Wait (`sgauto.h`) to ≤ Band 3 (`30 g/s`), and added Print Loop + Lookahead WebGUI card; Z-motion modes (`Hybrid Z-Lift`/`Z-Squish`) add ~`+4.5 s/layer` and need more A/B testing + tighter triggers, so they stay code/CLI-only (`zctrl`, hidden from WebGUI).
- **`.lumen` mtime preservation across reboots (`libsgtap.so`)** — `__xstat64`/`__lxstat64` in `sgtap.c` copy `st_atim`/`st_mtim`/`st_ctim` from the real `.lumen` file onto virtual RAM `.lumen.goo` stats, and `sglumen_vgoo_ensure()` in `sglumen_rt.c` syncs proxy timestamps via `utimensat()`, fixing `date unknown` after restart; verified on `s4u12k_revB`.

## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB` / `m5u_*`):** prior live `df -k /customer` showed `828 KB` free when `app.gz.bin` was `~189 KB`; today `app.gz.bin` is `~354 KB` and stripped `libsgtap.so` (`AA=1`) is `~361 KB`, pushing single-file OTA `need_kb` to `~560+ KB` — re-measure live free space and keep headroom before next OTA.

## Next Steps
1. Joint live test of Manual v2 + Resin Profile Tilt/Wait binding + Anti-Warp Calibration Zone on `s4u12k_revB`.
2. **Rebuild Windows CFW Builder `.exe` (`cfw-builder` release)** after publishing the next signed CFW release (`v1.5.5+`): run `gh workflow run build-windows-app.yml -f patches_release_tag=v<X.Y.Z>`.
