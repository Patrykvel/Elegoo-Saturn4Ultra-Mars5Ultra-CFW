#!/usr/bin/env bash
# Cross-compile mods/src/sgtap/sgbootmark.c -> build/sgbootmark/sgbootmark (on-printer boot animation marker, glibc 2.28 + libz)
set -euo pipefail
cd "$(dirname "$0")/.."
LIB="${WORK:-work}/fs/rootfs/lib"; CC=arm-linux-gnueabihf-gcc; OUT="${SGBOOTMARK_OUT:-build/sgbootmark}"; mkdir -p "$OUT"
CRT="$(dirname "$($CC -print-file-name=crt1.o)")"
$CC -std=gnu11 -U_TIME_BITS -U_FILE_OFFSET_BITS -Os -Wall -Wextra -Werror -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard -fno-stack-protector \
    -nostdlib -o "$OUT/sgbootmark" "$CRT/crt1.o" "$CRT/crti.o" mods/src/sgtap/sgbootmark.c \
    "$LIB/libz.so.1" "$LIB/libc.so.6" "$CRT/libc_nonshared.a" -lgcc "$CRT/crtn.o" \
    -Wl,--dynamic-linker=/lib/ld-linux-armhf.so.3 -Wl,-z,defs -Wl,-z,max-page-size=4096
bad=$(arm-linux-gnueabihf-objdump -T "$OUT/sgbootmark" | grep -oE 'GLIBC_[0-9.]+' | sort -uV | awk -F_ '{split($2,v,"."); if (v[1]>2 || (v[1]==2 && v[2]>28)) print}')
[ -z "$bad" ] || { echo "newer glibc symbols: $bad"; exit 1; }
arm-linux-gnueabihf-strip -o "$OUT/sgbootmark.stripped" "$OUT/sgbootmark"
ls -l "$OUT"; md5sum "$OUT/sgbootmark.stripped"
