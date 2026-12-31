---
name: sgtap-module-safety
description: Safety checklist and skeleton for libsgtap C modules and memory patch points in mods/src/sgtap/. Use when touching sgaddr.h, *_sig_target[], app memory writes, or sg*.c modules.
---

# libsgtap Module & Patch-Point Safety

`libsgtap.so` is preloaded into the stock `chitu` app. A wrong address or write can move the Z axis, tilt or UV on a real printer, so every patch point is guarded. Cross-layer wiring (Tcl whitelist, WebGUI) is in `cfw-feature`; SPI/FPGA/RLE display work is in `rle-display-pipeline`.

## 1. Module Skeleton (copy `mods/src/sgtap/sgzlift.c`, the smallest recent module)

1. File `sg<name>.c`, `#include`d from `sgtap.c` (order matters, see the include list near the end of `sgtap.c`). Header comment: purpose, settings file, command, **kill switch**, `live.json` key.
2. State: `static int <p>_ok;` stays `0` until every check in `sg<p>_init()` passes. Every entry point (`_step`, `_cmd`, `_json`) starts with `if (!<p>_ok) return ...;` (`_json` emits `"<key>":null`).
3. `sg<p>_init()`: return early if the dependency module is not ok (e.g. `!w_ok`), if `access("/customer/mod/sg<p>_disable", F_OK) == 0`, or if **any** word of `<p>_sig_target[]` differs from the running binary (`HW(addr) != word`). Only then load saved settings and set `<p>_ok = 1`.
4. Hooks: declare the `_init/_step/_cmd/_json` prototypes in the caller (`sgwait.c` for 20 Hz work, `sgweb.c` for commands and `live.json`), as `sgzl_*` does.
5. Settings persist as a small file in `sg_csvdir` (`write_small` / `read_small` / `parse_nums`); validate ranges on read and on command, and always check save/probe return codes.
6. Document the kill switch in `docs/ARCHITECTURE.md` (Kill switches list) and add a `docs/*.txt` note for any new RE finding.

## 2. Patch Points (`sgaddr.h`) & Binary Patches

- Every address / struct offset is a per-target macro in `sgaddr.h` for **all 6 targets**. Prefer offsets derived from an existing anchor (e.g. `SG_PO_ZT`) so they stay portable.
- Every new patch point gets signature words (`{addr, word}`) in `<p>_sig_target[]` for **each** target branch. Choose instruction words around the patched code, not the value you write.
- Feature code checks only `SG_*` capability macros, never `SGTAP_TARGET_*` model `#ifdef`s. New hardware difference → new `SG_*` macro defined in every target block + documented in the header comment and `docs/printers/README.md`.
- Store aligned words; keep written values inside the stock limits; respect `SG_READONLY` (observe-only build) for every store.
- **AA=0 parity (`sgnoaa.c`):** when adding symbols inside `#ifdef SGTAP_AA` called from shared code, add no-op stubs in `sgnoaa.c` and compile-check `AA=0`.
- **Kernel module patches (`tools/patch_cs1237.py`):** binary patches to stock `.ko` drivers (`cs1237_fix.ko` on 12K/M5U) must assert exact stock MD5 and exact instruction bytes at every patch site before modifying anything.
- Verify: `python3 tools/analysis/check_addrs.py` must report 100 % match for all targets that have `work/` unpacked (tell the user which ones were skipped).

## 3. Active Motion & Process Rules

- **Fork/vfork safety:** preload code must be fork- and vfork-safe (`is_owner()` guards, atfork handler). **Start threads only from the writer tick, once per process**; a thread created at init dies in the app's fork.
- **Per-layer timing:** plan per-layer work at the **start of the exposure**; waits can be 50 ms. Layer numbers are 0-based in the app, 1-based in the dashboard. `P` stays valid after a job until the finish screen is dismissed.
- **Active Z/motion guards (`sgvat.c`, `sglevel.c`):** command motion only when idle/safe (or in explicitly guarded print-start phases), skip Vat Debris Guard probing during 16K pre-print `HEAT` phase, verify strain-gauge tare/sanity before probing, support instant `SG_Z_STOP` abort, and check return values on every motion/save step.
- **TMC5130 `T_RREG` trap (`sgtilt.c`):** stock `T_RREG` (`t_read()`) reads every register twice and logs `[fq6630][Info]..:addr <reg>` on mismatch. Never poll fast-changing registers (e.g. `R_VACTUAL`) in 100 Hz `sp_poll()` — derive velocity via `Δx/Δt` from already-read `XACTUAL` instead.
- **Full Auto vs Manual isolation (`sgtilt.c`, `sgdl.c`, `sgauto.h`):** Full Auto (`dl_ctl_update_auto`, `dl_ctl_geom_auto`, `sgauto.h`) is a non-destructive overlay; keep Manual paths (`dl_ctl_update`, `dl_ctl_geom_cav`, saved config files) untouched.
- **Tilt Physics pre-change guardrail:** before changing Tilt/Lift/Wait algorithm code (`sgauto.h`, `sgdl.c`, `sgpeel.c`, `sgcurve.h`, `sgtilt.c`, `sgwait.c`), read `docs/tilt_physics_notes.md` (EN primary; `_PL.md` companion), the active plan (`docs/plans/plan_tilt_physics_v2.1.md` / `v2.2.md`), and `docs/tilt_log_cases.md`. Scale any new force/squish/geometry threshold across S4U vs Mars 5 Ultra via `SP_LCD_AREA_CM2`, `sgauto_sq_scale()`, `SG_LCD_MM_H`, and `SG_PEEL_PEAKMIN`; validate with host ASan/UBSan tests (both S4U and M5U `sgautotest`) and Tilt Sim Lab A/B / `log_audit.py --sim` (`0` new `HIGH` alerts, `0` `EARLY_STOP`/`OVERLOAD_RUN`, no regressions on `KorokDiorama`, `suction`, `Aaliyah`). Always write new/updated Tilt docs in **EN primary** first (with `_PL.md` companion).
- No blocking I/O or long locks in the tick path; no `malloc` in hot paths.

## 4. libc and Build Limits

- Build only with `tools/build_sgtap.sh` (glibc 2.28, `-nostdlib -Wl,-z,defs -std=gnu11`, 32-bit `time_t`/`off_t`).
- Never use `strtol`, `strtoull`, `atoi`, `sscanf`, `scanf` (→ `__isoc23_*`). Use `parse_nums` and other helpers in `sgtap.c` / `sgweb.c`.
- Zero warnings. The script fails on symbols newer than glibc 2.28 or unversioned undefined symbols.

## 5. Before Declaring Done

1. `WORK=work/s4u12k_v154B AA=1 tools/build_sgtap.sh` (iteration; 6-target cross-build only for a release; add `AA=0` if `sgnoaa.c` / `SGTAP_AA` changed).
2. `python3 tools/analysis/check_addrs.py` if `sgaddr.h` or any `*_sig_target[]` changed.
3. Pure logic goes in a host-testable file (see `host-tests`).
4. Live test only via `live-deploy` when explicitly asked by the owner; a new `libsgtap.so` needs a **full power cycle**.
5. Update `STATUS.md` (one line).
