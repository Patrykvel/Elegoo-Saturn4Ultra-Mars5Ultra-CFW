#!/bin/sh
# machwatch.sh - started by hook.sh at once after the app (after the reset incident of 11-06; extended for ui_param_ref.bin).
# 1. For 150 s it watches the NEW part of the app log for missing / CRC-failed machine or UI parameters: when that happens,
#    the app wrote DEFAULT settings over the saved file(s). The newest valid backup is put back over the file (the running app
#    keeps the defaults in memory: ONLY A POWER CYCLE loads the restored file) and the event is logged to sglog/machguard.log
#    and sglog/MACHRESET (time stamp, remove it when you have seen it).
# 2. Then, every 60 s, changed valid settings files are saved as rolling backups (machguard.tcl snap).
# Kill switch: /customer/mod/machguard_disable. Env (tests): MW_LOG (app log), MW_STATE (state dir), MW_WAIT (seconds), MW_STEP.
M=${MOD_DIR:-/customer/mod}
[ -f $M/machguard_disable ] && exit 0
LOG=${MW_LOG:-/media/mmcblk0p2/log1}
STATE=${MW_STATE:-/media/mmcblk0p2/sglog}
WAIT=${MW_WAIT:-150}
STEP=${MW_STEP:-60}
off=$(wc -c < "$LOG" 2>/dev/null || echo 0)
t=0
mach_done=0
ui_done=0
while [ $t -lt $WAIT ]; do
    sleep 3
    t=$((t + 3))
    sz=$(wc -c < "$LOG" 2>/dev/null || echo 0)
    [ "$sz" -lt "$off" ] && off=0          # the log was rotated
    if [ $mach_done -eq 0 ] && tail -c +$((off + 1)) "$LOG" 2>/dev/null | grep -a -q -E "can't find machine (parameters|info)|machine_param.*crc"; then
        echo "$(date '+%F %T') the app reported missing/corrupt machine parameters at start: saved settings restored, POWER CYCLE needed" >> $STATE/MACHRESET
        MACHGUARD_MODE=restore jimsh $M/machguard.tcl restore info
        mach_done=1
    fi
    if [ $ui_done -eq 0 ] && tail -c +$((off + 1)) "$LOG" 2>/dev/null | grep -a -q -E "can't find ui (parameters|info)|ui_param.*crc"; then
        echo "$(date '+%F %T') the app reported missing/corrupt ui parameters at start: saved UI settings restored, POWER CYCLE needed" >> $STATE/MACHRESET
        MACHGUARD_MODE=restore jimsh $M/machguard.tcl restore ui
        ui_done=1
    fi
    [ $mach_done -eq 1 ] && [ $ui_done -eq 1 ] && break
done
while :; do
    sleep $STEP
    jimsh $M/machguard.tcl snap
done
