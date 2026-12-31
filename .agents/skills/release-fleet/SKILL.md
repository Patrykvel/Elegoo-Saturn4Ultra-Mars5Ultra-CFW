---
name: release-fleet
description: Build, verify, and package 6-target CFW release bundles (cfw_update_<target>_v<X.Y.Z>.tar.gz + signed win_patches.zip + MD5SUMS). Use only on explicit release or version-bump requests.
---

# 6-Target Fleet Build & Release

Run only when the user explicitly asks to cut a release or build fleet packages (use `live-deploy` for daily iteration).

## Release Policy Constraints

- **Standard public release assets:** `6× cfw_update_<target>_v<X.Y.Z>.tar.gz` (version suffix mandatory!) + Ed25519-signed `win_patches.zip` (consumed automatically by the standalone Windows CFW Builder on GitHub) + `MD5SUMS`. Never upload full `ChituUpgrade.bin` images, and never rebuild the Windows `.exe` or touch the dedicated `cfw-builder` release unless `tools/win_builder/` changed.
- **No secrets or Elegoo files in git:** never stage `mods/customer/mod/shadow`, `mods/release/shadow*`, `mods/release/*.key`, `work/`, `build/`, `out/`, or `ChituUpgrade*.bin`.
- **Customer-volume-only:** keep all `tools/pack.py` protections and UBIFS `fmt_version` 4 checks intact.
- **Execution:** run `build_www.py --check`, `audit_gui.py`, `check_addrs.py`, and host C/Python tests (`sgautotest` S4U + M5U, `sgdltest`, `sgpeeltest`, `sgcurvetest`, `sgheattest`, `sglayertest`, `sgefctest`, `sgxytest`, `sgawtest`, `tools/test_diag_redaction.py`) locally; check `git status` for unrelated uncommitted edits before cutting a release; run `build_release_patches.py` (invokes `build_mod.sh` sequentially for all 6 targets + 16K gauge variants, packs `app.gz.bin` + `cs1237_fix.ko`, and verifies pure-Python round-trip output), `git commit`/`tag`/`push`, and `gh release create` outside the sandbox.

## One-Shot Release Command (Preferred — Saves Tokens)

Use `tools/release.sh <tag>` (3-part semver like `v1.5.2`):

```bash
# Build + verify only (updates VERSION, runs pre-release checks,
# builds all 6 targets + 16K gauge variants + win_patches.zip + MD5SUMS into out/release_<tag>/):
tools/release.sh <tag> --build-only

# Build + verify + commit VERSION + push main + gh release create (only with explicit user approval):
tools/release.sh <tag> --publish --notes-file /tmp/release_notes.md
```

Verbose per-target build output is redirected to `build/release_<tag>.log`; stdout prints only the check summary (`build_www --check` with `node --check`, `audit_gui.py --strict`, `check_addrs`, `sgdltest`, `sgpeeltest`, `sgefctest`, `sgxytest`, `test_diag_redaction.py`), round-trip PASS lines, and final asset list.

Publishing the `v*` GitHub Release automatically:
1. Triggers `.github/workflows/publish-updates.yml` (on `release: published` **only**, not `edited`) → updates GitHub Pages (`updates/latest.json` + 6 OTA bundles for 1-click WebGUI OTA, served via the Cloudflare CORS proxy in `tools/ota_proxy/` with Pages fallback; markdown images and tables are stripped from `latest.json` notes).
2. Makes `win_patches.zip` immediately available to the standalone Windows CFW Builder (`cfw-builder` release) — **no `.exe` rebuild needed**.

Update `STATUS.md` (max 80 lines, last 3–5 milestones) before committing/publishing, and verify `https://patrykvel.github.io/Elegoo-Saturn4Ultra-Mars5Ultra-CFW/updates/latest.json` reports the new version.

## Release Notes Style (Mandatory)

Write GitHub Release descriptions in **clear, human-friendly language** for regular resin-printing users — **detailed, but easy to understand**:
- **Structure:** short 1-paragraph intro → `> [!TIP]` Upgrading block → `## Highlights` (screenshots of major new features, each with a concise plain-English explanation right above the image of *what it shows and why it helps*; use cropped Midnight-theme feature cards without top header/nav bars) → `## What's New in VX.Y.Z` (grouped, user-facing bullet list) → `## Supported Targets (6 / 6)` table + `> [!CAUTION]` block.
- **No internal code jargon** in user-facing release notes: avoid C filenames (`sglevel.c`, `sgpeel.c`), internal command names (`lvlprobe`, `reb_lost`, `floor_z`, `vfast`, `boot_id`, `#sgprof 2`, `cs1237_raw_mode`), CSS classes, or kill-switch paths unless a user literally needs to type them. Explain real user-visible behavior and benefits instead.

*(Only run `BUNDLE_ONLY=1 tools/build_mod.sh` manually if the user explicitly asks for `.tar.gz`-only bundles without `win_patches.zip`.)*
