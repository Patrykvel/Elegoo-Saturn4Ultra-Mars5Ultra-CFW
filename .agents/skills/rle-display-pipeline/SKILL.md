---
name: rle-display-pipeline
description: Architecture, safety rules, geometry constraints, and testing workflow for the SPI/FPGA RLE LCD display pipeline (sgspi.c, sgdisp.c, sgmx.c, sgmxmask.h, sgefc.c, sgefcalg.h, sgxyalg.h, sglayer.c, sgnoaa.c).
---

# SPI / FPGA RLE Display Pipeline

Use when touching LCD/SPI layer capture, Multi Exposure, Elephant Foot Compensation (EFC), XY shrinkage scaling, live layer preview, or display/UV control in `mods/src/sgtap/`.

## 1. Module Map & Include Order (`sgtap.c`)

`sgtap.c` includes the display stack in order (gated by `-DSGTAP_AA`, with no-op stand-ins in `sgnoaa.c` when `AA=0`):

| File | Role |
|---|---|
| `sgspi.c` | Passive `/dev/spidev0.0` tap (`FPGATRACE` CSV, `FPGADUMP` raw layer dumps; kill switch `sgspi_disable`). |
| `sgdisp.c` | Safe LCD image draw & UV/fan control (Rev A SoC `pwm0` vs Rev B FPGA `SG_DSP_PWM_GET`). |
| `sgmx.c`, `sgmxmask.h` | Multi Exposure (1/2/4/6/8-zone RLE masking, mid-exposure swap thread) & `DRYRUN` UV-cut mode (`sgmx_disable`). |
| `sgefc.c`, `sgefcalg.h`, `sgxyalg.h` | Elephant Foot Compensation (2-Stage Core+Edge, 1-Stage Erosion, Edge Dimming, 6-Zone Cal) & RLE-domain XY shrinkage scaler (`sgefc_disable`). |
| `sgaw.c`, `sgawalg.h` | Anti-Warp streaming 2/3-pass partial exposure for normal layers (default OFF; `sgaw_disable` or `sgefc_disable`). |
| `sglayer.c`, `sglayer_cc.h` | Passive streaming RLE downsampler (`640×360` max-pool `/tmp/sgweb/layer.pgm`, `LP_MIN_VAL=8` AA gray floor for geometry/CC/cavities, 600 ms burst timeout, `sglayer_geom_ex(out, use_envelope)` for exact UV-latch read; `sglayer_disable`). |
| `sgnoaa.c` | Stand-in stubs for `AA=0` builds. **Every new symbol called outside `#ifdef SGTAP_AA` must get a matching stub here.** |

## 2. Stream Format & Printer Geometry Invariants

- **SPI framing:** chitu sends layer images as `0x800`-byte `0x3c + payload` packets on `/dev/spidev0.0` (0x29 = UV on, 0x28 = UV off, 0x1a = 8-byte param).
- **Half-row RLE encoding:** Every row consists of **two independent half-rows** of `MXM_HALFPX = SG_LCD_W / 2` pixels (`2 * SG_LCD_H` half-rows total). Bytes `>= 0x80` set pixel gray value (`0x80` = black, `0xff` = full white); following bytes `< 0x80` add repeat counts up to `SG_RLE_MAXRUN`. Never let a run cross the left/right half-row boundary (`MXM_HALFPX`).
- **Non-square pixels & mirroring:** Always compute physical sizes from `SG_LCD_W`, `SG_LCD_H`, `SG_LCD_MM_W`, `SG_LCD_MM_H` (16K: `14×19 µm`, 12K: `19×24 µm`, M5U: `18×18 µm`). Account for `SG_STREAM_MIRX` / `SG_STREAM_MIRY` (all 6 current targets are `1, 1` = 180° rotated relative to plate).
- **Self-write filtering:** Any module writing its own RLE frames to `/dev/spidev0.0` must tag/skip its own `tid` (like `mx_tid`) so `sgspi.c`, `sgmx.c`, and `sglayer.c` never re-ingest swapped frames.

## 3. Real-Time & Safety Rules

- **Pure C algorithmic headers:** Keep pure RLE transforms in standalone headers (`sgmxmask.h`, `sgefcalg.h`, `sgxyalg.h`) with zero `sgtap.c` dependencies so host unit tests compile cleanly across 16K/12K/M5U macro sets.
- **Zero heap allocations in the hot path:** Use static BSS workspaces (e.g. `sgefcalg.h` 64-row sliding window, `sglayer.c` static framebuffer) or buffers allocated once on arm/freed on disarm from the writer tick. Never `malloc` per layer or inside SPI `write()` wrappers.
- **Fail-safe exposure dose:** Mid-exposure swaps (`sgmx.c`, `sgefc.c` 2-Stage) may cut dose slightly short on error, **never long**. Abort cleanly if UV duty changes, write fails, or exposure flag drops.
- **No-UV LCD modes:** `sgdisp.c` / `sglevel.c` (`lvlblink`) must enforce `UV = 0%` and auto-stop on print start or timeout.

## 4. Verification Workflow

1. **Host unit tests (mandatory after any `sg*mask.h` / `sg*alg.h` edit):**
   ```bash
   gcc -O2 -Wall -Wextra -Werror -o /tmp/sglayertest mods/src/sgtap/sglayertest.c -lm && /tmp/sglayertest
   gcc -O2 -Wall -Wextra -Werror -o /tmp/sgefctest mods/src/sgtap/sgefctest.c -lm && /tmp/sgefctest
   gcc -O2 -Wall -Wextra -Werror -Wno-unused-function -o /tmp/sgxytest mods/src/sgtap/sgxytest.c -lm && /tmp/sgxytest
   gcc -O2 -Wall -Wextra -Werror -o /tmp/sgawtest mods/src/sgtap/sgawtest.c -lm && /tmp/sgawtest
   ```
   For `sgmxmask.h`, also compile `sgmxtest.c` and verify masks with `python3 tools/analysis/mx_mask_check.py`.
2. **Dual-variant ARM compile check:**
   - Standard iteration: `WORK=work/s4u12k_v154B AA=1 tools/build_sgtap.sh`
   - Whenever `sgnoaa.c` or `#ifdef SGTAP_AA` boundaries change: also verify `WORK=work/s4u12k_v154B AA=0 tools/build_sgtap.sh`.
3. **Safe dry-run on printer (with owner approval, vat removed):**
   - `touch /media/mmcblk0p2/sglog/DRYRUN` (cuts UV for one job; auto-clears ~5 s after finish; check `live.json` `mx.dry`).
   - Optionally `touch /media/mmcblk0p2/sgcap/FPGATRACE /media/mmcblk0p2/sgcap/FPGADUMP` to capture raw SPI bursts, then inspect offline with `python3 tools/analysis/fpga_layer_dump.py` and `tools/analysis/fpga_trace.py`.
