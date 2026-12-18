---
name: sgtap-module-safety
description: >-
  Safety checklist and skeleton for adding or changing a libsgtap C module or any
  memory patch point in mods/src/sgtap/ (signature tables, kill switch, SG_* macros,
  fork/vfork rules, glibc 2.28 limits). Use whenever you touch sgaddr.h, a *_sig_target[]
  table, write to the app's memory (print struct P / machine settings), or create a new sg*.c module.
---

# libsgtap Module & Patch-Point Safety

`libsgtap.so` is preloaded into the stock `chitu` app. A wrong address or write can move the Z axis, tilt or UV on a real printer, so every patch point is guarded. Cross-layer wiring (Tcl whitelist, WebGUI) is in the `cfw-feature` skill; this skill covers only the C module itself.

## 1. Module skeleton (copy `mods/src/sgtap/sgzlift.c`, the smallest recent module)

1. File `sg<name>.c`, `#include`d from `sgtap.c` (order matters, see the include list near the end of `sgtap.c`). Header comment: purpose, settings file, command, **kill switch**, `live.json` key.
2. State: `static int <p>_ok;` stays `0` until every check in `sg<p>_init()` passes. Every entry point (`_step`, `_cmd`, `_json`) starts with `if (!<p>_ok) return ...;` (`_json` emits `"<key>":null`).
3. `sg<p>_init()`: return early if the dependency module is not ok (e.g. `!w_ok`), if `access("/customer/mod/sg<p>_disable", F_OK) == 0`, or if **any** word of `<p>_sig_target[]` differs from the running binary (`HW(addr) != word`). Only then load saved settings and set `<p>_ok = 1`.
4. Hooks: declare the `_init/_step/_cmd/_json` prototypes in the caller (`sgwait.c` for 20 Hz work, `sgweb.c` for commands and `live.json`), as `sgzl_*` does.
5. Settings persist as a small file in `sg_csvdir` (`write_small` / `read_small` / `parse_nums`); validate ranges on read and on command.
6. Document the kill switch in `docs/ARCHITECTURE.md` (Kill switches list) and add a `docs/*.txt` note for any new RE finding.

## 2. Patch points (`sgaddr.h`)

- Every address / struct offset is a per-target macro in `sgaddr.h` for **all 6 targets**. Prefer offsets derived from an existing anchor (e.g. `SG_PO_ZT`) so they stay portable.
- Every new patch point gets signature words (`{addr, word}`) in `<p>_sig_target[]` for **each** target branch. Choose instruction words around the patched code, not the value you write.
- Feature code checks only `SG_*` capability macros, never `SGTAP_TARGET_*` model `#ifdef`s. New hardware difference → new `SG_*` macro defined in every target block + documented in the header comment and `docs/printers/README.md`.
- Store aligned words; keep written values inside the stock limits; respect `SG_READONLY` (observe-only build) for every store.
- Verify: `python3 tools/analysis/check_addrs.py` must report 100 % match for all targets that have `work/` unpacked (tell the user which ones were skipped).

## 3. Process rules (chitu forks and vforks)

- Preload code must be fork- and vfork-safe (`is_owner()` guards, atfork handler). **Start threads only from the writer tick, once per process**; a thread created at init dies in the app's fork.
- Plan per-layer work at the **start of the exposure**; waits can be 50 ms. Layer numbers are 0-based in the app, 1-based in the dashboard. `P` stays valid after a job until the finish screen is dismissed.
- No blocking I/O or long locks in the tick path; no `malloc` in hot paths.

## 4. libc and build limits

- Build only with `tools/build_sgtap.sh` (glibc 2.28, `-nostdlib -Wl,-z,defs -std=gnu11`, 32-bit `time_t`/`off_t`).
- Never use `strtol`, `strtoull`, `atoi`, `sscanf`, `scanf` (→ `__isoc23_*`). Use `parse_nums` and other helpers in `sgtap.c` / `sgweb.c`.
- Zero warnings. The script fails on symbols newer than glibc 2.28 or unversioned undefined symbols.

## 5. Before declaring done

1. `WORK=work/s4u12k_v154B AA=1 tools/build_sgtap.sh` (iteration; 6-target cross-build only for a release).
2. `python3 tools/analysis/check_addrs.py` if `sgaddr.h` or any `*_sig_target[]` changed.
3. Pure logic goes in a host-testable file (see the `host-tests` skill).
4. Live test only via the `live-deploy` skill with the owner's approval; a new `libsgtap.so` needs a **full power cycle**.
5. Update `STATUS.md` (one line).
