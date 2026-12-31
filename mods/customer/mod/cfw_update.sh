#!/bin/sh
# Verified in-place CFW overlay updater (mod/* + app0.sh).
# Never touches U-Boot, kernel, rootfs, /media/mmcblk0p1/ChituUpgrade.bin (stock backup),
# /customer/mod/shadow (password), /customer/mod/telnet_enable, ssh_enable, ssh/ (SSH keys), or *_disable flags.
#
# Usage:
#   cfw_update.sh info           Print current target/build metadata
#   cfw_update.sh stage          Decode /tmp/cfw_stage/upload.b64, verify archive, target, MD5s & idle state
#   cfw_update.sh apply          Re-verify staged package, back up /customer/mod, atomically apply & sync
#   cfw_update.sh clear          Remove staged files
#
# Env overrides (for host tests):
#   CFW_CUSTOMER, CFW_LIVE, CFW_STAGE, CFW_BAKDIR, CFW_SKIP_IDLE
set -eu

customer_dir=${CFW_CUSTOMER:-/customer}
mod_dir=$customer_dir/mod
target_file=$mod_dir/TARGET
build_file=$mod_dir/BUILD
live=${CFW_LIVE:-/tmp/sgweb/live.json}
stage_dir=${CFW_STAGE:-/tmp/cfw_stage}
bak_dir=${CFW_BAKDIR:-/media/mmcblk0p2/sglog/mod_backup}

cur_target=""
cur_label=""
cur_board=""
cur_stock_ver=""
cur_heater=1

load_cur_target() {
    [ -r "$target_file" ] || { echo "printer TARGET metadata missing"; return 1; }
    while IFS='=' read -r k v; do
        case "$k" in
            TARGET_ID|TARGET)    cur_target=$v ;;
            TARGET_LABEL|LABEL)  cur_label=$v ;;
            TARGET_BOARD|BOARD)  cur_board=$v ;;
            STOCK_VERSION)       cur_stock_ver=$v ;;
            HAS_HEATER)          [ -n "$v" ] && cur_heater=$v ;;
        esac
    done < "$target_file"
    [ -n "$cur_target" ] && [ -n "$cur_board" ] && [ -n "$cur_stock_ver" ] || {
        echo "printer TARGET metadata incomplete"
        return 1
    }
}

check_idle() {
    [ "${CFW_SKIP_IDLE:-0}" = 1 ] && return 0
    [ -f "$live" ] || { echo "printer status unavailable"; return 1; }
    stamp=$(head -c 90 "$live" | sed -n 's/.*"now":\([0-9]*\)\..*/\1/p')
    case "$stamp" in ''|*[!0-9]*) echo "printer status has no clock"; return 1 ;; esac
    now=$(date +%s)
    [ "$now" -ge "$stamp" ] && [ $((now - stamp)) -le 5 ] || { echo "printer status is stale"; return 1; }
    if ! grep -q '"job":{"active":0,' "$live"; then
        j_act=$(sed -n 's/.*"job":{"active":\([0-9]*\).*/\1/p' "$live" | head -n 1)
        j_ph=$(sed -n 's/.*"job":{[^}]*"phase":"\([^"]*\)".*/\1/p' "$live" | head -n 1)
        j_lay=$(sed -n 's/.*"job":{[^}]*"layer":\([-0-9]*\).*/\1/p' "$live" | head -n 1)
        j_file=$(sed -n 's/.*"job":{[^}]*"file":"\([^"]*\)".*/\1/p' "$live" | head -n 1)
        j_file=${j_file##*/}
        if [ "$j_act" = 1 ]; then
            detail="active=1"
            [ -n "$j_ph" ] && detail="$detail, phase=$j_ph"
            [ -n "$j_lay" ] && [ "$j_lay" != -1 ] && detail="$detail, layer=$j_lay"
            [ -n "$j_file" ] && detail="$detail, file=$j_file"
            echo "printer is printing ($detail) — if idle, wait ~30 s or power-cycle the printer"
        else
            echo "printer is printing (job state unavailable)"
        fi
        return 1
    fi
    if ! grep -q '"xm":{"pos":[-0-9.]*,"idle":1,"busy":0,' "$live"; then
        if grep -q '"xm":{[^}]*"why":"the printer is not idle"' "$live"; then
            echo "printer is not idle (return to the main screen on the printer touchscreen)"
        else
            echo "printer is busy or the tilt is not homed"
        fi
        return 1
    fi
    if [ "$cur_heater" = 0 ]; then
        grep -q '"heat":null' "$live" || grep -q '"heat":{[^}]*"state":0,[^}]*"printing":0,"pre":0,[^}]*"mix":0,' "$live" || {
            echo "stop resin mixing first"; return 1
        }
    else
        grep -q '"heat":{[^}]*"state":0,[^}]*"printing":0,"pre":0,[^}]*"mix":0,' "$live" || {
            echo "switch resin heating and mixing off first"; return 1
        }
    fi
}

valid_relpath() {
    p=$1
    case "$p" in
        ""|/*|*..*|*\\*|*" "*|*"	"*) return 1 ;;
        app0.sh) return 0 ;;
        mod/shadow|mod/shadow.*|mod/telnet_enable|mod/ssh_enable|mod/ssh|mod/ssh/*|mod/RELEASE|mod/cfw_allow_unsigned|mod/gauge_keep_5hz|mod/*_disable) return 1 ;;
        mod/*)
            # Only allow safe path characters
            bad=$(printf '%s' "$p" | tr -d 'A-Za-z0-9._/-')
            [ -z "$bad" ] || return 1
            return 0
            ;;
        *) return 1 ;;
    esac
}

pkg_format=""
pkg_target=""
pkg_label=""
pkg_board=""
pkg_stock_ver=""
pkg_build=""
pkg_date=""
pkg_variant=""
pkg_signed=0
n_total=0
n_changed=0
need_power_cycle=0
need_sgwebd_restart=0
changed_list=""

verify_pkg_dir() {
    pkg=$stage_dir/pkg
    [ -f "$pkg/MANIFEST" ] || { echo "invalid package: MANIFEST missing"; return 1; }
    [ -f "$pkg/FILES.md5" ] || { echo "invalid package: FILES.md5 missing"; return 1; }
    [ -d "$pkg/files" ] || { echo "invalid package: files directory missing"; return 1; }

    # Reject any symlinks or special files inside package (defense-in-depth)
    if [ -n "$(find "$pkg" -type l 2>/dev/null)" ]; then
        echo "invalid package: symlinks are not allowed"
        return 1
    fi
    if [ -n "$(find "$pkg" ! -type f ! -type d 2>/dev/null)" ]; then
        echo "invalid package: special files are not allowed"
        return 1
    fi

    pkg_format=""
    pkg_target=""
    pkg_label=""
    pkg_board=""
    pkg_stock_ver=""
    pkg_build=""
    pkg_date=""
    pkg_variant=""
    while IFS='=' read -r k v; do
        case "$k" in
            FORMAT)        pkg_format=$v ;;
            TARGET)        pkg_target=$v ;;
            LABEL)         pkg_label=$v ;;
            BOARD)         pkg_board=$v ;;
            STOCK_VERSION) pkg_stock_ver=$v ;;
            BUILD)         pkg_build=$v ;;
            DATE)          pkg_date=$v ;;
            VARIANT)       pkg_variant=$v ;;
        esac
    done < "$pkg/MANIFEST"

    [ "$pkg_format" = "1" ] || { echo "unsupported package format"; return 1; }
    [ -n "$pkg_build" ] || { echo "package BUILD name missing"; return 1; }

    # Strict anti-cross-flash checks (target + board + stock firmware version)
    [ "$pkg_target" = "$cur_target" ] || {
        echo "wrong printer target: package is for $pkg_target, printer is $cur_target"
        return 1
    }
    [ "$pkg_board" = "$cur_board" ] || {
        echo "wrong board revision: package is for $pkg_board, printer is $cur_board"
        return 1
    }
    [ "$pkg_stock_ver" = "$cur_stock_ver" ] || {
        echo "wrong stock firmware version: package is for $pkg_stock_ver, printer is $cur_stock_ver"
        return 1
    }

    n_total=0
    n_changed=0
    need_power_cycle=0
    need_sgwebd_restart=0
    changed_list=""
    max_file_bytes=0
    delta_bytes=0

    while read -r md5 mode rel extra; do
        [ -n "${md5:-}" ] || continue
        [ -z "${extra:-}" ] || { echo "malformed FILES.md5 entry"; return 1; }
        case "$md5" in
            [0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]) ;;
            *) echo "invalid md5 in manifest"; return 1 ;;
        esac
        case "$mode" in
            644|755) ;;
            *) echo "invalid file mode $mode for $rel"; return 1 ;;
        esac
        valid_relpath "$rel" || { echo "disallowed path in package: $rel"; return 1; }

        src="$pkg/files/$rel"
        [ -f "$src" ] && [ ! -L "$src" ] || { echo "missing file in package: $rel"; return 1; }
        set -- $(md5sum "$src")
        [ "$1" = "$md5" ] || { echo "checksum mismatch for $rel"; return 1; }

        n_total=$((n_total + 1))
        dst="$customer_dir/$rel"
        same=0
        old_sz=0
        if [ -f "$dst" ]; then
            old_sz=$(wc -c < "$dst" | tr -d ' ')
            set -- $(md5sum "$dst")
            [ "$1" = "$md5" ] && same=1
        fi
        if [ "$same" = 0 ]; then
            new_sz=$(wc -c < "$src" | tr -d ' ')
            [ "$new_sz" -gt "$max_file_bytes" ] && max_file_bytes=$new_sz
            if [ "$new_sz" -gt "$old_sz" ]; then
                delta_bytes=$((delta_bytes + new_sz - old_sz))
            fi
            n_changed=$((n_changed + 1))
            if [ -z "$changed_list" ]; then changed_list=$rel; else changed_list="$changed_list,$rel"; fi
            case "$rel" in
                mod/libsgtap.so|app0.sh|mod/hook.sh|mod/sgcam) need_power_cycle=1 ;;
                mod/sgwebd.tcl|mod/machlib.tcl|mod/www/app.gz.bin) need_sgwebd_restart=1 ;;
            esac
        fi
    done < "$pkg/FILES.md5"

    [ "$n_total" -gt 0 ] || { echo "package contains no files"; return 1; }

    # Cryptographic signature verification (Ed25519 + SHA-256 over MANIFEST + all files).
    # Rollout-safe: invalid/tampered signatures ALWAYS fail; unsigned packages fail by default
    # unless explicit opt-in /customer/mod/cfw_allow_unsigned (or CFW_ALLOW_UNSIGNED=1) is set.
    pkg_signed=0
    if [ -x "$mod_dir/sgverify" ] && [ -r "$mod_dir/cfw_pub.key" ]; then
        set +e
        "$mod_dir/sgverify" pkg "$mod_dir/cfw_pub.key" "$pkg" >/dev/null 2>&1
        vrc=$?
        set -e
        if [ "$vrc" -eq 0 ]; then
            pkg_signed=1
        elif [ "$vrc" -eq 2 ]; then
            if [ -f "$mod_dir/cfw_allow_unsigned" ] || [ "${CFW_ALLOW_UNSIGNED:-0}" = 1 ]; then
                pkg_signed=0
            else
                echo "unsigned update package (missing SIG_ED25519; create /customer/mod/cfw_allow_unsigned for dev/legacy packages)"
                return 1
            fi
        else
            echo "package Ed25519 signature verification FAILED"
            return 1
        fi
    fi

    # Check free space on /customer (need room for delta + largest atomic temp file + 128 KB margin)
    avail_kb=$(df -k "$customer_dir" 2>/dev/null | awk 'NR==2{print $4}')
    case "$avail_kb" in
        ''|*[!0-9]*) ;;
        *)
            need_kb=$(( (delta_bytes + max_file_bytes) / 1024 + 128 ))
            if [ "$avail_kb" -lt "$need_kb" ]; then
                echo "not enough free space on /customer (need ${need_kb} KB, have ${avail_kb} KB)"
                return 1
            fi
            ;;
    esac
}

cmd_info() {
    load_cur_target
    cur_build=""
    [ -r "$build_file" ] && cur_build=$(head -n 1 "$build_file")
    printf 'TARGET=%s\nLABEL=%s\nBOARD=%s\nSTOCK_VERSION=%s\nBUILD=%s\n' \
        "$cur_target" "$cur_label" "$cur_board" "$cur_stock_ver" "$cur_build"
}

cmd_stage() {
    load_cur_target
    check_idle
    b64="$stage_dir/upload.b64"
    tgz="$stage_dir/upload.tar.gz"
    pkg="$stage_dir/pkg"
    [ -f "$b64" ] || { echo "uploaded file missing"; return 1; }
    rm -rf "$pkg" "$tgz"
    mkdir -p "$pkg"
    base64 -d "$b64" > "$tgz" 2>/dev/null || { rm -rf "$pkg" "$tgz"; echo "invalid upload encoding"; return 1; }
    rm -f "$b64"

    # Inspect tar entries before extracting (block symlinks, hardlinks, special files, path traversal)
    listing=$(gunzip -c "$tgz" 2>/dev/null | tar tvf - 2>/dev/null) || {
        rm -rf "$pkg" "$tgz"; echo "not a valid .tar.gz update package"; return 1
    }
    [ -n "$listing" ] || { rm -rf "$pkg" "$tgz"; echo "empty archive"; return 1; }
    bad_type=$(printf '%s\n' "$listing" | while IFS= read -r l; do
        [ -n "$l" ] || continue
        case "$l" in
            -*|d*)
                case "$l" in
                    *" -> "*|*" link to "*) printf '%s\n' "$l"; break ;;
                esac
                ;;
            *) printf '%s\n' "$l"; break ;;
        esac
    done)
    if [ -n "$bad_type" ]; then
        rm -rf "$pkg" "$tgz"
        echo "links or special files are not allowed in archive"
        return 1
    fi
    entries=$(gunzip -c "$tgz" 2>/dev/null | tar tf - 2>/dev/null) || {
        rm -rf "$pkg" "$tgz"; echo "not a valid .tar.gz update package"; return 1
    }
    [ -n "$entries" ] || { rm -rf "$pkg" "$tgz"; echo "empty archive"; return 1; }
    bad_entry=$(printf '%s\n' "$entries" | while IFS= read -r e; do
        case "$e" in
            /*|*..*|*\\*) printf '%s\n' "$e"; break ;;
            MANIFEST|FILES.md5|files|files/|files/*) ;;
            *) printf '%s\n' "$e"; break ;;
        esac
    done)
    if [ -n "$bad_entry" ]; then
        rm -rf "$pkg" "$tgz"
        echo "unexpected entry in archive: $bad_entry"
        return 1
    fi

    gunzip -c "$tgz" | (cd "$pkg" && tar xf -) || {
        rm -rf "$pkg" "$tgz"; echo "failed to extract archive"; return 1
    }
    rm -f "$tgz"

    verify_pkg_dir || { rm -rf "$pkg"; return 1; }

    printf 'TARGET=%s\nLABEL=%s\nBOARD=%s\nSTOCK_VERSION=%s\nBUILD=%s\nDATE=%s\nVARIANT=%s\nSIGNED=%s\nTOTAL=%s\nCHANGED=%s\nNEED_POWER_CYCLE=%s\nNEED_SGWEBD_RESTART=%s\nFILES=%s\n' \
        "$pkg_target" "$pkg_label" "$pkg_board" "$pkg_stock_ver" "$pkg_build" "$pkg_date" "$pkg_variant" "$pkg_signed" \
        "$n_total" "$n_changed" "$need_power_cycle" "$need_sgwebd_restart" "$changed_list"
}

rollback_from_backup() {
    bak_file=$1
    [ -f "$bak_file" ] || return 1
    # Clean any half-staged temporary files first
    find "$customer_dir" -maxdepth 4 -name '*.cfwnew' -exec rm -f {} + 2>/dev/null || true
    gunzip -c "$bak_file" 2>/dev/null | (cd "$customer_dir" && tar xf -) 2>/dev/null || return 1
    sync
    return 0
}

cmd_apply() {
    load_cur_target
    check_idle
    verify_pkg_dir

    pkg=$stage_dir/pkg

    # Back up all current overlay files (all files in FILES.md5 plus known mod files,
    # including cs1237_fix.ko, hosts, blackhole_*; never shadow or *_disable flags).
    # Abort before touching /customer if backup creation or gzip integrity check fails.
    mkdir -p "$bak_dir" || { echo "failed to create backup directory"; return 1; }
    bak_name="mod_$(date '+%Y%m%d_%H%M%S').tar.gz"
    bak_path="$bak_dir/$bak_name"
    bak_tmp="${bak_path}.tmp"
    bak_list="$stage_dir/backup_files.list"
    rm -f "$bak_tmp" "$bak_list"

    {
        for f in app0.sh mod/www mod/VERSION mod/BUILD mod/TARGET mod/hook.sh \
                 mod/sgwebd.tcl mod/libsgtap.so mod/sgcam mod/sgverify mod/sgbootmark mod/orbitos.png mod/cfw_pub.key \
                 mod/machlib.tcl mod/machguard.tcl mod/machwatch.sh \
                 mod/stock_restore.sh mod/cfw_update.sh mod/gauge_mode.sh \
                 mod/gauge_5hz.bin mod/gauge_40hz.bin mod/cs1237_fix.ko \
                 mod/hosts mod/blackhole_hosts mod/blackhole_ips; do
            [ -e "$customer_dir/$f" ] && printf '%s\n' "$f"
        done
        while read -r _md5 _mode rel _extra; do
            [ -n "${rel:-}" ] || continue
            [ -e "$customer_dir/$rel" ] && printf '%s\n' "$rel"
        done < "$pkg/FILES.md5"
    } | sort -u > "$bak_list"

    if [ ! -s "$bak_list" ]; then
        rm -f "$bak_list"
        echo "backup failed: no existing files found to back up"
        return 1
    fi

    bak_tar="$stage_dir/backup.tar"
    rm -f "$bak_tar"
    if ! (cd "$customer_dir" && set -- $(cat "$bak_list") && tar cf "$bak_tar" "$@"); then
        rm -f "$bak_tar" "$bak_tmp" "$bak_list"
        echo "backup creation failed; aborting update"
        return 1
    fi
    if ! gzip -c "$bak_tar" > "$bak_tmp"; then
        rm -f "$bak_tar" "$bak_tmp" "$bak_list"
        echo "backup compression failed; aborting update"
        return 1
    fi
    rm -f "$bak_tar"
    if ! gzip -t "$bak_tmp" 2>/dev/null; then
        rm -f "$bak_tmp" "$bak_list"
        echo "backup integrity check failed; aborting update"
        return 1
    fi
    mv -f "$bak_tmp" "$bak_path" || { rm -f "$bak_tmp" "$bak_list"; echo "backup rename failed"; return 1; }
    rm -f "$bak_list"
    sync

    # Keep newest 5 backups (BusyBox head has no negative -n)
    count=$(ls -1 "$bak_dir"/mod_*.tar.gz 2>/dev/null | wc -l | tr -d ' ')
    if [ "$count" -gt 5 ]; then
        drop=$((count - 5))
        ls -1 "$bak_dir"/mod_*.tar.gz 2>/dev/null | sort | head -n "$drop" | while IFS= read -r old; do
            [ -n "$old" ] && rm -f "$old"
        done
    fi

    # Build ordered list of changed files (VERSION/BUILD last so metadata flips at the end)
    chg_list="$stage_dir/changed_files.list"
    chg_tail="$stage_dir/changed_tail.list"
    rm -f "$chg_list" "$chg_tail"
    staged_bytes=0
    while read -r md5 mode rel extra; do
        [ -n "${md5:-}" ] || continue
        src="$pkg/files/$rel"
        dst="$customer_dir/$rel"
        if [ -f "$dst" ]; then
            set -- $(md5sum "$dst")
            [ "$1" = "$md5" ] && continue
        fi
        new_sz=$(wc -c < "$src" | tr -d ' ')
        staged_bytes=$((staged_bytes + new_sz))
        case "$rel" in
            mod/VERSION|mod/BUILD) printf '%s %s %s\n' "$md5" "$mode" "$rel" >> "$chg_tail" ;;
            *)                     printf '%s %s %s\n' "$md5" "$mode" "$rel" >> "$chg_list" ;;
        esac
    done < "$pkg/FILES.md5"
    [ -f "$chg_tail" ] && cat "$chg_tail" >> "$chg_list"
    rm -f "$chg_tail"

    if [ -s "$chg_list" ]; then
        # Prefer two-phase staging (stage + verify + sync all .cfwnew, then fast rename)
        # whenever /customer has enough free space; otherwise fall back to per-file sync + rename.
        two_phase=0
        avail_kb=$(df -k "$customer_dir" 2>/dev/null | awk 'NR==2{print $4}')
        case "$avail_kb" in
            ''|*[!0-9]*) ;;
            *)
                need_all_kb=$(( staged_bytes / 1024 + 128 ))
                [ "$avail_kb" -ge "$need_all_kb" ] && two_phase=1
                ;;
        esac

        if [ "$two_phase" = 1 ]; then
            # Phase 1: write, chmod, and readback-verify all .cfwnew files before touching live files
            while read -r md5 mode rel; do
                src="$pkg/files/$rel"
                dst="$customer_dir/$rel"
                mkdir -p "$(dirname "$dst")"
                tmp="${dst}.cfwnew"
                if ! cp "$src" "$tmp" || ! chmod "$mode" "$tmp"; then
                    find "$customer_dir" -maxdepth 4 -name '*.cfwnew' -exec rm -f {} + 2>/dev/null || true
                    rm -f "$chg_list"
                    echo "staging failed for $rel"
                    return 1
                fi
                set -- $(md5sum "$tmp")
                if [ "$1" != "$md5" ]; then
                    find "$customer_dir" -maxdepth 4 -name '*.cfwnew' -exec rm -f {} + 2>/dev/null || true
                    rm -f "$chg_list"
                    echo "readback checksum mismatch for $rel"
                    return 1
                fi
            done < "$chg_list"
            sync

            # Phase 2: fast rename of all pre-synced files (rollback from backup on error)
            while read -r md5 mode rel; do
                dst="$customer_dir/$rel"
                tmp="${dst}.cfwnew"
                if ! mv -f "$tmp" "$dst"; then
                    if rollback_from_backup "$bak_path"; then rb_note="rolled back"; else rb_note="ROLLBACK FAILED — restore manually from $bak_name"; fi
                    rm -f "$chg_list"
                    echo "replace failed for $rel ($rb_note)"
                    return 1
                fi
            done < "$chg_list"
        else
            # Low-headroom fallback: per-file write + verify + sync + rename with rollback on failure
            while read -r md5 mode rel; do
                src="$pkg/files/$rel"
                dst="$customer_dir/$rel"
                mkdir -p "$(dirname "$dst")"
                tmp="${dst}.cfwnew"
                if ! cp "$src" "$tmp" || ! chmod "$mode" "$tmp"; then
                    rm -f "$tmp" "$chg_list"
                    if rollback_from_backup "$bak_path"; then rb_note="rolled back"; else rb_note="ROLLBACK FAILED — restore manually from $bak_name"; fi
                    echo "write failed for $rel ($rb_note)"
                    return 1
                fi
                set -- $(md5sum "$tmp")
                if [ "$1" != "$md5" ]; then
                    rm -f "$tmp" "$chg_list"
                    if rollback_from_backup "$bak_path"; then rb_note="rolled back"; else rb_note="ROLLBACK FAILED — restore manually from $bak_name"; fi
                    echo "readback checksum mismatch for $rel ($rb_note)"
                    return 1
                fi
                sync
                if ! mv -f "$tmp" "$dst"; then
                    rm -f "$tmp" "$chg_list"
                    if rollback_from_backup "$bak_path"; then rb_note="rolled back"; else rb_note="ROLLBACK FAILED — restore manually from $bak_name"; fi
                    echo "replace failed for $rel ($rb_note)"
                    return 1
                fi
                sync
            done < "$chg_list"
        fi
        rm -f "$chg_list"
    fi

    sync
    if [ ! -f "$mod_dir/bootmark_disable" ] && [ -x "$mod_dir/sgbootmark" ] && [ -f "$mod_dir/orbitos.png" ]; then
        "$mod_dir/sgbootmark" "$customer_dir" "$cur_target" "$mod_dir/orbitos.png" >/dev/null 2>&1 || true
    fi
    rm -rf "$stage_dir"

    printf 'APPLIED=%s\nBUILD=%s\nNEED_POWER_CYCLE=%s\nNEED_SGWEBD_RESTART=%s\nBACKUP=%s\nGAUGE_AUTO40=0\nGAUGE_AUTO40_VER=\n' \
        "$n_changed" "$pkg_build" "$need_power_cycle" "$need_sgwebd_restart" "$bak_name"
}

cmd_clear() {
    rm -rf "$stage_dir"
    echo cleared
}

case "${1:-}" in
    info)  cmd_info ;;
    stage) cmd_stage ;;
    apply) cmd_apply ;;
    clear) cmd_clear ;;
    *) echo "usage: cfw_update.sh info|stage|apply|clear" >&2; exit 2 ;;
esac
