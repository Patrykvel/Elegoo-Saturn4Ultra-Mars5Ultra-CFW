---
name: host-tests
description: >-
  Compile-check and run the libsgtap unit/host tests (sgdltest, sgpeeltest, sgmxtest, sgwtest and the
  on-printer pty tests). Use after changing sgdl.c, sgpeel.c, sgmxmask.h, sgwait.c or sglog.c, or when asked
  to run tests for the C library.
---

# libsgtap Host Tests

## Environment fact (check first)

Host `gcc` may be missing (the dev machine is WSL x86_64 and originally had only `arm-linux-gnueabihf-gcc`; check `which gcc`). So:

- **Compile-check works** (ARM compiler, no execution) and catches warnings/type errors.
- **Running** the host tests needs a host `gcc`. If missing, tell the user: `sudo apt update && sudo apt install -y gcc`. Never claim a test "passed" when it was only compiled.

## Test map

| Test | Covers | Type | Command |
|---|---|---|---|
| `sgdltest.c` | `sgdl.c` Dynamic Lift model | host | `gcc -Wall -Wextra -Werror -o /tmp/sgdltest mods/src/sgtap/sgdltest.c -lm && /tmp/sgdltest` |
| `sgpeeltest.c` | `sgpeel.c` peel detector (geometry gate, nopeel, islands) | host | same pattern with `sgpeeltest` |
| `sgmxtest.c` | `sgmxmask.h` RLE masks | host + Python | `gcc -O2 -o /tmp/sgmxtest ... && /tmp/sgmxtest DUMP.bin OUT`, then `python3 tools/analysis/mx_mask_check.py` (see header) |
| `sgwtest.c` | Wait Times Testing module (`#include`d by `sgtap.c`, not standalone) | built into the library | build with `tools/build_sgtap.sh` |
| `sgtest.c`, `sglogtest.c`, `sgspitest.c`, `sgdisptest.c` | preload, logger (pty gauge), SPI tracer, LCD command | **on the printer** from `/tmp` | built by `tools/build_sgtap.sh` into `build/sgtap/`; run lines are in each file header; needs the owner's approval (`live-deploy` rules) |

`sgdl.c` and `sgpeel.c` must stay pure C with `#ifndef` defaults so the host tests keep building.

## Compile-check without a host compiler

```bash
cd mods/src/sgtap
for t in sgdltest sgpeeltest sgmxtest; do
  arm-linux-gnueabihf-gcc -std=gnu11 -U_TIME_BITS -U_FILE_OFFSET_BITS -Wall -Wextra -Werror \
    -c -o /tmp/$t.o $t.c || echo "FAIL $t"
done
```

Run it after every edit to `sgdl.c`, `sgpeel.c`, `sgmxmask.h` or the test files. For the full library use `WORK=work/s4u12k_v154B AA=1 tools/build_sgtap.sh`.

## Known state (2026-12-18)

Host `gcc` is installed now. `sgdltest` (`all sgdl tests passed`) and `sgpeeltest` (`ALL SMART PEEL UNIT TESTS PASSED!`) build with `gcc -Wall -Wextra -Werror ... -lm` and pass. `sgmxtest` compiles but was not run (it needs a display `DUMP.bin` input, see its header). Build the tests with `-lm`.

Pitfalls found: when a struct in `sgdl.c` / `sgpeel.c` gains a field, update every initializer in the tests (`-Wmissing-field-initializers`; do not drop `-Werror`). When a default in `sp_cfg_defaults()` changes (e.g. `min_deg` 40 → 45 in v1.20), tests that depend on it must set the value explicitly (`test_large_flat_rebound_guard` now sets `cfg.min_deg = 40`).

## Rules

- A change to detector logic comes with a new test case in the matching `*test.c` (e.g. `test_multipart_island_nopeel_relaxed`).
- Report exactly what ran: "compiled only (ARM)" vs "executed on host" vs "executed on printer".
- Update `STATUS.md` only with the result that actually happened.
