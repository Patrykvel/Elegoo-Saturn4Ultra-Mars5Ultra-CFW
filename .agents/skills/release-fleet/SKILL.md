---
name: release-fleet
description: Build, verify, and package 6-target CFW release bundles (cfw_update_<target>.tar.gz + win_patches.zip + MD5SUMS). Use only on explicit release or version-bump requests.
---

# 6-Target Fleet Build & Release

Run only when the user explicitly asks to cut a release or build fleet packages (use `live-deploy` for daily iteration).

## Release Policy Constraints

- **Standard public release assets:** `6× cfw_update_<target>.tar.gz` + `win_patches.zip` (consumed automatically by the standalone Windows CFW Builder on GitHub) + `MD5SUMS`. Never upload full `ChituUpgrade.bin` images, and never rebuild the Windows `.exe` or touch the dedicated `cfw-builder` release unless `tools/win_builder/` changed.
- **No secrets or Elegoo files in git:** never stage `mods/customer/mod/shadow`, `mods/release/shadow*`, `work/`, `build/`, `out/`, or `ChituUpgrade*.bin`.
- **Customer-volume-only:** keep all `tools/pack.py` protections and UBIFS `fmt_version` 4 checks intact.
- **Execution:** run `build_www.py --check`, `check_addrs.py`, and host `gcc` tests locally; run `build_release_patches.py` (which invokes `build_mod.sh` sequentially for all 6 targets + 16K gauge variants and verifies pure-Python round-trip output), `git commit`/`tag`/`push`, and `gh release create` outside the sandbox.

## Step 1 — Pre-Release Verification

1. WebGUI sync & duplicate ID check: `python3 tools/build_www.py --check`
2. Verify all 1,360 signature words across all 6 stock `chitu` binaries: `python3 tools/analysis/check_addrs.py`
3. Run host unit tests (both `gcc`, `node`, and `arm-linux-gnueabihf-gcc` are installed):
   ```bash
   gcc -Wall -Wextra -Werror -o /tmp/sgdltest mods/src/sgtap/sgdltest.c -lm && /tmp/sgdltest
   gcc -Wall -Wextra -Werror -o /tmp/sgpeeltest mods/src/sgtap/sgpeeltest.c -lm && /tmp/sgpeeltest
   ```
4. Verify `mods/customer/mod/VERSION` matches the target release string (e.g. `saturn4-fw RELEASE V1.4.0 ...`).

## Step 2 — Build & Package All 6 Targets + `win_patches.zip` (One Command)

Use `RELEASE=1` for public distribution (`mods/release/shadow`, plus `mods/release/shadow_m5u` for M5U). Replace `<tag>` with the semver release tag (e.g. `v1.4.8`):

```bash
rm -rf build/win_patches && python3 tools/build_release_patches.py --release-tag <tag> --release 1 --bundle-release
```

This single command builds all 6 targets (`s4u16k_revA/B`, `s4u12k_revA/B`, `m5u_revA/B`) + 16K gauge variants, runs strict byte-for-byte round-trip verification via `tools/win_builder/core.py`, and outputs `out/release_<tag>/` containing:
- `cfw_update_<target>.tar.gz` (all 6 targets)
- `win_patches.zip` (automatically fetched by the existing Windows CFW Builder `.exe` on startup!)
- `MD5SUMS`

*(If the user explicitly asks for `.tar.gz`-only without `win_patches.zip`, run `BUNDLE_ONLY=1 tools/build_mod.sh` sequentially for each target instead.)*

## Step 3 — Publish Release & Verify Auto-Sync

- Update `STATUS.md` (max 80 lines, last 3–5 milestones) and verify `git status` is clean of secrets/binaries.
- Only run `git commit`, `git tag`, `git push`, or `gh release create` with explicit user approval:
  ```bash
  gh release create <tag> out/release_<tag>/* --title "Saturn 4 Ultra 12K / 16K & Mars 5 Ultra CFW — Release V<ver>" --notes "..."
  ```
- Publishing the `v*` GitHub Release automatically:
  1. Triggers `.github/workflows/publish-updates.yml` → updates GitHub Pages (`updates/latest.json` + 6 OTA bundles for 1-click WebGUI OTA).
  2. Makes `win_patches.zip` immediately available to the standalone Windows CFW Builder (`cfw-builder` release) — **no `.exe` rebuild needed**.
- Verify `https://patrykvel.github.io/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/updates/latest.json` reports the new version.
