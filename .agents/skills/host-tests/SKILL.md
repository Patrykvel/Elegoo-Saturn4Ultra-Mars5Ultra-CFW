---
name: host-tests
description: Compile-check and run libsgtap & helper host/on-printer tests (sgautotest, sgdltest, sgpeeltest, sgcurvetest, sgheattest, sglayertest, sgefctest, sgxytest, sgawtest, sgmxtest, test_diag_redaction.py, sgwtest, pty tests). Use after changing sgauto.h, sgdl.c, sgpeel.c, sgcurve.h, sgheat_ctl.h, sglayer_cc.h, sgefcalg.h, sgxyalg.h, sgawalg.h, sgmxmask.h, sgwait.c, sglog.c, or sgwebd.tcl redaction.
---

# libsgtap & Helper Host Tests

## Environment

Host `gcc`, `python3`, and `arm-linux-gnueabihf-gcc` are all installed. If host `gcc` is missing on another machine, fall back to the ARM compile-check below and never claim a test "passed" when it was only compiled.

## Test Map

| Test | Covers | Type | Command |
|---|---|---|---|
| `sgautotest.c` | `sgauto.h` Full Auto Tilt Physics v2.1 (presets, raft, neck guard, viscosity index, wave feedback, S4U + M5U scaling) | host C | `gcc -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -o /tmp/sgautotest mods/src/sgtap/sgautotest.c -lm && /tmp/sgautotest` **and M5U:** `gcc -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -DSP_LCD_AREA_CM2=128.0 -DSGAUTO_LCD_MM_H=80.64 -o /tmp/sgautotest_m5u mods/src/sgtap/sgautotest.c -lm && /tmp/sgautotest_m5u` |
| `sgdltest.c` | `sgdl.c` Dynamic Lift (Manual + Full Auto anti-windup, `dl_ctl_geom_auto`, probe recovery) | host C | `gcc -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -o /tmp/sgdltest mods/src/sgtap/sgdltest.c -lm && /tmp/sgdltest` |
| `sgpeeltest.c` | `sgpeel.c` peel detector (geometry gate, brake lead `sp_deff`, `long_single`, `pure_supports`, 18 `tilt_reason` codes) | host C | `gcc -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -o /tmp/sgpeeltest mods/src/sgtap/sgpeeltest.c -lm && /tmp/sgpeeltest` |
| `sgcurvetest.c` | `sgcurve.h` peel waveform scanner (`shape_r`, `work_gdeg`, M-peak, chatter, plateau, wait tail) | host C | `gcc -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -o /tmp/sgcurvetest mods/src/sgtap/sgcurvetest.c -lm && /tmp/sgcurvetest` |
| `sgheattest.c` | `sgheat_ctl.h` 16K vat heating (warm-up plateau guard, Viscosity Auto-Heat Boost) | host C | `gcc -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -o /tmp/sgheattest mods/src/sgtap/sgheattest.c -lm && /tmp/sgheattest` |
| `sglayertest.c` | `sglayer_cc.h` RLE scanline connected-components (`max_island_cm2`, `island_count`, cavities, overflow) | host C | `gcc -O2 -Wall -Wextra -Werror -o /tmp/sglayertest mods/src/sgtap/sglayertest.c -lm && /tmp/sglayertest` |
| `sgefctest.c` | `sgefcalg.h` Elephant Foot RLE erosion, edge dimming, 6-zone cal | host C | `gcc -O2 -Wall -Wextra -Werror -o /tmp/sgefctest mods/src/sgtap/sgefctest.c -lm && /tmp/sgefctest` |
| `sgxytest.c` | `sgxyalg.h` RLE-domain XY shrinkage scaler (AA, Nearest, clipping) | host C | `gcc -O2 -Wall -Wextra -Werror -Wno-unused-function -o /tmp/sgxytest mods/src/sgtap/sgxytest.c -lm && /tmp/sgxytest` |
| `sgawtest.c` | `sgawalg.h` Anti-Warp streaming 2/3-pass partial exposure masks | host C | `gcc -O2 -Wall -Wextra -Werror -o /tmp/sgawtest mods/src/sgtap/sgawtest.c -lm && /tmp/sgawtest` |
| `sgmxtest.c` | `sgmxmask.h` RLE masks | host C + Py | `gcc -O2 -o /tmp/sgmxtest mods/src/sgtap/sgmxtest.c && /tmp/sgmxtest DUMP.bin OUT`, then `python3 tools/analysis/mx_mask_check.py` (see header) |
| `tools/test_diag_redaction.py` | `sgwebd.tcl` `redact_sed` filter for `GET /api/diag` | host Py | `python3 -m unittest tools/test_diag_redaction.py` |
| Tilt Sim Lab (C SIL + ML) | End-to-end closed-loop `libsgtap` SIL bridge (`sgauto.h`, `sgdl.c`, `sgpeel.c`, `sgcurve.h`) & ML | host C + Py | `make -C /home/patryk/tilt-sim-lab all asan test && /home/patryk/tilt-sim-lab/build/sil_asan_smoke` *(use `/home/patryk/tilt-sim-lab/.venv/bin/python` for `sim.physics_ml` / `numpy`)* |
| `sgwtest.c` | Wait Times Testing module (`#include`d by `sgtap.c`, not standalone) | built into lib | build with `tools/build_sgtap.sh` |
| `sgtest.c`, `sglogtest.c`, `sgspitest.c`, `sgdisptest.c` | preload, logger (pty gauge), SPI tracer, LCD command | **on printer** (`/tmp`) | built by `tools/build_sgtap.sh` into `build/sgtap/`; run lines in each header; requires owner approval (`live-deploy` rules) |

`sgauto.h`, `sgdl.c`, `sgpeel.c`, `sgcurve.h`, `sgheat_ctl.h`, `sglayer_cc.h`, `sgefcalg.h`, `sgxyalg.h`, `sgawalg.h`, and `sgmxmask.h` must stay pure C with `#ifndef` defaults so the host tests keep building cleanly.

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
