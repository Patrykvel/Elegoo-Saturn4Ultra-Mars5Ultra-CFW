---
name: release-fleet
description: >-
  Build, verify, and package a multi-target CFW release across all 6 supported
  printers (s4u16k_revA, s4u16k_revB, s4u12k_revA, s4u12k_revB, m5u_revA,
  m5u_revB) producing WebGUI cfw_update_<target>.tar.gz bundles and checksums.
  Use only when the user explicitly requests a release build, version bump, or
  fleet-wide packaging.
---

# 6-Target Fleet Build & Release

Run this procedure only when the user explicitly asks to cut a release or build fleet packages (for daily iteration, use `live-deploy` instead).

## Release Policy Constraints

- **WebGUI bundles only:** Build and upload `cfw_update_<target>.tar.gz` for all 6 targets plus checksums. **Do not** create or upload `win_patches.zip` or `.sgpatch` files unless explicitly requested.
- **Never commit secrets or Elegoo files:** Never include `mods/customer/mod/shadow`, `mods/release/shadow`, `work/`, `build/`, `out/`, or `ChituUpgrade*.bin` in git.
- **Customer-volume-only:** Keep all `tools/pack.py` protections intact; never bypass UBIFS `fmt_version` 4 checks.

## Step 1 — Pre-Release Verification

1. Assemble WebGUI and verify it is in sync:
   ```bash
   python3 tools/build_www.py --check
   ```
2. Verify all 1,312 signature words across all 6 stock `chitu` binaries:
   ```bash
   python3 tools/analysis/check_addrs.py
   ```
3. Run host unit tests:
   ```bash
   gcc -o /tmp/sgdltest mods/src/sgtap/sgdltest.c && /tmp/sgdltest
   gcc -o /tmp/sgpeeltest mods/src/sgtap/sgpeeltest.c -lm && /tmp/sgpeeltest
   ```
4. Verify `mods/customer/mod/VERSION` contains the target release string (e.g. `saturn4-fw mod RELEASE V1.31 ...`).

## Step 2 — Build All 6 Targets

Use `RELEASE=1` if building with `mods/release/shadow` for public distribution; omit `RELEASE=1` for personal shadow. Replace `<tag>` with the release slug (e.g. `v131`):

```bash
WORK=work/s4u16k_v159  VARIANT=normal RELEASE=1 tools/build_mod.sh <tag>_16k_revA_normal
WORK=work/s4u16k_v157B VARIANT=normal RELEASE=1 tools/build_mod.sh <tag>_16k_revB_normal
WORK=work/s4u12k_v153  VARIANT=normal RELEASE=1 tools/build_mod.sh <tag>_12k_revA_normal
WORK=work/s4u12k_v154B VARIANT=normal RELEASE=1 tools/build_mod.sh <tag>_12k_revB_normal
WORK=work/m5u_v143     VARIANT=normal RELEASE=1 tools/build_mod.sh <tag>_m5u_revA_normal
WORK=work/m5u_v151B    VARIANT=normal RELEASE=1 tools/build_mod.sh <tag>_m5u_revB_normal
```

Each `build_mod.sh` invocation:
- Auto-detects the target via `tools/targets.py` and writes `/customer/mod/TARGET`,
- Cross-compiles `libsgtap.so` (`AA=1`) and `sgcam` against target `glibc 2.28`,
- Re-unpacks and diffs the built volume (`compare_fs.sh`),
- Emits `out/<name>/cfw_update_<target>.tar.gz`, `out/<name>/ChituUpgrade.bin`, and `out/<name>/MD5SUMS`.

## Step 3 — Collect Release Assets & Checksums

Gather only the 6 WebGUI update bundles (`cfw_update_<target>.tar.gz`) into a staging folder under `out/release_<tag>/` and generate a combined `MD5SUMS`:

- `cfw_update_s4u16k_revA.tar.gz`
- `cfw_update_s4u16k_revB.tar.gz`
- `cfw_update_s4u12k_revA.tar.gz`
- `cfw_update_s4u12k_revB.tar.gz`
- `cfw_update_m5u_revA.tar.gz`
- `cfw_update_m5u_revB.tar.gz`

Verify every archive contains the expected `TARGET` file and updated `VERSION` / `libsgtap.so` / `index.html`.

## Step 4 — Handoff & Documentation

- Update `STATUS.md` (max 80 lines, keep last 3–5 milestones).
- Run `git status` to verify no secrets, binaries, or untracked artifacts are staged.
- Only run `git commit`, `git tag`, `git push`, or `gh release` when explicitly confirmed by the user.
