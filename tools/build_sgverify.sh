#!/usr/bin/env bash
# Cross-compile mods/src/sgtap/sgverify.c -> build/sgverify/sgverify (Ed25519+SHA-256 verifier for printer, glibc 2.28)
set -euo pipefail
cd "$(dirname "$0")/.."
LIB="${WORK:-work}/fs/rootfs/lib"; CC=arm-linux-gnueabihf-gcc; OUT="${SGVERIFY_OUT:-build/sgverify}"; mkdir -p "$OUT"
CRT="$(dirname "$($CC -print-file-name=crt1.o)")"
$CC -std=gnu11 -U_TIME_BITS -U_FILE_OFFSET_BITS -Os -Wall -Wextra -Werror -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard -fno-stack-protector \
    -nostdlib -o "$OUT/sgverify" "$CRT/crt1.o" "$CRT/crti.o" mods/src/sgtap/sgverify.c "$LIB/libc.so.6" "$CRT/libc_nonshared.a" -lgcc "$CRT/crtn.o" \
    -Wl,--dynamic-linker=/lib/ld-linux-armhf.so.3 -Wl,-z,defs -Wl,-z,max-page-size=4096
bad=$(arm-linux-gnueabihf-objdump -T "$OUT/sgverify" | grep -oE 'GLIBC_[0-9.]+' | sort -uV | awk -F_ '{split($2,v,"."); if (v[1]>2 || (v[1]==2 && v[2]>28)) print}')
[ -z "$bad" ] || { echo "newer glibc symbols: $bad"; exit 1; }
arm-linux-gnueabihf-strip -o "$OUT/sgverify.stripped" "$OUT/sgverify"
ls -l "$OUT"; md5sum "$OUT/sgverify.stripped"
