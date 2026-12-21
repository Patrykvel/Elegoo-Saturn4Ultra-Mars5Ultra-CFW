---
name: release-fleet
description: Build, verify, and package 6-target CFW release bundles (cfw_update_<target>.tar.gz + MD5SUMS). Use only on explicit release or version-bump requests.
---

# 6-Target Fleet Build & Release

Run only when the user explicitly asks to cut a release or build fleet packages (use `live-deploy` for daily iteration).

## Release Policy Constraints

- **WebGUI bundles only:** build and upload `cfw_update_<target>.tar.gz` for all 6 targets + checksums. No `win_patches.zip` / `.sgpatch` unless explicitly requested.
- **No secrets or Elegoo files in git:** never stage `mods/customer/mod/shadow`, `mods/release/shadow*`, `work/`, `build/`, `out/`, or `ChituUpgrade*.bin`.
- **Customer-volume-only:** keep all `tools/pack.py` protections and UBIFS `fmt_version` 4 checks intact.
- **Execution:** run `build_www.py --check`, `check_addrs.py`, and host `gcc` tests locally; run `BUNDLE_ONLY=1 tools/build_mod.sh` (**sequentially**, shared `build/`; skips `fakeroot`, UBIFS, and 30 MB `ChituUpgrade.bin`). Only omit `BUNDLE_ONLY=1` if a full USB `ChituUpgrade.bin` is explicitly requested (outside sandbox). `git commit`/`tag`/`push` and `gh release create` run outside the sandbox.

## Step 1 — Pre-Release Verification

1. WebGUI sync & duplicate ID check: `python3 tools/build_www.py --check`
2. Verify all 1,360 signature words across all 6 stock `chitu` binaries: `python3 tools/analysis/check_addrs.py`
3. Run host unit tests (both `gcc`, `node`, and `arm-linux-gnueabihf-gcc` are installed):
   ```bash
   gcc -Wall -Wextra -Werror -o /tmp/sgdltest mods/src/sgtap/sgdltest.c -lm && /tmp/sgdltest
   gcc -Wall -Wextra -Werror -o /tmp/sgpeeltest mods/src/sgtap/sgpeeltest.c -lm && /tmp/sgpeeltest
   ```
4. Verify `mods/customer/mod/VERSION` matches the target release string (e.g. `saturn4-fw RELEASE V1.4.0 ...`).

## Step 2 — Build All 6 Targets (sequentially, outside sandbox)

Use `RELEASE=1` for public distribution (`mods/release/shadow`, plus `mods/release/shadow_m5u` for M5U); omit `RELEASE=1` for personal shadow. Replace `<tag>` with the release slug (e.g. `v140`):

```bash
WORK=work/s4u16k_v159  VARIANT=normal RELEASE=1 BUNDLE_ONLY=1 tools/build_mod.sh <tag>_16k_revA_normal
WORK=work/s4u16k_v157B VARIANT=normal RELEASE=1 BUNDLE_ONLY=1 tools/build_mod.sh <tag>_16k_revB_normal
WORK=work/s4u12k_v153  VARIANT=normal RELEASE=1 BUNDLE_ONLY=1 tools/build_mod.sh <tag>_12k_revA_normal
WORK=work/s4u12k_v154B VARIANT=normal RELEASE=1 BUNDLE_ONLY=1 tools/build_mod.sh <tag>_12k_revB_normal
WORK=work/m5u_v143     VARIANT=normal RELEASE=1 BUNDLE_ONLY=1 tools/build_mod.sh <tag>_m5u_revA_normal
WORK=work/m5u_v151B    VARIANT=normal RELEASE=1 BUNDLE_ONLY=1 tools/build_mod.sh <tag>_m5u_revB_normal
```

Each run writes `/customer/mod/TARGET`, builds `libsgtap.so` (`AA=1`) and `sgcam` against glibc 2.28, minifies `index.html`, and emits `out/<name>/{cfw_update_<target>.tar.gz,MD5SUMS}` (add `ChituUpgrade.bin` only by omitting `BUNDLE_ONLY=1`).

## Step 3 — Collect Release Assets & Checksums

Gather the 6 `cfw_update_<target>.tar.gz` bundles (`s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B`) into `out/release_<tag>/` with combined `MD5SUMS`. Verify each archive contains `MANIFEST` (`TARGET=`, `BUILD=`, `STOCK_VERSION=`) and `files/mod/VERSION` (archive paths are `files/mod/...`, not `files/customer/mod/...`).

## Step 4 — Handoff & Verification

- Update `STATUS.md` (max 80 lines, last 3–5 milestones) and verify `git status` is clean of secrets/binaries.
- Only run `git commit`, `git tag`, `git push`, or `gh release create` with explicit user approval.
- Publishing a `v*` GitHub Release triggers `.github/workflows/publish-updates.yml` to update GitHub Pages (`updates/latest.json` + 6 bundles). Verify `https://patrykvel.github.io/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/updates/latest.json` reports the new version.
