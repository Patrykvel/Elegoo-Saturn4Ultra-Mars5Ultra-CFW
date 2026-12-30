#!/usr/bin/env bash
# Build the optional SSH server: Dropbear (MIT-style license) from its release source,
# dynamically linked against the printer's glibc 2.28 (libc.so.6 + libutil.so.1) -> build/ssh/{sgsshd,DROPBEAR_LICENSE}.
# Used by SSH=1 tools/build_mod.sh. Options: mods/src/ssh/localoptions.h.
set -euo pipefail
cd "$(dirname "$0")/.."
V=2026.95; SHA=931b8ed5e8f5493951af656bf0e52164e7cc49a073f8942fabb580472680ad36
OUT="$(realpath -m "${SSH_OUT:-build/ssh}")"; mkdir -p "$OUT"

# Locate a printer rootfs glibc 2.28 lib dir (identical libc-2.28 / libutil-2.28 across all 6 targets)
LIB=""
for cand in "${WORK:-}/fs/rootfs/lib" work/s4u12k_v154B/fs/rootfs/lib work/*/fs/rootfs/lib; do
    if [ -n "$cand" ] && [ -f "$cand/libc.so.6" ] && [ -f "$cand/libutil.so.1" ]; then
        LIB="$(realpath -m "$cand")"
        break
    fi
done
[ -n "$LIB" ] || { echo "error: printer rootfs glibc 2.28 not found under work/*/fs/rootfs/lib" >&2; exit 1; }

exec 9>"$OUT/.lock"; flock 9          # build_release_patches.py runs targets in parallel: the first one builds, the others wait and use it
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

CC=arm-linux-gnueabihf-gcc
CRT="$(dirname "$($CC -print-file-name=crt1.o)")"
CFLAGS="-std=gnu11 -U_TIME_BITS -U_FILE_OFFSET_BITS -Os -ffunction-sections -fdata-sections -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard -fno-stack-protector"

# Minimal glibc 2.28 ABI shim for GCC 15 / glibc 2.39+ host headers (stat -> __xstat(3), __isoc23_strtoul -> strtoul)
cat > "$OUT/src/glibc228_compat.c" <<'C'
#include <sys/stat.h>
#include <stdlib.h>
extern int __xstat(int ver, const char *path, struct stat *buf);
extern int __fxstat(int ver, int fd, struct stat *buf);
extern int __lxstat(int ver, const char *path, struct stat *buf);
int stat(const char *path, struct stat *buf) { return __xstat(3, path, buf); }
int fstat(int fd, struct stat *buf) { return __fxstat(3, fd, buf); }
int lstat(const char *path, struct stat *buf) { return __lxstat(3, path, buf); }
extern unsigned long __real_strtoul(const char *, char **, int) __asm__("strtoul");
unsigned long __isoc23_strtoul(const char *n, char **e, int b) { return __real_strtoul(n, e, b); }
C

(
    cd "$OUT/src"
    ac_cv_func_strlcpy=no ac_cv_func_strlcat=no ac_cv_func_openpty=no \
    ./configure --host=arm-linux-gnueabihf CC="$CC" \
        --disable-largefile --disable-zlib --disable-lastlog --disable-utmp --disable-utmpx \
        --disable-wtmp --disable-wtmpx --disable-pututline --disable-pututxline \
        --disable-syslog --disable-shadow --disable-loginfunc \
        CFLAGS="$CFLAGS" LDFLAGS="-Wl,--gc-sections -Wl,-z,max-page-size=4096" >configure.log 2>&1
    $CC $CFLAGS -c glibc228_compat.c -o glibc228_compat.o
    make -j"$(nproc 2>/dev/null || echo 4)" PROGRAMS=dropbear \
        LDFLAGS="-nostdlib -Wl,--dynamic-linker=/lib/ld-linux-armhf.so.3 -Wl,-z,defs -Wl,--gc-sections -Wl,-z,max-page-size=4096 $CRT/crt1.o $CRT/crti.o glibc228_compat.o" \
        LIBS="$LIB/libc.so.6 $LIB/libutil.so.1 $CRT/libc_nonshared.a -lgcc $CRT/crtn.o" >make.log 2>&1 || { tail -30 make.log; exit 1; }
)

bad=$(arm-linux-gnueabihf-objdump -T "$OUT/src/dropbear" | grep -oE 'GLIBC_[0-9.]+' | sort -uV |
      awk -F_ '{split($2,v,"."); if (v[1]>2 || (v[1]==2 && v[2]>28)) print}')
[ -z "$bad" ] || { echo "newer glibc symbols in sgsshd: $bad" >&2; exit 1; }
unver=$(arm-linux-gnueabihf-objdump -T "$OUT/src/dropbear" | awk '$3=="*UND*" && $0 !~ /GLIBC_/ && $NF != "" {print $NF}' | grep -v -E '^(w|__gmon_start__|_ITM_|__cxa_finalize)' || true)
[ -z "$unver" ] || { echo "unversioned undefined symbols in sgsshd: $unver" >&2; exit 1; }

arm-linux-gnueabihf-strip -o "$OUT/sgsshd" "$OUT/src/dropbear"
cp "$OUT/src/LICENSE" "$OUT/DROPBEAR_LICENSE"
printf '%s\n' "$KEY" > "$OUT/.build_key"
rm -rf "$OUT/src"
ls -l "$OUT/sgsshd"; md5sum "$OUT/sgsshd"
