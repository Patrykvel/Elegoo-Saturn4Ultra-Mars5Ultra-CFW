---
name: host-tests
description: Compile-check and run libsgtap & helper host/on-printer tests (sgdltest, sgpeeltest, sgefctest, sgxytest, sgmxtest, test_diag_redaction.py, sgwtest, pty tests). Use after changing sgdl.c, sgpeel.c, sgefcalg.h, sgxyalg.h, sgmxmask.h, sgwait.c, sglog.c, or sgwebd.tcl redaction.
---

# libsgtap & Helper Host Tests

## Environment

Host `gcc`, `python3`, and `arm-linux-gnueabihf-gcc` are all installed. If host `gcc` is missing on another machine, fall back to the ARM compile-check below and never claim a test "passed" when it was only compiled.

## Test Map

| Test | Covers | Type | Command |
|---|---|---|---|
| `sgdltest.c` | `sgdl.c` Dynamic Lift model | host C | `gcc -Wall -Wextra -Werror -o /tmp/sgdltest mods/src/sgtap/sgdltest.c -lm && /tmp/sgdltest` |
| `sgpeeltest.c` | `sgpeel.c` peel detector (geometry gate, nopeel, islands, `reb_lost`) | host C | `gcc -Wall -Wextra -Werror -o /tmp/sgpeeltest mods/src/sgtap/sgpeeltest.c -lm && /tmp/sgpeeltest` |
| `sglayertest.c` | `sglayer_cc.h` RLE scanline connected-components (`max_island_cm2`, `island_count`, recycling, overflow) | host C | `gcc -O2 -Wall -Wextra -Werror -o /tmp/sglayertest mods/src/sgtap/sglayertest.c -lm && /tmp/sglayertest` |
| `sgefctest.c` | `sgefcalg.h` Elephant Foot RLE erosion, edge dimming, 6-zone cal | host C | `gcc -O2 -Wall -Wextra -Werror -o /tmp/sgefctest mods/src/sgtap/sgefctest.c -lm && /tmp/sgefctest` |
| `sgxytest.c` | `sgxyalg.h` RLE-domain XY shrinkage scaler (AA, Nearest, clipping) | host C | `gcc -O2 -Wall -Wextra -Werror -Wno-unused-function -o /tmp/sgxytest mods/src/sgtap/sgxytest.c -lm && /tmp/sgxytest` |
| `sgmxtest.c` | `sgmxmask.h` RLE masks | host C + Py | `gcc -O2 -o /tmp/sgmxtest mods/src/sgtap/sgmxtest.c && /tmp/sgmxtest DUMP.bin OUT`, then `python3 tools/analysis/mx_mask_check.py` (see header) |
| `tools/test_diag_redaction.py` | `sgwebd.tcl` `redact_sed` filter for `GET /api/diag` | host Py | `python3 -m unittest tools/test_diag_redaction.py` |
| `sgwtest.c` | Wait Times Testing module (`#include`d by `sgtap.c`, not standalone) | built into lib | build with `tools/build_sgtap.sh` |
| `sgtest.c`, `sglogtest.c`, `sgspitest.c`, `sgdisptest.c` | preload, logger (pty gauge), SPI tracer, LCD command | **on printer** (`/tmp`) | built by `tools/build_sgtap.sh` into `build/sgtap/`; run lines in each header; requires owner approval (`live-deploy` rules) |

`sgdl.c`, `sgpeel.c`, `sgefcalg.h`, `sgxyalg.h`, and `sgmxmask.h` must stay pure C with `#ifndef` defaults so the host tests keep building cleanly.

## Compile-Check Without a Host Compiler

```bash
cd mods/src/sgtap
for t in sgdltest sgpeeltest sgefctest sgmxtest; do
  arm-linux-gnueabihf-gcc -std=gnu11 -U_TIME_BITS -U_FILE_OFFSET_BITS -Wall -Wextra -Werror \
    -c -o /tmp/$t.o $t.c || echo "FAIL $t"
done
arm-linux-gnueabihf-gcc -std=gnu11 -U_TIME_BITS -U_FILE_OFFSET_BITS -Wall -Wextra -Werror \
  -Wno-unused-function -c -o /tmp/sgxytest.o sgxytest.c || echo "FAIL sgxytest"
```

For the full library use `WORK=work/s4u12k_v154B AA=1 tools/build_sgtap.sh` (and `WORK=work/s4u12k_v154B tools/build_sgcam.sh` when `sgcam.c` changed).

## Known Pitfalls

- `sgxytest.c` includes `sgxyalg.h` → `sgmxmask.h`, whose unused `mxm_build*` static helpers trigger `-Werror=unused-function`; pass `-Wno-unused-function` when compiling `sgxytest.c`.
- `sgmxtest` compiles on host but needs a captured SPI `DUMP.bin` input to execute.
- When a struct in `sgdl.c` / `sgpeel.c` gains a field, update every initializer in the tests (`-Wmissing-field-initializers`; do not drop `-Werror`).
- When a default in `sp_cfg_defaults()` changes (e.g. `min_deg` 40 → 45), tests depending on it must set the value explicitly (`test_large_flat_rebound_guard` sets `cfg.min_deg = 40`).

## Rules

- Every change to detector, RLE algorithm, or `/api/diag` redaction logic comes with a new test case in the matching test file.
- Report exactly what ran: "compiled only (ARM)" vs "executed on host" vs "executed on printer".
- Update `STATUS.md` only with the result that actually happened.
