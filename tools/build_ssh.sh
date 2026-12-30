#!/usr/bin/env bash
# Build the optional SSH server: Dropbear (MIT-style license) from its release source, static, -> build/ssh/{sgsshd,DROPBEAR_LICENSE}
# Used by SSH=1 tools/build_mod.sh. Options: mods/src/ssh/localoptions.h.
# Static musl, so it does not depend on the printer's glibc 2.28: CC_MUSL=<arm-linux-musleabihf-gcc> or, without one, the Docker image below.
set -euo pipefail
cd "$(dirname "$0")/.."
V=2026.95; SHA=931b8ed5e8f5493951af656bf0e52164e7cc49a073f8942fabb580472680ad36
IMG=muslcc/x86_64:arm-linux-musleabihf
OUT="$(realpath -m "${SSH_OUT:-build/ssh}")"; mkdir -p "$OUT"
KEY="$(printf '%s %s %s %s\n' "$V" "$SHA" "$(sha256sum mods/src/ssh/localoptions.h | awk '{print $1}')" "$(sha256sum tools/build_ssh.sh | awk '{print $1}')")"
if [ -x "$OUT/sgsshd" ] && [ -f "$OUT/DROPBEAR_LICENSE" ] && [ "$(cat "$OUT/.build_key" 2>/dev/null || true)" = "$KEY" ]; then
    ls -l "$OUT/sgsshd"; md5sum "$OUT/sgsshd"
    exit 0
fi
T="$OUT/dropbear-$V.tar.bz2"
[ -f "$T" ] || curl -fsSL -o "$T" "https://matt.ucc.asn.au/dropbear/releases/dropbear-$V.tar.bz2"
echo "$SHA  $T" | sha256sum -c --quiet || { rm -f "$T"; echo "wrong checksum: $T"; exit 1; }
rm -rf "$OUT/src"; mkdir "$OUT/src"
if command -v bzip2 >/dev/null 2>&1; then
    tar xjf "$T" -C "$OUT/src" --strip-components=1
else
    python3 -c 'import bz2, sys; sys.stdout.buffer.write(bz2.open(sys.argv[1], "rb").read())' "$T" | tar xf - -C "$OUT/src" --strip-components=1
fi
cp mods/src/ssh/localoptions.h "$OUT/src/localoptions.h"
cat > "$OUT/src/sgbuild.sh" <<'B'
set -e
./configure --host=arm-linux-musleabihf CC="$1" --disable-zlib --disable-lastlog --disable-utmp --disable-utmpx --disable-wtmp --disable-wtmpx \
    --disable-pututline --disable-pututxline --disable-syslog --enable-static \
    CFLAGS="-Os -ffunction-sections -fdata-sections -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard" \
    LDFLAGS="-Wl,--gc-sections -Wl,-z,max-page-size=4096" >configure.log
make -j4 PROGRAMS=dropbear STATIC=1 >make.log 2>&1 || { tail -20 make.log; exit 1; }
B
CC_MUSL="${CC_MUSL:-$(command -v arm-linux-musleabihf-gcc || true)}"
if [ -n "$CC_MUSL" ]; then
    (cd "$OUT/src" && sh sgbuild.sh "$CC_MUSL")
else
    docker run --rm -v "$OUT/src:/w" -w /w "$IMG" sh -c "apk add --no-cache make >/dev/null && sh sgbuild.sh gcc; r=\$?; chown -R $(id -u):$(id -g) /w; exit \$r"
fi
arm-linux-gnueabihf-strip -o "$OUT/sgsshd" "$OUT/src/dropbear"
cp "$OUT/src/LICENSE" "$OUT/DROPBEAR_LICENSE"
printf '%s\n' "$KEY" > "$OUT/.build_key"
rm -rf "$OUT/src"
ls -l "$OUT/sgsshd"; md5sum "$OUT/sgsshd"
