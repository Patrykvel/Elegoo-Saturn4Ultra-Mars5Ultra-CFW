#!/usr/bin/env bash
# Build a customer-only firmware image = stock customer volume + overlay mods/customer/.
#
# Usage: VARIANT=normal|aa tools/build_mod.sh NAME     e.g. VARIANT=normal tools/build_mod.sh 38_mod_8.30_normal
#   VARIANT=normal: libsgtap WITH the board link code since build 44 (Multi Exposure needs it; MULTIEXPO=0 builds the old stand-in version without -DSGTAP_AA)
#   VARIANT=aa:     "anti-aliasing" variant = normal + sgspi.c (tracer) + sgdisp.c (lcdshow / lcdswap / lcdoff, fan, UV)
#   (VARIANT has no default on purpose; put the variant in NAME, e.g. ..._normal / ..._AA)
#   RELEASE=1 tools/build_mod.sh NAME    -> public release: the dev root password file is NOT used; mods/release/shadow (the generic password of the
#                                           release, created by the user) is installed as mod/shadow instead; default 0 = dev image
#   CPU_PATCH=0 tools/build_mod.sh NAME  -> stock chitu (default 1: tools/patch_cpu.py, 8.21)
#   CPU_UI_MS=5 tools/build_mod.sh NAME  -> UI loop sleep in the patch (default 50 ms; 28 = 5, 29 = 10)
#   BUNDLE_ONLY=1 tools/build_mod.sh NAME -> build only out/NAME/cfw_update_<target>_v<X.Y.Z>.tar.gz + MD5SUMS (skips fakeroot, UBIFS, ChituUpgrade.bin)
#   SSH=0 tools/build_mod.sh NAME        -> omits the optional SSH server (default 1: tools/build_ssh.sh, still OFF on the printer until enabled)
#                                           SSH_KEYS=<file> = authorized_keys for the USB image (default: the placeholder, which is refused); never in the bundle
#   BOOTMARK=1 tools/build_mod.sh NAME   -> USB image (all 6 targets): OrbitOS logo and name under the stock logo of the boot animation (default 0: tools/boot_mark.py)
#   -> out/NAME/ChituUpgrade.bin + out/NAME/cfw_update_<target>_v<X.Y.Z>.tar.gz + out/NAME/MD5SUMS
#
# Steps: copy work/fs/customer under fakeroot (ownership kept), copy the overlay on top
# (new files root:root), mkfs.ubifs with stock parameters, pack with --only customer,
# then unpack the result again and check that the tree inside the image is exactly the
# tree we built, and list what differs from stock.
set -euo pipefail
[ $# -eq 1 ] || { sed -n '2,9p' "$0"; exit 2; }
NAME="$1"
cd "$(dirname "$0")/.."
PY=python3
export WORK="${WORK:-work}"
B="build/mod/$NAME"
OUT="out/$NAME/ChituUpgrade.bin"
VARIANT="${VARIANT:-}"
[ "$VARIANT" = normal ] || [ "$VARIANT" = aa ] || { echo "set VARIANT=normal or VARIANT=aa"; exit 2; }
RELEASE="${RELEASE:-0}"
[ "$RELEASE" = 0 ] || [ "$RELEASE" = 1 ] || { echo "RELEASE must be 0 or 1"; exit 2; }
BUNDLE_ONLY="${BUNDLE_ONLY:-0}"
[ "$BUNDLE_ONLY" = 0 ] || [ "$BUNDLE_ONLY" = 1 ] || { echo "BUNDLE_ONLY must be 0 or 1"; exit 2; }

[ -d "$WORK/fs/customer" ] || { echo "run: $PY tools/unpack.py <stock.bin> $WORK --extract-fs"; exit 1; }
if [ "$BUNDLE_ONLY" = 0 ]; then
    [ -f "$WORK/fs/customer.fakeroot" ] || { echo "run: $PY tools/unpack.py <stock.bin> $WORK --extract-fs"; exit 1; }
    [ "$RELEASE" = 1 ] || [ -f mods/customer/mod/shadow ] || { echo "mods/customer/mod/shadow missing: run tools/mkshadow.sh $WORK"; exit 1; }
    [ "$RELEASE" = 0 ] || [ -f mods/release/shadow ] || { echo "mods/release/shadow missing (the generic root password file of the public release)"; exit 1; }
fi

# Auto-detect printer/revision target from unpacked stock firmware (fails on unknown/mismatched trees)
eval "$($PY tools/targets.py detect "$WORK" --shell)"
echo "== target: $TARGET_ID ($TARGET_LABEL, board=$TARGET_BOARD)"
REL_SHADOW="mods/release/shadow"
case "$TARGET_ID" in
    m5u_*)
        [ "$BUNDLE_ONLY" = 1 ] || [ "$RELEASE" = 0 ] || [ -f mods/release/shadow_m5u ] || { echo "mods/release/shadow_m5u missing (generic root password file for Mars 5 Ultra public release)"; exit 1; }
        REL_SHADOW="mods/release/shadow_m5u"
        ;;
esac

if [ "$VARIANT" = aa ] && [ "$TARGET_HAS_AA" != 1 ]; then
    echo "error: VARIANT=aa is not supported on $TARGET_ID ($TARGET_LABEL); use VARIANT=normal" >&2
    exit 2
fi
CPU_PATCH="${CPU_PATCH:-$TARGET_CPU_PATCH}"
GAUGE40="${GAUGE40:-0}"
[ "$CPU_PATCH" = 0 ] || [ "$CPU_PATCH" = 1 ] || { echo "CPU_PATCH must be 0 or 1"; exit 2; }
case "$GAUGE40" in
    0|1|recover|dumpbl) ;;
    *) echo "GAUGE40 must be 0, 1, recover, or dumpbl"; exit 2 ;;
esac
if [ "$GAUGE40" != 0 ] && [ "$BUNDLE_ONLY" = 1 ]; then
    echo "error: GAUGE40=$GAUGE40 requires a full ChituUpgrade.bin image (unset BUNDLE_ONLY)" >&2
    exit 2
fi
if [ "$GAUGE40" != 0 ] && [ "$TARGET_ID" != "s4u16k_revA" ] && [ "$TARGET_ID" != "s4u16k_revB" ]; then
    echo "error: GAUGE40=$GAUGE40 is only supported on Saturn 4 Ultra 16K (s4u16k_revA / s4u16k_revB)" >&2
    exit 2
fi
if [ "$CPU_PATCH" = 1 ] && [ "$TARGET_CPU_PATCH" != 1 ]; then
    echo "error: CPU_PATCH=1 is not supported on $TARGET_ID ($TARGET_LABEL); use CPU_PATCH=0 (default)" >&2
    exit 2
fi
CPU_UI_MS="${CPU_UI_MS:-50}"
BOOTMARK="${BOOTMARK:-0}"
[ "$BOOTMARK" = 0 ] || [ "$BOOTMARK" = 1 ] || { echo "BOOTMARK must be 0 or 1"; exit 2; }
if [ "$BOOTMARK" = 1 ]; then
    case "$TARGET_ID" in m5u_*|s4u12k_*|s4u16k_*) ;; *) echo "error: BOOTMARK=1 is unsupported on $TARGET_ID" >&2; exit 2 ;; esac
    [ "$BUNDLE_ONLY" = 0 ] || { echo "error: BOOTMARK=1 requires a full ChituUpgrade.bin image (unset BUNDLE_ONLY)" >&2; exit 2; }
fi
MULTIEXPO="${MULTIEXPO:-$TARGET_HAS_MULTIEXPO}"
[ "$MULTIEXPO" = 0 ] || [ "$MULTIEXPO" = 1 ] || { echo "MULTIEXPO must be 0 or 1"; exit 2; }
if [ "$MULTIEXPO" = 1 ] && [ "$TARGET_HAS_MULTIEXPO" != 1 ]; then
    echo "error: MULTIEXPO=1 is not supported on $TARGET_ID ($TARGET_LABEL); use MULTIEXPO=0 (default)" >&2
    exit 2
fi
echo "== config: VARIANT=$VARIANT CPU_PATCH=$CPU_PATCH MULTIEXPO=$MULTIEXPO HAS_HEATER=$TARGET_HAS_HEATER GAUGE40=$GAUGE40 RELEASE=$RELEASE BUNDLE_ONLY=$BUNDLE_ONLY"

rm -rf "$B"; mkdir -p "$B"
# 8.3: cross-compile the serial tap, installed as mod/libsgtap.so
EXTRA="$(realpath "$B")/extra"; mkdir -p "$EXTRA/mod"
# build number + date, shown on the dashboard next to the printer's name
printf '%s\n%s\n' "$NAME" "$(date -u '+%Y-%m-%d %H:%M UTC')" > "$EXTRA/mod/BUILD"
# target metadata read by stock_restore.sh and sgwebd.tcl on the printer
$PY tools/targets.py detect "$WORK" --target-file > "$EXTRA/mod/TARGET"
# 16K-only: pre-built STM32G0 gauge board templates for WebGUI 5 Hz <-> 40 Hz toggle (~32 KB total)
if [ "$TARGET_ID" = "s4u16k_revA" ] || [ "$TARGET_ID" = "s4u16k_revB" ]; then
    STOCK_GF="$WORK/fs/customer/resources/upgrade_cbd_app_lcd_strain_gauge_1.1.0.bin"
    cp "$STOCK_GF" "$EXTRA/mod/gauge_5hz.bin"
    $PY tools/patch_gauge_40hz.py "$STOCK_GF" "$EXTRA/mod/gauge_40hz.bin" --version 1.1.6 --date 2026-11-16
fi
case "$TARGET_ID" in
    s4u12k_*|m5u_*)
        STOCK_CS="$WORK/fs/miservice/modules/4.9.84/cs1237.ko"
        if [ -f "$STOCK_CS" ]; then
            $PY tools/patch_cs1237.py "$STOCK_CS" "$EXTRA/mod/cs1237_fix.ko"
        fi
        ;;
esac
[ "$BUNDLE_ONLY" = 1 ] || [ "$RELEASE" = 0 ] || { cp "$REL_SHADOW" "$EXTRA/mod/shadow"; echo "public release: generic root password" > "$EXTRA/mod/RELEASE"; }
if [ -n "${PREBUILT_WWW_DIR:-}" ] && [ -d "$PREBUILT_WWW_DIR" ]; then
    mkdir -p "$EXTRA/mod/www"
    cp -r "$PREBUILT_WWW_DIR/." "$EXTRA/mod/www/"
elif [ -d mods/src/www ]; then
    $PY tools/build_www.py
    mkdir -p "$EXTRA/mod/www"
    $PY tools/minify_www.py --gz-stub mods/customer/mod/www/index.html "$EXTRA/mod/www"
fi
if [ -n "${PREBUILT_SGTAP:-}" ] && [ -f "$PREBUILT_SGTAP" ]; then
    cp "$PREBUILT_SGTAP" "$EXTRA/mod/libsgtap.so"
elif [ -d mods/src/sgtap ]; then
    # Multi Exposure (sgmx.c) needs the board link code of sgspi.c / sgdisp.c; targets without it (e.g. 12K) use AA=0 (sgnoaa.c stand-ins)
    SGTAP_BUILD_DIR="$B/sgtap"
    if [ "$VARIANT" = aa ] || [ "$MULTIEXPO" = 1 ]; then
        SGTAP_OUT="$SGTAP_BUILD_DIR" SGTAP_LIB_ONLY=1 TARGET_CFLAG="$TARGET_CFLAG" TARGET_HAS_AA="$TARGET_HAS_AA" READONLY="${READONLY:-0}" RELEASE="$RELEASE" AA=1 tools/build_sgtap.sh > "$B/build_sgtap.log"
    else
        SGTAP_OUT="$SGTAP_BUILD_DIR" SGTAP_LIB_ONLY=1 TARGET_CFLAG="$TARGET_CFLAG" TARGET_HAS_AA="$TARGET_HAS_AA" READONLY="${READONLY:-0}" RELEASE="$RELEASE" AA=0 tools/build_sgtap.sh > "$B/build_sgtap.log"
    fi
    cp "$SGTAP_BUILD_DIR/libsgtap.stripped.so" "$EXTRA/mod/libsgtap.so"
fi
# camera relay (sgcam.c, the dashboard's Camera card): a plain executable, started by hook.sh
if [ -n "${PREBUILT_SGCAM:-}" ] && [ -f "$PREBUILT_SGCAM" ]; then
    cp "$PREBUILT_SGCAM" "$EXTRA/mod/sgcam"
else
    SGCAM_BUILD_DIR="$B/sgcam"
    SGCAM_OUT="$SGCAM_BUILD_DIR" tools/build_sgcam.sh > "$B/build_sgcam.log"
    cp "$SGCAM_BUILD_DIR/sgcam.stripped" "$EXTRA/mod/sgcam"
fi
chmod 755 "$EXTRA/mod/sgcam"
# Ed25519 + SHA-256 package verifier (sgverify.c): standalone executable used by cfw_update.sh
if [ -n "${PREBUILT_SGVERIFY:-}" ] && [ -f "$PREBUILT_SGVERIFY" ]; then
    cp "$PREBUILT_SGVERIFY" "$EXTRA/mod/sgverify"
else
    SGVERIFY_BUILD_DIR="$B/sgverify"
    SGVERIFY_OUT="$SGVERIFY_BUILD_DIR" WORK="$WORK" tools/build_sgverify.sh > "$B/build_sgverify.log"
    cp "$SGVERIFY_BUILD_DIR/sgverify.stripped" "$EXTRA/mod/sgverify"
fi
chmod 755 "$EXTRA/mod/sgverify"
# On-printer boot animation marker (sgbootmark.c + mods/src/bootmark/orbitos.png): used by cfw_update.sh (OTA) and deploy_live.py
if [ -n "${PREBUILT_SGBOOTMARK:-}" ] && [ -f "$PREBUILT_SGBOOTMARK" ]; then
    cp "$PREBUILT_SGBOOTMARK" "$EXTRA/mod/sgbootmark"
else
    SGBOOTMARK_BUILD_DIR="$B/sgbootmark"
    SGBOOTMARK_OUT="$SGBOOTMARK_BUILD_DIR" WORK="$WORK" tools/build_sgbootmark.sh > "$B/build_sgbootmark.log"
    cp "$SGBOOTMARK_BUILD_DIR/sgbootmark.stripped" "$EXTRA/mod/sgbootmark"
fi
chmod 755 "$EXTRA/mod/sgbootmark"
cp mods/src/bootmark/orbitos.png "$EXTRA/mod/orbitos.png"
SSH="${SSH:-1}"
[ "$SSH" = 0 ] || [ "$SSH" = 1 ] || { echo "SSH must be 0 or 1"; exit 2; }
if [ "$SSH" = 1 ]; then
    SSH_BUILD_DIR="build/ssh"
    SSH_OUT="$SSH_BUILD_DIR" tools/build_ssh.sh > "$B/build_ssh.log"
    cp "$SSH_BUILD_DIR/sgsshd" "$SSH_BUILD_DIR/DROPBEAR_LICENSE" mods/src/ssh/sgssh.sh "$EXTRA/mod/"
    mkdir -p "$EXTRA/mod/ssh"
    cp "${SSH_KEYS:-mods/src/ssh/authorized_keys.example}" "$EXTRA/mod/ssh/authorized_keys"
fi
CFW_VER="${CFW_VER:-$(sed -nE 's/.*RELEASE[[:space:]]+V([0-9][0-9.]*).*/v\1/ip' mods/customer/mod/VERSION | head -n 1)}"
[ -n "$CFW_VER" ] || CFW_VER="v0.0.0"
CFW_FNAME="cfw_update_${TARGET_ID}_${CFW_VER}.tar.gz"
mkdir -p "out/$NAME"
CFW_PKG="$B/cfw_pkg"
CFW_OUT="out/$NAME/$CFW_FNAME"
rm -rf "$CFW_PKG"; mkdir -p "$CFW_PKG/files"

if [ "$BUNDLE_ONLY" = 0 ]; then
    STATE="$(realpath "$B")/customer.fakeroot"
    # copy stock tree + overlay inside one fakeroot session -> state file with root owners
    fakeroot -i "$WORK/fs/customer.fakeroot" -s "$STATE" -- sh -euc '
        cp -a "$1/fs/customer" "$2/customer"
        cp -r --no-preserve=ownership mods/customer/. "$2/customer/"
        cp -r --no-preserve=ownership "$3/." "$2/customer/"
        chown -R 0:0 "$2/customer/mod" "$2/customer/app0.sh"
        chmod 755 "$2/customer/app0.sh" "$2/customer/mod"
        find "$2/customer/mod" -type f -exec chmod 644 {} +
        find "$2/customer/mod" -type f -name "*.sh" -exec chmod 755 {} +
        chmod 755 "$2/customer/mod/sgcam" "$2/customer/mod/sgverify" "$2/customer/mod/sgbootmark"   # executable programs; the chmod 644 above would drop +x (build 47 bug)
        [ ! -f "$2/customer/mod/sgsshd" ] || chmod 755 "$2/customer/mod/sgsshd"
        chmod 600 "$2/customer/mod/shadow"
        find "$2/customer" -type f -name "*:Zone.Identifier" -delete
        # 8.21: pace the stock busy loops (refuses anything but the stock V1.5.9 chitu)
        if [ "$4" = 1 ]; then
            python3 tools/patch_cpu.py --ui-ms "$5" "$2/customer/resources/chitu" "$2/customer/resources/chitu"
        fi
        if [ "$7" = 1 ]; then
            GF="$2/customer/resources/upgrade_cbd_app_lcd_strain_gauge_1.1.0.bin"
            python3 tools/patch_gauge_40hz.py "$GF" "$GF" --version 1.1.6 --date 2026-11-16
        elif [ "$7" = recover ]; then
            GF="$2/customer/resources/upgrade_cbd_app_lcd_strain_gauge_1.1.0.bin"
            python3 tools/patch_gauge_40hz.py "$GF" "$GF" --header-only --version 1.1.7 --date 2026-12-21
        elif [ "$7" = dumpbl ]; then
            GF="$2/customer/resources/upgrade_cbd_app_lcd_strain_gauge_1.1.0.bin"
            python3 tools/patch_gauge_40hz.py "$GF" "$GF" --dump-bl --version 1.1.6 --date 2026-12-20
        fi
        if [ "$8" = 1 ]; then python3 tools/boot_mark.py "$2/customer" "$9"; fi
        # UBIFS keeps whole seconds only: round the new timestamps so the verify is exact
        T="@$(date +%s)"
        find "$2/customer/mod" "$2/customer/app0.sh" "$2/customer" -maxdepth 0 -exec touch -h -d "$T" {} +
        find "$2/customer/mod" -exec touch -h -d "$T" {} +
        (cd mods/customer && find . -type f ! -name "*:Zone.Identifier") | while read -r p; do touch -h -d "$T" "$2/customer/$p"; done
        if [ "$4" = 1 ]; then touch -h -d "$T" "$2/customer/resources/chitu"; fi
        if [ "$7" != 0 ]; then touch -h -d "$T" "$2/customer/resources/upgrade_cbd_app_lcd_strain_gauge_1.1.0.bin"; fi
        if [ "$8" = 1 ]; then
            case "$9" in
                m5u_*)    BM_RANGE="3001 3036" ;;
                s4u12k_*) BM_RANGE="2801 2836" ;;
                s4u16k_*) BM_RANGE="2801 2851" ;;
            esac
            for n in $(seq $BM_RANGE); do touch -h -d "$T" "$2/customer/resources/image/$n.png"; done
        fi
    ' sh "$WORK" "$B" "$EXTRA" "$CPU_PATCH" "$CPU_UI_MS" "$RELEASE" "$GAUGE40" "$BOOTMARK" "$TARGET_ID"

    python3 tools/build_volume.py "$WORK" customer "$B/customer.ubifs" --root "$B/customer" --state "$STATE"
    python3 tools/pack.py "$WORK" "$OUT" --only customer --replace customer="$B/customer.ubifs"

    echo; echo "== verify: unpack the new image and compare with the built tree"
    $PY tools/unpack.py "$OUT" "$B/verify" --extract-fs > "$B/verify.log"
    tools/compare_fs.sh "$B/customer" "$STATE" "$B/verify/fs/customer" "$B/verify/fs/customer.fakeroot"

    echo; echo "== changes vs stock (expected: app0.sh + mod/, + resources/chitu with CPU_PATCH=1, + boot animation frames with BOOTMARK=1)"
    tools/compare_fs.sh "$WORK/fs/customer" "$WORK/fs/customer.fakeroot" \
        "$B/verify/fs/customer" "$B/verify/fs/customer.fakeroot" || true

    cp "$B/customer/app0.sh" "$CFW_PKG/files/app0.sh"
    cp -r "$B/customer/mod" "$CFW_PKG/files/mod"
else
    cp mods/customer/app0.sh "$CFW_PKG/files/app0.sh"
    cp -r mods/customer/mod "$CFW_PKG/files/mod"
    cp -r "$EXTRA/mod/." "$CFW_PKG/files/mod/"
    chmod 755 "$CFW_PKG/files/app0.sh" "$CFW_PKG/files/mod"
    find "$CFW_PKG/files/mod" -type f -exec chmod 644 {} +
    find "$CFW_PKG/files/mod" -type f -name "*.sh" -exec chmod 755 {} +
    chmod 755 "$CFW_PKG/files/mod/sgcam" "$CFW_PKG/files/mod/sgverify" "$CFW_PKG/files/mod/sgbootmark"
    [ ! -f "$CFW_PKG/files/mod/sgsshd" ] || chmod 755 "$CFW_PKG/files/mod/sgsshd"
    find "$CFW_PKG/files" -type f -name "*:Zone.Identifier" -delete
fi

# Build lightweight WebGUI CFW update bundle (.tar.gz, mod/* + app0.sh, never includes shadow)
rm -rf "$CFW_PKG/files/mod/ssh"          # the user's keys are never part of an update
rm -f "$CFW_PKG/files/mod/ssh_enable" "$CFW_PKG/files/mod/shadow" "$CFW_PKG/files/mod/RELEASE" \
      "$CFW_PKG/files/mod/telnet_enable" "$CFW_PKG/files/mod/cfw_allow_unsigned" \
      "$CFW_PKG/files/mod/gauge_keep_5hz" "$CFW_PKG/files/mod"/*_disable
BUILD_DATE="$(sed -n '2p' "$EXTRA/mod/BUILD")"
cat > "$CFW_PKG/MANIFEST" <<EOF
FORMAT=1
TARGET=$TARGET_ID
LABEL=$TARGET_LABEL
BOARD=$TARGET_BOARD
STOCK_VERSION=$TARGET_FW_VERSION
BUILD=$NAME
DATE=$BUILD_DATE
VARIANT=$VARIANT
EOF
# Order FILES.md5 so non-open large assets (index.html stub, app.gz.bin) swap FIRST while /customer
# has peak free space, and running binaries (sgcam, sgsshd, libsgtap.so, whose old UBIFS blocks stay
# pinned until reboot/restart) swap LAST. Works retroactively with legacy cfw_update.sh on v1.5.x.
(cd "$CFW_PKG/files" && find . -type f | sed 's|^\./||' | awk '
    $0 == "mod/www/index.html" { print "0 " $0; next }
    $0 == "mod/www/app.gz.bin" { print "1 " $0; next }
    $0 == "mod/sgcam"          { print "7 " $0; next }
    $0 == "mod/sgsshd"         { print "8 " $0; next }
    $0 == "mod/libsgtap.so"    { print "9 " $0; next }
    { print "5 " $0 }
' | sort | cut -d" " -f2- | while IFS= read -r rel; do
    bad=$(printf '%s' "$rel" | tr -d 'A-Za-z0-9._/-')
    if [ -n "$bad" ]; then
        echo "error: unsafe path in CFW bundle (spaces/special chars break cfw_update.sh): $rel" >&2
        exit 1
    fi
    md5=$(md5sum "$rel" | awk '{print $1}')
    case "$rel" in
        app0.sh|mod/*.sh|mod/sgcam|mod/sgverify|mod/sgsshd) mode=755 ;;
        *) mode=644 ;;
    esac
    printf '%s %s %s\n' "$md5" "$mode" "$rel"
done) > "$CFW_PKG/FILES.md5"
SIGN_KEY="${CFW_SIGN_KEY:-mods/release/cfw_sign.key}"
if [ -f "$SIGN_KEY" ]; then
    python3 tools/ed25519.py sign-pkg "$SIGN_KEY" "$CFW_PKG"
    python3 tools/ed25519.py verify-pkg "$CFW_PKG/files/mod/cfw_pub.key" "$CFW_PKG"
elif [ "$RELEASE" = 1 ] && [ "${ALLOW_UNSIGNED:-0}" != 1 ]; then
    echo "error: RELEASE=1 requires signing key ($SIGN_KEY or CFW_SIGN_KEY); set ALLOW_UNSIGNED=1 only for unsigned dev builds" >&2
    exit 1
fi
tar --format=ustar --owner=0 --group=0 -C "$CFW_PKG" -cf - MANIFEST FILES.md5 files | gzip -9n > "$CFW_OUT"
echo "WebGUI update bundle: $CFW_OUT ($(wc -c < "$CFW_OUT") bytes)"

if [ "$BUNDLE_ONLY" = 0 ]; then
    (cd "out/$NAME" && md5sum ChituUpgrade.bin "$CFW_FNAME" > MD5SUMS)
    if [ "${SKIP_GLOBAL_MD5:-0}" != 1 ]; then
        (cd out && md5sum */ChituUpgrade.bin > MD5SUMS)
    fi
else
    (cd "out/$NAME" && md5sum "$CFW_FNAME" > MD5SUMS)
fi
echo; cat "out/$NAME/MD5SUMS"
