# Project Status (`saturn-4-Ultra-12K-16K-CFW`)

**Branch:** `main` | **Mod version:** `RELEASE V1.5.4` | **Test printer:** 12K Rev B (`s4u12k_revB`, `V1.5.4B`, no heater, FPGA UV `hw_id=4`)
**Plan:** [`docs/plans/project-plan.md`](docs/plans/project-plan.md) | **Printer specs / target table:** [`docs/printers/README.md`](docs/printers/README.md)
**Rules for this file:** max 80 lines / ~4 KB; one line per milestone (details live in `git log`); keep last 3–5 only.

## Targets
6/6 supported: `s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B` (1,378/1,378 sig words verified). Active test build: `s4u12k_revB` (`VARIANT=normal`).

## Recently Completed
- **16K print heating** — confirmed stock range2=5 °C in backup. Narrow to 1 °C in RAM for CFW pulses, restore on release and before CFW saves. CSV adds target, decision and mode. ASan/UBSan 10 suites and mock saver passed, 12K Rev B build OK. Live 16K test pending. See docs/tank_heating.txt.
- **Vat Debris Test & Leveling Guard viscous-resin fixes (`sgvat_ctl.h`, `sgvat.c`, `sgvattest.c`, `08_layout_cal.js`)** — manual probe detects fluid relaxation with dynamic `0.8 → 2.5 s` hold extension, steps down speed (`0.6 → 0.2 → 0.1 mm/s`, up to 6 pauses), and reports amber `"viscous"` if all retries relax without rigid contact; print-start Leveling Guard (`ph == 9`) split into 2 zones (`> 1.50 mm`: `1800 g / 1.20 s` + fluid filter, `0.85–1.50 mm`: `3200 g / 0.10 s` hard-impact backstop) so normal `~1.8–2.2 kg` spring+viscous onset at `+0.90 mm` doesn't false-trip while debris remains protected; host ASan/UBSan `sgvattest` PASS.
- **Full Auto `Fast` rename, tightened DW caps, raft `visc_idx` & smooth low-Z Return S2 (`sgauto.h`, `sgtilt.c`, `sgautotest.c`, `mods/src/www/`)** — renamed `Tough` → `Fast` (`pre = 2` compatible), tightened Full Auto normal `dw_grad` to `3–5 / 5–8 / 8–13 g/s` on `40 Hz` (`2.1–3.5 / 2.5–4.0 / 3.2–5.2 g` + `+1.5 g` noise headroom for 16K), skipped `in_raft` from `visc_idx` + gated `visc` on `visc_n >= 2` (eliminates false `Viscous 2.0×` on wide rafts while preserving `1.4×` thick-resin low-Z detection), and replaced binary low-Z `3000 g` / `10 cm²` Return S2 thresholds with smooth ramps (eliminates post-raft `78 ↔ 118 °/s` oscillation).
- **Live Force KPI strip redesign & 5 new design-system tokens (`00_design_system.css`, `02_cards.css`, `04_force.html`, `01_core.js`, `02_chart.js`, `11_cards_ux.js`, `GUI_STYLE.md`)** — fixed `.force-hero` width (`--force-hero-w`) eliminating layout jitter on 4–5 digit force swings, capped `#curvesvg` height (`--strip-wave-h`), added recessed telemetry footer (`--tile-foot-bg`), subtle status glow (`--tile-tint-warn`/`--tile-tint-bad`), 4+4 `Active Logic` bar (`Geometry → DW → DL → DT`), merged `Phase & Signals` tile, and full `islands` wording.
- **Manual v2 (Stages 1–3) + Resin Profile Tilt & Wait binding (`sgauto.h`, `sgdl.c`, `sgwait.c`, `sgtilt.c`, `sgexpo.c`, `sgweb.c`, `sgwebd.tcl`, `mods/src/www/`, `sgdltest.c`, `sgautotest.c`)** — backward-compatible `MANUAL_ADV` / `manadv` overlay (shared `Fixed N`/`Auto-N` raft + `0–10 L` post-raft Return S2 ramp, DW `g/s` rate / `Auto` window `0.5 s @ 40 Hz` / `1.0 s @ 5 Hz` / area-scaling / min `0.3 s`, DL `Stress (g/cm²)` + `Neck guard` + `Anti-Windup` + `min_ds`/`ramp%`, Return Squish Guard, `Load Auto base`, live `Last` waveform replay in DW & DT simulators, and Resin Profile `#tauto` + `#wait/#wearly/#tilt/#dl/#peel/#man` support).
## Known Gaps
- **`/customer` free-space budget (`s4u12k_revB`):** `828 KB` free measured live (`df -k /customer`); UBIFS already compresses text internally, while `app.gz.bin` (`~189 KB`) → `/tmp/sgweb/index.html` (`58 MB` free tmpfs) drops `cfw_update.sh` `need_kb` from `~853 KB` to `~393 KB` (`~435 KB` headroom).
- **Mars 5 Ultra (`m5u_*`):** first live print pending to confirm `SG_PEEL_PEAKMIN = 180 g` buoyancy floor via `peel_log.csv`.

## Next Steps
1. Audit full `Tough` test print log (`log_audit.py`): verify `0.4 s` DW window, `t_tail` `15 g` fix, 4-layer post-raft `Return S2` ramp, AND fix `is_lowz`/`in_raft` `visc_idx` over-estimation (`2.0×` during wide raft vs `~0.8–0.95×` body; gate `SGAUTO_F_VISC_SLOW` on `visc_n >= 2` / `visc_cls >= VISCOUS` so it doesn't clash with `Resin Learning`).
2. Joint live test of Manual v2 + Resin Profile Tilt/Wait binding + Anti-Warp Calibration Zone on `s4u12k_revB`.
3. **Rebuild Windows CFW Builder `.exe` (`cfw-builder` release)** after publishing the next signed CFW release (`v1.5.5+`): run `gh workflow run build-windows-app.yml -f patches_release_tag=v<X.Y.Z>`.
