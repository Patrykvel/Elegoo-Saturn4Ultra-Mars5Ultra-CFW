#!/usr/bin/env bash
# Create mods/customer/mod/shadow: the stock /etc/shadow with a new root password
# (SHA-256 crypt "$5$", same scheme as stock) OR a locked root account ("!") for
# public releases (no published default password — owner sets their own on first WebGUI visit).
#
# Usage:
#   tools/mkshadow.sh [work_dir]          # interactive password prompt (dev builds)
#   tools/mkshadow.sh --lock [work_dir]   # locked root ("!") for public release images
set -euo pipefail
LOCK=0
if [ "${1:-}" = "--lock" ]; then
    LOCK=1
    shift
fi
WORK="${1:-work}"
STOCK="$WORK/fs/rootfs/etc/shadow"
OUT="${OUT:-mods/customer/mod/shadow}"       # OUT=mods/release/shadow tools/mkshadow.sh --lock work/s4u12k_v154B
[ -r "$STOCK" ] || { echo "$STOCK missing (run unpack.py --extract-fs)"; exit 1; }
if [ "$LOCK" = 1 ]; then
    awk -F: -v OFS=: '$1=="root"{$2="!"} {print}' "$STOCK" > "$OUT"
    chmod 600 "$OUT"
    grep -c '^root:!:' "$OUT" >/dev/null && echo "wrote $OUT (root account locked '!' for first-visit WebGUI setup)"
else
    HASH="$(openssl passwd -5)"          # prompts twice, no echo
    case "$HASH" in '$5$'*) ;; *) echo "hash failed"; exit 1;; esac
    awk -F: -v OFS=: -v h="$HASH" '$1=="root"{$2=h} {print}' "$STOCK" > "$OUT"
    chmod 600 "$OUT"
    grep -c '^root:\$5\$' "$OUT" >/dev/null && echo "wrote $OUT (root password replaced, other lines stock)"
fi
