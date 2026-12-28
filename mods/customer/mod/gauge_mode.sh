#!/bin/sh
# Saturn 4 Ultra 16K (Rev A / Rev B) strain-gauge board mode manager (5 Hz <-> 40 Hz).
# Switches /customer/resources/upgrade_cbd_app_lcd_strain_gauge_1.1.0.bin using pre-built
# templates (/customer/mod/gauge_5hz.bin & /customer/mod/gauge_40hz.bin) and monotonically
# bumps BOTH the header version (bytes 4..6) and date (bytes 0..3) so the STM32G0
# bootloader always accepts the update on the next power cycle.
#
# Usage:
#   gauge_mode.sh info              Print KEY=VAL status (read-only, safe during prints)
#   gauge_mode.sh set <5hz|40hz>    Verify idle, bump header, atomically write & verify
#   gauge_mode.sh auto              Auto-upgrade untouched stock 5 Hz (<= 1.1.5) to 40 Hz
#   gauge_mode.sh ack               Clear one-time auto-40Hz notice
#
# Env overrides (for host tests):
#   GAUGE_CUSTOMER, GAUGE_LIVE, GAUGE_CSVDIR, GAUGE_SKIP_IDLE
set -eu

customer_dir=${GAUGE_CUSTOMER:-/customer}
mod_dir=$customer_dir/mod
res_bin=$customer_dir/resources/upgrade_cbd_app_lcd_strain_gauge_1.1.0.bin
tpl_5hz=$mod_dir/gauge_5hz.bin
tpl_40hz=$mod_dir/gauge_40hz.bin
live=${GAUGE_LIVE:-/tmp/sgweb/live.json}
csvdir=${GAUGE_CSVDIR:-/media/mmcblk0p2/sglog}
ver_file=$csvdir/GAUGE_VER
notice_file=$csvdir/GAUGE_AUTO40_NOTICE
keep_5hz_flag=$mod_dir/gauge_keep_5hz
auto_disable_flag=$mod_dir/gauge40_auto_disable
target_file=$mod_dir/TARGET

EXPECTED_SIZE=16296
MD5_5HZ_PAYLOAD="be888c2f1f335d1b7a71a598c6180e4e"
MD5_40HZ_PAYLOAD="6c2a2f20ace4827cdf742451eb4ccc79"

# Read header bytes 0..6 (y_hi y_lo m d va vb vc) and payload MD5 field (bytes 16..31)
read_bin_meta() {
    f=$1
    bin_ok=0
    bin_y=0; bin_m=0; bin_d=0
    bin_va=0; bin_vb=0; bin_vc=0
    bin_pay_md5=""
    bin_mode="unknown"
    [ -f "$f" ] || return 0
    sz=$(wc -c < "$f" | tr -d ' ')
    [ "$sz" = "$EXPECTED_SIZE" ] || return 0
    set -- $(od -An -tu1 -N7 "$f")
    [ $# -eq 7 ] || return 0
    bin_y=$(( $1 * 100 + $2 ))
    bin_m=$3
    bin_d=$4
    bin_va=$5
    bin_vb=$6
    bin_vc=$7
    bin_pay_md5=$(od -An -tx1 -j16 -N16 "$f" | tr -d ' \n\r\t')
    case "$bin_pay_md5" in
        "$MD5_5HZ_PAYLOAD")  bin_mode="5hz" ;;
        "$MD5_40HZ_PAYLOAD") bin_mode="40hz" ;;
        *)                   bin_mode="custom" ;;
    esac
    bin_ok=1
}

ver_to_num() {
    echo $(( $1 * 65536 + $2 * 256 + $3 ))
}

date_to_num() {
    echo $(( $1 * 10000 + $2 * 100 + $3 ))
}

days_in_month() {
    y=$1; m=$2
    case "$m" in
        1|3|5|7|8|10|12) echo 31 ;;
        4|6|9|11)        echo 30 ;;
        2)
            if [ $((y % 400)) -eq 0 ] || { [ $((y % 4)) -eq 0 ] && [ $((y % 100)) -ne 0 ]; }; then
                echo 29
            else
                echo 28
            fi
            ;;
        *) echo 30 ;;
    esac
}

next_calendar_day() {
    y=$1; m=$2; d=$3
    dim=$(days_in_month "$y" "$m")
    d=$((d + 1))
    if [ "$d" -gt "$dim" ]; then
        d=1
        m=$((m + 1))
        if [ "$m" -gt 12 ]; then
            m=1
            y=$((y + 1))
        fi
    fi
    nc_y=$y; nc_m=$m; nc_d=$d
}

compute_next_hdr() {
    # Start from on-disk binary header
    max_va=$bin_va; max_vb=$bin_vb; max_vc=$bin_vc
    max_y=$bin_y;   max_m=$bin_m;   max_d=$bin_d

    # Also consider persistent high-water mark in GAUGE_VER (survives CFW re-flashes)
    if [ -r "$ver_file" ]; then
        sv_ver=""; sv_date=""
        while IFS='=' read -r k v; do
            case "$k" in
                VERSION) sv_ver=$v ;;
                DATE)    sv_date=$v ;;
            esac
        done < "$ver_file"
        case "$sv_ver" in
            [0-9]*.[0-9]*.[0-9]*)
                old_ifs=$IFS; IFS='.'
                set -- $sv_ver
                IFS=$old_ifs
                if [ $# -eq 3 ]; then
                    n1=$(ver_to_num "$1" "$2" "$3")
                    n0=$(ver_to_num "$max_va" "$max_vb" "$max_vc")
                    if [ "$n1" -gt "$n0" ]; then
                        max_va=$1; max_vb=$2; max_vc=$3
                    fi
                fi
                ;;
        esac
        case "$sv_date" in
            [0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9])
                old_ifs=$IFS; IFS='-'
                set -- $sv_date
                IFS=$old_ifs
                if [ $# -eq 3 ]; then
                    sy=${1#0}; sm=${2#0}; sd=${3#0}
                    d1=$(date_to_num "$sy" "$sm" "$sd")
                    d0=$(date_to_num "$max_y" "$max_m" "$max_d")
                    if [ "$d1" -gt "$d0" ]; then
                        max_y=$sy; max_m=$sm; max_d=$sd
                    fi
                fi
                ;;
        esac
    fi

    # Minimum floor: never go below stock 1.1.5 / 2024-01-26
    if [ "$(ver_to_num "$max_va" "$max_vb" "$max_vc")" -lt "$(ver_to_num 1 1 5)" ]; then
        max_va=1; max_vb=1; max_vc=5
    fi
    if [ "$(date_to_num "$max_y" "$max_m" "$max_d")" -lt 20240126 ]; then
        max_y=2024; max_m=1; max_d=26
    fi

    # Bump version strictly by +1 patch (roll over at 255)
    nxt_va=$max_va; nxt_vb=$max_vb; nxt_vc=$((max_vc + 1))
    if [ "$nxt_vc" -gt 255 ]; then
        nxt_vc=0
        nxt_vb=$((nxt_vb + 1))
        if [ "$nxt_vb" -gt 255 ]; then
            nxt_vb=0
            nxt_va=$((nxt_va + 1))
        fi
    fi
    [ "$nxt_va" -le 255 ] || { echo "version counter exhausted"; return 1; }

    # Bump date strictly: use today if valid (2024..2099) and > max_date, else max_date + 1 day
    cur_dn=$(date_to_num "$max_y" "$max_m" "$max_d")
    sys_y=$(date '+%Y' 2>/dev/null || echo 1970)
    sys_m=$(date '+%m' 2>/dev/null || echo 1)
    sys_d=$(date '+%d' 2>/dev/null || echo 1)
    sys_y=${sys_y#0}; sys_m=${sys_m#0}; sys_d=${sys_d#0}
    if [ "$sys_y" -ge 2024 ] && [ "$sys_y" -le 2099 ] && [ "$(date_to_num "$sys_y" "$sys_m" "$sys_d")" -gt "$cur_dn" ]; then
        nxt_y=$sys_y; nxt_m=$sys_m; nxt_d=$sys_d
    else
        next_calendar_day "$max_y" "$max_m" "$max_d"
        nxt_y=$nc_y; nxt_m=$nc_m; nxt_d=$nc_d
    fi
    [ "$nxt_y" -le 2099 ] || { echo "date counter exhausted"; return 1; }
}

read_live_hz() {
    live_hz="0.0"
    live_mode="unknown"
    [ -r "$live" ] || return 0
    hz=$(sed -n 's/.*"gauge":{"hz":\([0-9][0-9.]*\).*/\1/p' "$live" 2>/dev/null | head -n 1)
    [ -n "$hz" ] || return 0
    live_hz=$hz
    hz_int=${hz%%.*}
    case "$hz_int" in
        ''|*[!0-9]*) return 0 ;;
    esac
    if [ "$hz_int" -ge 12 ]; then
        live_mode="40hz"
    elif [ "$hz_int" -ge 1 ]; then
        live_mode="5hz"
    fi
}

check_idle() {
    [ "${GAUGE_SKIP_IDLE:-0}" = 1 ] && return 0
    [ -f "$live" ] || { echo "printer status unavailable"; return 1; }
    stamp=$(head -c 90 "$live" | sed -n 's/.*"now":\([0-9]*\)\..*/\1/p')
    case "$stamp" in ''|*[!0-9]*) echo "printer status has no clock"; return 1 ;; esac
    now=$(date +%s)
    diff=$((now - stamp))
    [ "$diff" -ge -1 ] && [ "$diff" -le 5 ] || { echo "printer status is stale"; return 1; }
    grep -q '"job":{"active":0,' "$live" || { echo "printer is printing"; return 1; }
    if ! grep -q '"xm":{"pos":[-0-9.]*,"idle":1,"busy":0,' "$live"; then
        if grep -q '"xm":{[^}]*"why":"the printer is not idle"' "$live"; then
            echo "printer is not idle (return to the main screen on the printer touchscreen)"
        else
            echo "printer is busy or the tilt is not homed"
        fi
        return 1
    fi
    grep -q '"heat":null' "$live" || grep -q '"heat":{[^}]*"state":0,[^}]*"printing":0,"pre":0,[^}]*"mix":0,' "$live" || {
        echo "switch resin heating and mixing off first"; return 1
    }
}

oct_byte() {
    printf '\\%03o' "$1"
}

cmd_info() {
    if [ ! -f "$tpl_5hz" ] || [ ! -f "$tpl_40hz" ] || [ ! -f "$res_bin" ]; then
        echo "SUPPORTED=0"
        return 0
    fi
    read_bin_meta "$res_bin"
    if [ "$bin_ok" != 1 ]; then
        echo "SUPPORTED=0"
        return 0
    fi
    read_live_hz
    compute_next_hdr
    pending=0
    if [ "$bin_mode" = "5hz" ] && [ "$live_mode" = "40hz" ]; then
        pending=1
    elif [ "$bin_mode" = "40hz" ] && [ "$live_mode" = "5hz" ]; then
        pending=1
    fi
    auto_notice=0
    [ -f "$notice_file" ] && auto_notice=1
    keep_5hz=0
    [ -f "$keep_5hz_flag" ] && keep_5hz=1
    printf 'SUPPORTED=1\n'
    printf 'FILE_MODE=%s\n' "$bin_mode"
    printf 'LIVE_MODE=%s\n' "$live_mode"
    printf 'LIVE_HZ=%s\n' "$live_hz"
    printf 'PENDING_REBOOT=%s\n' "$pending"
    printf 'AUTO_NOTICE=%s\n' "$auto_notice"
    printf 'KEEP_5HZ=%s\n' "$keep_5hz"
    printf 'FILE_VER=%d.%d.%d\n' "$bin_va" "$bin_vb" "$bin_vc"
    printf 'FILE_DATE=%04d-%02d-%02d\n' "$bin_y" "$bin_m" "$bin_d"
    printf 'NEXT_VER=%d.%d.%d\n' "$nxt_va" "$nxt_vb" "$nxt_vc"
    printf 'NEXT_DATE=%04d-%02d-%02d\n' "$nxt_y" "$nxt_m" "$nxt_d"
}

write_gauge_bin() {
    want=$1
    src_tag=$2
    case "$want" in
        5hz)
            tpl=$tpl_5hz
            want_pay_md5=$MD5_5HZ_PAYLOAD
            ;;
        40hz)
            tpl=$tpl_40hz
            want_pay_md5=$MD5_40HZ_PAYLOAD
            ;;
        *)
            echo "invalid gauge mode"
            return 1
            ;;
    esac

    [ -f "$tpl" ] || { echo "gauge firmware template missing"; return 1; }
    [ -f "$res_bin" ] || { echo "target gauge firmware file missing"; return 1; }

    # Verify template integrity before touching anything
    tpl_sz=$(wc -c < "$tpl" | tr -d ' ')
    [ "$tpl_sz" = "$EXPECTED_SIZE" ] || { echo "gauge template size invalid"; return 1; }
    set -- $(dd if="$tpl" bs=2048 skip=1 2>/dev/null | md5sum)
    [ "$1" = "$want_pay_md5" ] || { echo "gauge template checksum mismatch"; return 1; }

    # Check free space on /customer (need >= 64 KB for 16 KB atomic temp file)
    avail_kb=$(df -k "$customer_dir" 2>/dev/null | awk 'NR==2{print $4}')
    case "$avail_kb" in
        ''|*[!0-9]*) ;;
        *)
            if [ "$avail_kb" -lt 64 ]; then
                echo "not enough free space on /customer"
                return 1
            fi
            ;;
    esac

    read_bin_meta "$res_bin"
    [ "$bin_ok" = 1 ] || { echo "current gauge firmware header invalid"; return 1; }
    compute_next_hdr

    y_hi=$((nxt_y / 100))
    y_lo=$((nxt_y % 100))
    hdr_oct="$(oct_byte "$y_hi")$(oct_byte "$y_lo")$(oct_byte "$nxt_m")$(oct_byte "$nxt_d")$(oct_byte "$nxt_va")$(oct_byte "$nxt_vb")$(oct_byte "$nxt_vc")"

    tmp="${res_bin}.sgnew"
    rm -f "$tmp"
    {
        printf "$hdr_oct"
        dd if="$tpl" bs=1 skip=7 2>/dev/null
    } > "$tmp" || { rm -f "$tmp"; echo "failed writing new gauge firmware"; return 1; }
    chmod 644 "$tmp" || { rm -f "$tmp"; echo "chmod failed"; return 1; }

    # Strict readback verification
    out_sz=$(wc -c < "$tmp" | tr -d ' ')
    [ "$out_sz" = "$EXPECTED_SIZE" ] || { rm -f "$tmp"; echo "readback size mismatch"; return 1; }
    set -- $(od -An -tu1 -N7 "$tmp")
    if [ $# -ne 7 ] || [ "$1" != "$y_hi" ] || [ "$2" != "$y_lo" ] || [ "$3" != "$nxt_m" ] || [ "$4" != "$nxt_d" ] || [ "$5" != "$nxt_va" ] || [ "$6" != "$nxt_vb" ] || [ "$7" != "$nxt_vc" ]; then
        rm -f "$tmp"
        echo "readback header mismatch"
        return 1
    fi
    hdr_pay_md5=$(od -An -tx1 -j16 -N16 "$tmp" | tr -d ' \n\r\t')
    set -- $(dd if="$tmp" bs=2048 skip=1 2>/dev/null | md5sum)
    if [ "$1" != "$want_pay_md5" ] || [ "$hdr_pay_md5" != "$want_pay_md5" ]; then
        rm -f "$tmp"
        echo "readback payload checksum mismatch"
        return 1
    fi

    mv -f "$tmp" "$res_bin" || { rm -f "$tmp"; echo "atomic replace failed"; return 1; }
    sync

    # Persist high-water mark so future switches always stay strictly monotonic
    if [ -d "$csvdir" ]; then
        vtmp="$ver_file.tmp"
        {
            printf 'VERSION=%d.%d.%d\n' "$nxt_va" "$nxt_vb" "$nxt_vc"
            printf 'DATE=%04d-%02d-%02d\n' "$nxt_y" "$nxt_m" "$nxt_d"
            printf 'MODE=%s\n' "$want"
            printf 'SOURCE=%s\n' "$src_tag"
        } > "$vtmp" 2>/dev/null && mv -f "$vtmp" "$ver_file" 2>/dev/null || rm -f "$vtmp" 2>/dev/null
        sync
    fi
}

cmd_set() {
    want=${1:-}
    case "$want" in
        5hz|40hz) ;;
        *)
            echo "invalid gauge mode"
            return 1
            ;;
    esac
    check_idle
    write_gauge_bin "$want" "user"

    if [ "$want" = "5hz" ]; then
        printf '5hz\n' > "$keep_5hz_flag" 2>/dev/null || true
    else
        rm -f "$keep_5hz_flag" 2>/dev/null || true
    fi
    rm -f "$notice_file" 2>/dev/null || true
    sync

    printf 'OK=1\n'
    printf 'MODE=%s\n' "$want"
    printf 'VERSION=%d.%d.%d\n' "$nxt_va" "$nxt_vb" "$nxt_vc"
    printf 'DATE=%04d-%02d-%02d\n' "$nxt_y" "$nxt_m" "$nxt_d"
    printf 'NEED_POWER_CYCLE=1\n'
}

cmd_auto() {
    if [ ! -f "$tpl_5hz" ] || [ ! -f "$tpl_40hz" ] || [ ! -f "$res_bin" ]; then
        printf 'ACTION=unsupported\n'
        return 0
    fi
    if [ -f "$auto_disable_flag" ] || [ -f "$keep_5hz_flag" ]; then
        printf 'ACTION=skipped\nREASON=pinned_5hz\n'
        return 0
    fi
    read_bin_meta "$res_bin"
    if [ "$bin_ok" != 1 ]; then
        printf 'ACTION=skipped\nREASON=invalid_bin\n'
        return 0
    fi
    if [ "$bin_mode" = "40hz" ]; then
        printf 'ACTION=already_40hz\n'
        return 0
    fi
    if [ "$bin_mode" != "5hz" ]; then
        printf 'ACTION=skipped\nREASON=custom_bin\n'
        return 0
    fi
    # Any header > stock 1.1.5 means this printer was previously switched back to 5 Hz (v1.1.7+)
    if [ "$(ver_to_num "$bin_va" "$bin_vb" "$bin_vc")" -gt "$(ver_to_num 1 1 5)" ]; then
        printf 'ACTION=skipped\nREASON=reverted_5hz\n'
        return 0
    fi
    # Require sglog mount so persistent GAUGE_VER is always checked before migrating
    if [ ! -d "$csvdir" ]; then
        printf 'ACTION=deferred\nREASON=sglog_unmounted\n'
        return 0
    fi
    if [ -r "$ver_file" ]; then
        sv_mode=""
        while IFS='=' read -r k v; do
            case "$k" in
                MODE) sv_mode=$v ;;
            esac
        done < "$ver_file"
        if [ "$sv_mode" = "5hz" ]; then
            printf 'ACTION=skipped\nREASON=user_5hz\n'
            return 0
        fi
    fi
    if ! check_idle >/dev/null 2>&1; then
        printf 'ACTION=deferred\nREASON=busy\n'
        return 0
    fi

    write_gauge_bin "40hz" "auto"

    ntmp="$notice_file.tmp"
    {
        printf 'VERSION=%d.%d.%d\n' "$nxt_va" "$nxt_vb" "$nxt_vc"
        printf 'DATE=%04d-%02d-%02d\n' "$nxt_y" "$nxt_m" "$nxt_d"
        printf 'MODE=40hz\n'
        printf 'SOURCE=auto\n'
    } > "$ntmp" 2>/dev/null && mv -f "$ntmp" "$notice_file" 2>/dev/null || rm -f "$ntmp" 2>/dev/null
    sync

    printf 'ACTION=upgraded\n'
    printf 'MODE=40hz\n'
    printf 'VERSION=%d.%d.%d\n' "$nxt_va" "$nxt_vb" "$nxt_vc"
    printf 'DATE=%04d-%02d-%02d\n' "$nxt_y" "$nxt_m" "$nxt_d"
    printf 'NEED_POWER_CYCLE=1\n'
}

cmd_ack() {
    rm -f "$notice_file" 2>/dev/null || true
    sync
    printf 'OK=1\n'
}

case "${1:-}" in
    info) cmd_info ;;
    set)  cmd_set "${2:-}" ;;
    auto) cmd_auto ;;
    ack)  cmd_ack ;;
    *)    echo "usage: gauge_mode.sh info|set <5hz|40hz>|auto|ack" >&2; exit 2 ;;
esac
