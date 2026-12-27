#!/usr/bin/env bash
# One-command 6-target CFW release builder & publisher.
# Runs all pre-release checks, builds & round-trip verifies all 6 targets + win_patches.zip
# + MD5SUMS into out/release_<tag>/, and (with --publish) commits VERSION, pushes main,
# and creates the GitHub Release (auto-updating GitHub Pages OTA & Windows CFW Builder).
#
# Usage:
#   tools/release.sh v1.4.8 --build-only
#   tools/release.sh v1.4.8 --publish --notes-file /tmp/notes.md
#   tools/release.sh v1.4.8 --publish --notes "Short release notes..."
#
# Optional flags:
#   --title "..."        Custom GitHub release title
#   --jobs N / -j N      Parallel build workers (default: auto)
#   --skip-checks        Skip pre-release checks (build_www, check_addrs, C unit tests)
#   --no-commit          With --publish, do not git commit/push (assume already pushed)
set -euo pipefail
SECONDS=0

cd "$(dirname "$0")/.."

usage() {
    sed -n '2,15p' "$0"
    exit 2
}

[ $# -ge 1 ] || usage
TAG="$1"; shift

if ! printf '%s' "$TAG" | grep -Eq '^v[0-9]+\.[0-9]+\.[0-9]+$'; then
    echo "error: tag must be 3-part semver like v1.4.8 (got: $TAG)" >&2
    exit 2
fi
VER="${TAG#v}"

MODE="build-only"
NOTES=""
NOTES_FILE=""
TITLE="Saturn 4 Ultra 12K / 16K & Mars 5 Ultra CFW — Release V${VER}"
JOBS=0
SKIP_CHECKS=0
NO_COMMIT=0

while [ $# -gt 0 ]; do
    case "$1" in
        --build-only)   MODE="build-only"; shift ;;
        --publish)      MODE="publish"; shift ;;
        --notes)        NOTES="${2:-}"; shift 2 ;;
        --notes-file)   NOTES_FILE="${2:-}"; shift 2 ;;
        --title)        TITLE="${2:-}"; shift 2 ;;
        --jobs|-j)      JOBS="${2:-0}"; shift 2 ;;
        --skip-checks)  SKIP_CHECKS=1; shift ;;
        --no-commit)    NO_COMMIT=1; shift ;;
        -h|--help)      usage ;;
        *)              echo "error: unknown option: $1" >&2; usage ;;
    esac
done

[ -f mods/release/shadow ] || { echo "error: mods/release/shadow missing" >&2; exit 1; }
[ -f mods/release/shadow_m5u ] || { echo "error: mods/release/shadow_m5u missing" >&2; exit 1; }
if [ "${ALLOW_DEFAULT_PW:-0}" != 1 ]; then
    grep -q '^root:!:' mods/release/shadow || { echo "error: mods/release/shadow must lock root ('!') — run: OUT=mods/release/shadow tools/mkshadow.sh --lock work/s4u12k_v154B" >&2; exit 1; }
    grep -q '^root:!:' mods/release/shadow_m5u || { echo "error: mods/release/shadow_m5u must lock root ('!') — run: OUT=mods/release/shadow_m5u tools/mkshadow.sh --lock work/m5u_v151B" >&2; exit 1; }
fi
SIGN_KEY="${CFW_SIGN_KEY:-mods/release/cfw_sign.key}"
[ -f "$SIGN_KEY" ] || { echo "error: Ed25519 signing key missing ($SIGN_KEY or CFW_SIGN_KEY)" >&2; exit 1; }

# 1. Sync mods/customer/mod/VERSION and README.md badge to target version
WANT_VER="saturn4-fw RELEASE V${VER} (public source release; the feature list is in README.md and docs/user_manual.html)"
CUR_VER="$(cat mods/customer/mod/VERSION 2>/dev/null || true)"
if [ "$CUR_VER" != "$WANT_VER" ]; then
    printf '%s\n' "$WANT_VER" > mods/customer/mod/VERSION
    echo "== Updated mods/customer/mod/VERSION -> RELEASE V${VER}"
fi
if [ -f README.md ] && grep -q 'img.shields.io/badge/Latest%20OrbitOS-v' README.md; then
    sed -i -E "s|(img\.shields\.io/badge/Latest%20OrbitOS-v)[0-9]+(\.[0-9]+)*|\1${VER}|g" README.md
fi

# 2. Pre-release checks
if [ "$SKIP_CHECKS" = 0 ]; then
    echo "== [1/3] Pre-release checks (WebGUI, JS/CSS audit, sigs, host C & redaction tests)..."
    python3 tools/build_www.py --check >/dev/null
    if ! _gui_out="$(python3 tools/audit_gui.py --strict 2>&1)"; then
        printf '%s\n' "$_gui_out" >&2
        exit 1
    fi
    python3 tools/analysis/check_addrs.py | tail -n 3
    gcc -Wall -Wextra -Werror -o /tmp/sgdltest mods/src/sgtap/sgdltest.c -lm && /tmp/sgdltest >/dev/null
    gcc -Wall -Wextra -Werror -o /tmp/sgpeeltest mods/src/sgtap/sgpeeltest.c -lm && /tmp/sgpeeltest >/dev/null
    gcc -O2 -Wall -Wextra -Werror -o /tmp/sgefctest mods/src/sgtap/sgefctest.c -lm && /tmp/sgefctest >/dev/null
    gcc -O2 -Wall -Wextra -Werror -Wno-unused-function -o /tmp/sgxytest mods/src/sgtap/sgxytest.c -lm && /tmp/sgxytest >/dev/null
    gcc -O2 -Wall -Wextra -Werror -o /tmp/sglayertest mods/src/sgtap/sglayertest.c -lm && /tmp/sglayertest >/dev/null
    gcc -O2 -Wall -Wextra -Werror -DSG_LCD_W=15120u -DSG_LCD_H=6230u -DSG_LCD_MM_W=211.68 -DSG_LCD_MM_H=118.37 -DSG_RLE_MAXRUN=72u \
        -o /tmp/sglayertest_16k mods/src/sgtap/sglayertest.c -lm && /tmp/sglayertest_16k >/dev/null
    gcc -O2 -Wall -Wextra -Werror -DSG_LCD_W=8520u -DSG_LCD_H=4320u -DSG_LCD_MM_W=153.36 -DSG_LCD_MM_H=77.76 -DSG_RLE_MAXRUN=125u \
        -o /tmp/sglayertest_m5u mods/src/sgtap/sglayertest.c -lm && /tmp/sglayertest_m5u >/dev/null
    python3 tools/ed25519.py selftest >/dev/null
    gcc -O2 -Wall -Wextra -Werror -o /tmp/sgverify mods/src/sgtap/sgverify.c && /tmp/sgverify selftest >/dev/null
    if ! _py_out="$(python3 -m unittest tools/test_diag_redaction.py tools/test_sgwebd_host.py tools/test_pack.py 2>&1)"; then
        printf '%s\n' "$_py_out" >&2
        exit 1
    fi
    echo "   Pre-release checks PASS"
fi

# 3. Build all 6 targets + 16K gauge variants + win_patches.zip + MD5SUMS
LOG="build/release_${TAG}.log"
mkdir -p build
echo "== [2/3] Building & round-trip verifying all 6 targets in parallel (log: $LOG)..."
rm -rf build/win_patches
if ! python3 tools/build_release_patches.py --release-tag "$TAG" --release 1 --jobs "$JOBS" --bundle-release >"$LOG" 2>&1; then
    echo "ERROR: build_release_patches.py failed! Tail of $LOG:" >&2
    tail -n 40 "$LOG" >&2
    exit 1
fi

REL_DIR="out/release_${TAG}"
grep -E 'ROUND-TRIP PASS|ALL .* VERIFIED PASS|Release upload directory|win_patches\.zip:' "$LOG" || true
echo "== [3/3] Release assets in $REL_DIR:"
ls -lh "$REL_DIR"

if [ "$MODE" = "build-only" ]; then
    echo ""
    echo "Done (--build-only) in ${SECONDS}s. To publish:"
    echo "  tools/release.sh $TAG --publish --notes-file <notes.md>"
    exit 0
fi

# 4. Publish: safety check + git commit/push + gh release create
if [ -n "$NOTES_FILE" ] && [ ! -f "$NOTES_FILE" ]; then
    echo "error: notes file not found: $NOTES_FILE" >&2
    exit 1
fi
if [ -z "$NOTES" ] && [ -z "$NOTES_FILE" ]; then
    NOTES="Release V${VER} — see README.md and commit history for full details."
fi

if [ "$NO_COMMIT" = 0 ]; then
    if ! git diff --quiet mods/customer/mod/VERSION STATUS.md README.md; then
        git add mods/customer/mod/VERSION
        git diff --quiet STATUS.md || git add STATUS.md
        git diff --quiet README.md || git add README.md
        git commit -m "Release V${VER}"
    fi
    git push origin main
fi

echo "== Publishing GitHub Release $TAG..."
if [ -n "$NOTES_FILE" ]; then
    gh release create "$TAG" "$REL_DIR"/* --title "$TITLE" --notes-file "$NOTES_FILE"
else
    gh release create "$TAG" "$REL_DIR"/* --title "$TITLE" --notes "$NOTES"
fi
echo "== Release $TAG published in ${SECONDS}s! GitHub Pages OTA & Windows CFW Builder will sync automatically."
