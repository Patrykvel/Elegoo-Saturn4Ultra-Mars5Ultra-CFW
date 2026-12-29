#!/bin/sh
# machwatch.sh - started by hook.sh at once after the app (after the reset incident of 11-06; extended for ui_param_ref.bin).
# 1. For 150 s it watches the NEW part of the app log for missing / CRC-failed machine or UI parameters: when that happens,
#    the app loaded DEFAULT settings into RAM. The newest valid backup is put back over the file(s) from p2 (sglog),
#    and chitu is restarted once (guarded by /tmp/machguard_restarted) so it reloads the restored files before the user
#    sees Device Setup and overwrites them. The event is logged to sglog/machguard.log and sglog/MACHRESET.
# 2. Then, every 60 s, changed valid settings files are saved as rolling backups (machguard.tcl snap).
# Kill switch: /customer/mod/machguard_disable.
# Env (tests): MW_LOG, MW_STATE, MW_WAIT, MW_STEP, MW_STAMP, MW_RESTART_CMD.
M=${MOD_DIR:-/customer/mod}
[ -f $M/machguard_disable ] && exit 0
LOG=${MW_LOG:-/media/mmcblk0p2/log1}
STATE=${MW_STATE:-/media/mmcblk0p2/sglog}
WAIT=${MW_WAIT:-150}
STEP=${MW_STEP:-60}
STAMP=${MW_STAMP:-/tmp/machguard_restarted}
off=$(wc -c < "$LOG" 2>/dev/null || echo 0)
t=0
mach_done=0
ui_done=0
restored=0

check_missing() {
    sz=$(wc -c < "$LOG" 2>/dev/null || echo 0)
    [ "$sz" -lt "$off" ] && off=0          # the log was rotated
    if [ $mach_done -eq 0 ] && tail -c +$((off + 1)) "$LOG" 2>/dev/null | grep -a -q -E "can't find machine (parameters|info)|machine_param.*crc"; then
        if MACHGUARD_MODE=restore jimsh $M/machguard.tcl restore info; then
            echo "$(date '+%F %T') the app reported missing/corrupt machine parameters at start: saved settings restored" >> $STATE/MACHRESET
            restored=1
        fi
        mach_done=1
    fi
    if [ $ui_done -eq 0 ] && tail -c +$((off + 1)) "$LOG" 2>/dev/null | grep -a -q -E "can't find ui (parameters|info)|ui_param.*crc"; then
        if MACHGUARD_MODE=restore jimsh $M/machguard.tcl restore ui; then
            echo "$(date '+%F %T') the app reported missing/corrupt ui parameters at start: saved UI settings restored" >> $STATE/MACHRESET
            restored=1
        fi
        ui_done=1
    fi
}

restart_chitu() {
    [ -f "$STAMP" ] && return 0
    : > "$STAMP"
    sync
    if [ -n "${MW_RESTART_CMD:-}" ]; then
        sh -c "$MW_RESTART_CMD"
        return $?
    fi
    pid=$(pidof chitu 2>/dev/null)
    if [ -n "$pid" ]; then
        kill $pid 2>/dev/null
        i=0
        while kill -0 $pid 2>/dev/null && [ $i -lt 25 ]; do
            sleep 0.2
            i=$((i + 1))
        done
        if kill -0 $pid 2>/dev/null; then
            kill -9 $pid 2>/dev/null
            sleep 0.5
        fi
    fi
    cd /
    export LD_LIBRARY_PATH="${LD_LIBRARY_PATH:-:/config/lib}"
    if [ -f "$M/libsgtap.so" ] && [ ! -f "$M/sgtap_disable" ]; then
        LD_PRELOAD="$M/libsgtap.so" /customer/resources/chitu </dev/null >/dev/null 2>&1 &
    else
        /customer/resources/chitu </dev/null >/dev/null 2>&1 &
    fi
    echo "$(date '+%F %T') auto-restarted chitu after settings restore" >> "$STATE/machguard.log"
}

while [ $t -lt $WAIT ]; do
    sleep 3
    t=$((t + 3))
    check_missing
    if [ $restored -eq 1 ]; then
        # Brief grace window in case both machine & UI warnings appear ~20 ms apart
        if [ $mach_done -eq 0 ] || [ $ui_done -eq 0 ]; then
            sleep 1
            check_missing
        fi
        restart_chitu
        break
    fi
    [ $mach_done -eq 1 ] && [ $ui_done -eq 1 ] && break
done
while :; do
    sleep $STEP
    jimsh $M/machguard.tcl snap
done
