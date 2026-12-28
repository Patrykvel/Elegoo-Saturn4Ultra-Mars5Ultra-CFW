#!/usr/bin/env bash
# Cross-compile mods/src/sgtap/sglumen/sglumen.c -> build/sglumen/sglumen (stripped)
# Linked against the printer's own glibc 2.28 (work/*/fs/rootfs/lib).
# Requires build/lumen_spike/zstddeclib.c and build/lumen_spike/zstd/lib/zstd.h
# (generated once from facebook/zstd v1.5.7 create_single_file_decoder.sh).
set -euo pipefail
cd "$(dirname "$0")/.."
WORK_DIR="${WORK:-work/s4u12k_v154B}"
LIB="$WORK_DIR/fs/rootfs/lib"
ZSTD_C="${ZSTD_C:-build/lumen_spike/zstddeclib.c}"
ZSTD_INC="${ZSTD_INC:-build/lumen_spike/zstd/lib}"
OUT="${SGLUMEN_OUT:-build/sglumen}"
[ -f "$ZSTD_C" ] || { echo "missing $ZSTD_C"; exit 1; }
[ -d "$LIB" ] || { echo "missing $LIB"; exit 1; }
mkdir -p "$OUT"

CC=arm-linux-gnueabihf-gcc
CRT="$(dirname "$($CC -print-file-name=crt1.o)")"
CFLAGS="-std=gnu11 -U_TIME_BITS -U_FILE_OFFSET_BITS -Os -Wall -Wextra -Werror \
  -Wno-format-truncation -Wno-unused-function \
  -march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard -fno-stack-protector \
  -DZSTD_LEGACY_SUPPORT=0 -DZSTD_DISABLE_ASM -DHUF_FORCE_DECOMPRESS_X1 \
  -DZSTD_FORCE_DECOMPRESS_SEQUENCES_SHORT \
  -DSGL_HAVE_STB_PNG -Ibuild/lumen_spike \
  -ffunction-sections -fdata-sections -I$ZSTD_INC"

$CC $CFLAGS -Wl,--gc-sections -Wl,-z,defs -nostdlib \
  -o "$OUT/sglumen.full" \
  "$CRT/crt1.o" "$CRT/crti.o" \
  mods/src/sgtap/sglumen/sglumen.c "$ZSTD_C" \
  "$LIB/libc.so.6" "$CRT/libc_nonshared.a" -lgcc "$CRT/crtn.o" \
  -Wl,--dynamic-linker=/lib/ld-linux-armhf.so.3

arm-linux-gnueabihf-strip -o "$OUT/sglumen" "$OUT/sglumen.full"

bad=$(arm-linux-gnueabihf-objdump -T "$OUT/sglumen" | grep -oE 'GLIBC_[0-9.]+' | sort -uV |
      awk -F_ '{split($2,v,"."); if (v[1]>2 || (v[1]==2 && v[2]>28)) print}')
[ -z "$bad" ] || { echo "newer glibc symbols: $bad"; exit 1; }
unver=$(arm-linux-gnueabihf-objdump -T "$OUT/sglumen" | awk '$3=="*UND*" && $0 !~ /GLIBC_/ && $NF != "" {print $NF}' | grep -v -E '^(w|__gmon_start__|_ITM_|__cxa_finalize)' || true)
[ -z "$unver" ] || { echo "unversioned undefined symbols: $unver"; exit 1; }

ls -lh "$OUT/sglumen"
echo -n "gzipped bytes: "; gzip -9 -c "$OUT/sglumen" | wc -c
arm-linux-gnueabihf-objdump -T "$OUT/sglumen" | awk '/GLIBC_/{print $(NF-1), $NF}' | sort -u | tr '\n' ' '; echo
