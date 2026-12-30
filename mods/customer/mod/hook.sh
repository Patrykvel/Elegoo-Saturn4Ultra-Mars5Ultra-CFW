#!/bin/sh
# saturn4-fw mod hook, started from /customer/app0.sh after the chitu app.
# Only touches RAM state (mounts, routes, clock, /tmp), except that newly learned
# cloud IPs are appended to /customer/mod/blackhole_ips. Log: /tmp/mod_hook.log
exec >>/tmp/mod_hook.log 2>&1
M=${MOD_DIR:-/customer/mod}
log() { echo "$(date '+%F %T') $*"; }
log "hook start: $(cat $M/VERSION)"

# machine settings watcher (restores the saved file if the app reports missing parameters at start; rolling backups)
if [ -f $M/machwatch.sh ] && [ ! -f $M/machguard_disable ]; then
    sh $M/machwatch.sh </dev/null >/dev/null 2>&1 &
    log "machwatch started"
fi

# bind-mount one of our files over a stock file (gone at reboot, reapplied here)
bind() {  # src dst
    if [ ! -f "$1" ]; then
        log "$2: $1 missing, skipped"
    elif grep -q " $2 " /proc/mounts; then
        log "$2: already bound"
    elif mount -o bind "$1" "$2"; then
        log "$2: bind OK"
    else
        log "$2: bind FAIL"
    fi
}

# 8.1b: the MQTT lib resolves via 8.8.8.8 itself (ignores /etc/hosts) -> blackhole
# the cloud IPs. Routes work before the network is up, so the known list goes in first.
# Reject RFC1918, loopback, link-local, CGNAT, multicast, reserved, and gateway IPs so
# spoofed DNS responses can never blackhole LAN traffic; newly resolved IPs stay in RAM only.
is_public_ip() {  # ip -> 0 if globally routable unicast IPv4 and not our gateway
    gw=$(ip route 2>/dev/null | awk '/default/{print $3; exit}')
    [ -n "$gw" ] && [ "$1" = "$gw" ] && return 1
    OLDIFS=$IFS; IFS=.; set -- $1; IFS=$OLDIFS
    [ "$#" -eq 4 ] || return 1
    for o in "$1" "$2" "$3" "$4"; do
        case "$o" in ''|*[!0-9]*) return 1 ;; esac
        [ "$o" -le 255 ] || return 1
    done
    case "$1" in
        0|10|127) return 1 ;;
        100) [ "$2" -ge 64 ] && [ "$2" -le 127 ] && return 1 ;;
        169) [ "$2" -eq 254 ] && return 1 ;;
        172) [ "$2" -ge 16 ] && [ "$2" -le 31 ] && return 1 ;;
        192) [ "$2" -eq 168 ] && return 1 ;;
        *) [ "$1" -ge 224 ] && return 1 ;;
    esac
    return 0
}
blackhole() {  # ip
    is_public_ip "$1" || { log "blackhole skip non-public $1"; return 0; }
    ip route add blackhole "$1/32" 2>/dev/null && log "blackhole $1"
}
resolve() {  # name -> IPv4 addresses via real DNS (busybox nslookup skips /etc/hosts)
    nslookup "$1" 2>/dev/null | awk '/^Name:/{n=1} n && /^Address/ {print $NF}' |
        grep -E '^[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+$'
}
refresh_blackholes() {
    [ -f $M/cloud_enable ] && return 0
    for h in $(cat $M/blackhole_hosts); do
        for a in $(resolve "$h"); do
            blackhole "$a"
        done
    done
}

# 7.B: our own root password for telnetd (port 23).
# Telnet is OFF by default; enable from WebGUI Developer card (creates /customer/mod/telnet_enable).
# Never start telnetd while root is locked ("!") before first-visit WebGUI password setup.
bind $M/shadow /etc/shadow
if [ -f $M/telnet_enable ] && grep -q " /etc/shadow " /proc/mounts && grep -q '^root:\$5\$' $M/shadow; then
    if ! pidof telnetd >/dev/null 2>&1; then
        if [ -x /usr/sbin/telnetd ]; then
            /usr/sbin/telnetd -l /bin/login </dev/null >/dev/null 2>&1 && log "telnetd started" || log "telnetd start FAIL"
        elif [ -x /sbin/telnetd ]; then
            /sbin/telnetd -l /bin/login </dev/null >/dev/null 2>&1 && log "telnetd started" || log "telnetd start FAIL"
        else
            busybox telnetd -l /bin/login </dev/null >/dev/null 2>&1 && log "telnetd started (busybox)" || log "telnetd start FAIL"
        fi
    else
        log "telnetd already running"
    fi
elif pidof telnetd >/dev/null 2>&1; then
    killall telnetd 2>/dev/null && log "telnetd stopped (opt-in off)" || true
fi
# Optional SSH (port 22, key login only): the files exist only in images built with SSH=1, and it is OFF until enabled (creates /customer/mod/ssh_enable).
if [ -f $M/ssh_enable ] && [ -f $M/sgssh.sh ]; then
    m=$(sh $M/sgssh.sh start) && log "sgsshd started" || log "sgsshd not started: $m"
fi
if [ ! -f $M/cloud_enable ]; then
    # 8.1: block Elegoo/Chitu cloud + OTA names for curl (/etc/hosts -> /config/hosts)
    bind $M/hosts /config/hosts
    # 8.1b: known cloud IPs, before Wi-Fi is up (MQTT connects ~1 s after WAN)
    for a in $(cat $M/blackhole_ips); do blackhole "$a"; done
else
    log "cloud blocking disabled (cloud_enable present)"
fi

# OTA watch (read only): U-Boot flashes the eMMC copy when this is 1
log "EMMCUpgradeEnable=$(/etc/fw_printenv -n EMMCUpgradeEnable 2>/dev/null)"

# 8.23: the printer's clock is the router's time (the printer's internet is blocked at the
# router, so NTP never worked and the clock stayed at 1970). The router's web server (port 80) sends a Date
# header with ITS LOCAL TIME (labelled GMT); the printer takes it as it is, no time zone, so the printer shows
# what the router shows (summer time included). The system clock is therefore the router's wall time.
router_time() {  # -> "YYYY-MM-DD HH:MM:SS" from the default gateway's HTTP Date header
    gw=$(ip route 2>/dev/null | awk '/default/{print $3; exit}')
    [ -n "$gw" ] || return 1
    h=$(wget -T 4 -S -O /dev/null "http://$gw/" 2>&1 | sed -n 's/^ *[Dd]ate: *//p' | head -1 | tr -d '\r')
    [ -n "$h" ] || return 1
    t=$(date -u -D '%a, %d %b %Y %H:%M:%S GMT' -d "$h" '+%Y-%m-%d %H:%M:%S' 2>/dev/null) || return 1
    case "$t" in 202[4-9]-*|20[3-9][0-9]-*) echo "$t" ;; *) return 1 ;; esac
}
tz_off_s() {
    tz=$(cat $M/tz_min 2>/dev/null | tr -dc '0-9-')
    case "$tz" in ''|'-') echo 0 ;; *) echo $((tz * 60)) ;; esac
}
set_clock() {  # from the router (+ optional saved browser tz_min); only steps when the difference is more than 2 s
    t=$(router_time) || return 1
    new=$(date -u -D '%Y-%m-%d %H:%M:%S' -d "$t" +%s 2>/dev/null) || return 1
    off=$(tz_off_s)
    new=$((new + off))
    d=$((new - $(date +%s))); [ "$d" -lt 0 ] && d=$((0 - d))
    if [ "$d" -gt 2 ]; then
        t_loc=$(date -u -D '%s' -d "$new" '+%Y-%m-%d %H:%M:%S' 2>/dev/null) || return 1
        [ -n "${CLOCK_DRY:-}" ] && { echo "dry run: would set $t_loc (off by $d s, tz=${off}s)"; return 0; }
        date -u -s "$t_loc" >/dev/null 2>&1 || return 1
        log "clock set from the router: $t_loc (was off by $d s, tz=${off}s)"
    fi
    return 0
}

# background: clock + blackhole refresh. The app takes its clock from the (blocked) Chitu server, so we set it
# ourselves (above). If the router gives no usable time for a minute, NTP is tried once per round as a fallback.
(
    tries=0
    until set_clock; do
        tries=$((tries + 1))
        if [ "$tries" -ge 4 ] && ntpd -n -q -p time.google.com >/dev/null 2>&1; then
            off=$(tz_off_s)
            if [ "$off" -ne 0 ]; then
                t_loc=$(date -u -D '%s' -d "$(($(date +%s) + off))" '+%Y-%m-%d %H:%M:%S' 2>/dev/null)
                [ -n "$t_loc" ] && date -u -s "$t_loc" >/dev/null 2>&1
            fi
            log "clock set by ntpd (the router gave no time, tz=${off}s)"; break
        fi
        sleep 15
    done
    log "clock ready: $(date)"
    while :; do
        refresh_blackholes
        sleep 600
        set_clock || log "clock: no time from the router"
    done
) &
bg=$!

# 8.6: dashboard on the printer. The page (mod/www/index.html) and the live force feed
# (/tmp/sgweb/live.json from libsgtap) are served by the app's own web server on :3030;
# sgwebd takes the writes (tare, auto-tare, calibration k) on :8080. Off without a
# reflash: touch /customer/mod/sgwebd_disable (next boot). Log: /tmp/sgwebd.log
if [ ! -f $M/sgwebd_disable ]; then
    (
        while :; do
            jimsh $M/sgwebd.tcl >> /tmp/sgwebd.log 2>&1 < /dev/null
            log "sgwebd exited ($?), restart in 10 s"
            sleep 10
        done
    ) &
    log "sgwebd started"
fi
# Camera relay (sgcam, port 8091): the printer's RTSP camera server -> fragmented MP4 for the dashboard's Camera card. It does nothing until a
# viewer connects (live view only while the printer is idle, one viewer, the camera session is always closed). It reaches the app's RTSP server
# through the printer's own address, which needs the loopback interface up (it is down in the stock firmware: lo is "noop"; bringing it up only
# changes how local connections work). Off without a reflash: touch /customer/mod/sgcam_disable (next boot). Log: /tmp/sgcam.log
if [ -x $M/sgcam ] && [ ! -f $M/sgcam_disable ]; then
    ifconfig lo 127.0.0.1 up 2>/dev/null && log "lo up"
    (
        while :; do
            $M/sgcam >> /tmp/sgcam.log 2>&1 < /dev/null
            log "sgcam exited ($?), restart in 10 s"
            sleep 10
        done
    ) &
    log "sgcam started"
fi
log "hook done (background loop pid $bg)"
