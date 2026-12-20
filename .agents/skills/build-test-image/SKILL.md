---
name: build-test-image
description: Build a single-target test/custom ChituUpgrade.bin (e.g. 16K GAUGE40=1|dumpbl|recover) with minimal token output and MD5 verification.
---

# Single-Target Test Image Build

Use when the user asks to build a `ChituUpgrade.bin` for **one specific target** (e.g. a tester build or 16K STM32G0 gauge test). For owner live-deploy iteration use `live-deploy`; for 6-target releases use `release-fleet`.

## Target `WORK=` Map

| Target | `WORK=` | `GAUGE40` allowed |
|---|---|---|
| `s4u16k_revA` | `work/s4u16k_v159` | `0`, `1`, `dumpbl`, `recover` |
| `s4u16k_revB` | `work/s4u16k_v157B` | `0`, `1`, `dumpbl`, `recover` |
| `s4u12k_revA` | `work/s4u12k_v153` | `0` only |
| `s4u12k_revB` | `work/s4u12k_v154B` | `0` only |
| `m5u_revA` | `work/m5u_v143` | `0` only |
| `m5u_revB` | `work/m5u_v151B` | `0` only |

## Rules (Zero Extra Exploration)

- **Do not read `tools/build_mod.sh` or `tools/targets.py`** unless a build fails.
- Always pass **`RELEASE=1`** when building for another person (uses `mods/release/shadow`, or `shadow_m5u` for M5U — never leak dev `mods/customer/mod/shadow`).
- Always run `tools/build_mod.sh` **outside the sandbox** (`fakeroot`) and **sequentially** (shared `build/`).
- When `GAUGE40=1` or `GAUGE40=dumpbl` is requested for a tester, **always also build `GAUGE40=recover`** (stock 5 Hz with header version `1.1.7`) as the rollback image.
- **USB image vs WebGUI bundle:** `cfw_update_<target>.tar.gz` only contains `/customer/mod/*`! Whenever `GAUGE40!=0` or `chitu` changes, tell the user to flash **`out/<name>/ChituUpgrade.bin`** via USB and verify MD5 on the USB stick.

## Token-Efficient Build Command

Pipe through `grep` so the verbose `METADATA DIFFERS:` section does not flood context:

```bash
WORK=<work_dir> VARIANT=normal RELEASE=1 GAUGE40=<0|1|dumpbl|recover> \
  tools/build_mod.sh <name> 2>&1 \
  | grep -E '^== (target|config)|^CPU patch|^written |^metadata identical|^content identical|ChituUpgrade\.bin|error:|ERROR'
cat out/<name>/MD5SUMS
```

Check exit code via `set -o pipefail` if chaining multiple builds, or print `MD5SUMS` right after each build.

## Pre-Built `GAUGE40` Modes (16K only)

- `GAUGE40=1`: 40 Hz CS1237 patch (`hdr_ver=1.1.6`, `date=2026-11-16`, `16 296 B`).
- `GAUGE40=dumpbl`: stock 5 Hz + `0xAA 0x04` STM32G0 bootloader dump stub (`hdr_ver=1.1.6`, `date=2026-12-20`, `16 428 B`).
- `GAUGE40=recover`: 100% stock 5 Hz recovery (`hdr_ver=1.1.7`, `date=2026-11-17`, `16 296 B`).
