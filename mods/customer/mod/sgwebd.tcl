# sgwebd.tcl - write helper for the dashboard hosted on the printer (step 8.6).
# Runs under the stock jimsh (Jim Tcl 0.80), started by hook.sh. Ports 80 (so that
# http://<printer>/ opens the dashboard) and 8080 (the page's API calls).
# The page itself, the printer API (SDCP websocket), files and the live force feed
# (/tmp/sgweb/live.json, written by libsgtap) all come from the app's own web server on
# port 3030, which is read only. This helper only takes the few writes:
#   GET  /                 -> redirect to the page on :3030
#   POST /api/cmd          body "tare" | "untare" | "auto 0|1" | "k <counts/g>" |
#                          "heat P TPRE H TPRINT [Z]" (pre-heat 0|1, C, heating during print 0|1, C, Z 0|1 = move the plate with the pre-heat) |
#                          "waitmin2 MIN2 N [GRAD2 [WIN2 [NG]]]" (second minimum wait, >= 1 s, from layer N to the end; N 0 = off; second set change / window from layer NG) | "wait DW WH GRAD WIN MIN [DB [WT]]" (dynamic wait 0|1, Continuous heating 0|1,
#                          g/s 0.2-5, s 0.6-3, s >= 1, dynamic wait on bottom layers 0|1,
#                          tare in the wait 0|1) | "settings save|restore|defaults" |
#                          "tilt N A B C D E F S P R T X Y" (N 0-999, speeds 10-144 even, stage
#                          angles E F X Y 0 or 10-120 even) | "tilt stock" |
#                          "slowset A B C D E F" (slow layer set: speeds 10-144 even, angles E F
#                          0 or 10-120 even) | "slowbeep 0|1|test" (dev: beep 2 layers before a slow range; test beep) | "mx on" | "mx off" | "mx set T1 T2 T3 T4 MIRX MIRY" (Multi Exposure, AA variant: quadrant times in s >= 0.1, mirror flags) | "expo off" | "expo B N" (exposure time of the bottom / normal layers in ms 0-60000, "-" = the file's value; allowed without a job: the times wait for the next job) | "waitov 0|1" (ignore the slicer wait after retract while the dynamic wait is on) | "gsync ON AUTO OFFSET_MS" | "gsync search" (release synced to the gauge poll clock) | "slowlayers 0|1" (slow layer lists on/off) | "tilt2 0|1" (two-stage fix) | "joblog 0|1" (CSV per print) | "uisleep IDLE PRINT" (UI loop sleep, ms 5-500)
#                          -> /tmp/sgweb/cmd.<id> for libsgtap (result in live.json "cmd")
#   POST /api/slow         body "<print file name without extension>\n<layer list>": checks the
#                          list (layers 1-based, "20-35" / "120", separated by commas, spaces
#                          or lines, "#" comments; same rules as libsgtap sgtilt.c) and writes
#                          sglog/layertilt/<name>.txt -> {"ok":true,"nl":layers,"nr":ranges}
#   POST /api/slowdel      body "<name>": deletes that list
#   POST /api/fprof        body "<print file name without extension>\n<profile name>" (empty = none): sglog/fileprofile/<name>.txt
#   POST /api/flex         body "on" | "off": backup of the machine settings file (sglog/machine_backups), then the library command "flex on|off" (Flex Plate card)
#   POST /api/profdel      body "<profile name>": deletes sglog/profiles/<name>.txt and the file links to it
#   (the page reads the lists through :3030, /media/mmcblk0p2/sglog/layertilt/)
#   POST /api/machine     body "<label>\n<name value>\n..." (settings of machlib.tcl mach_keys, ints in range):
#                          backup of the saved machine settings file (last 10 in sglog/machine_backups/), the
#                          values patched into it, its CRC recomputed, written + read back -> {"ok":true,"n":..,"backup":".."}
#   POST /api/machine/restore  body "<backup file name>": the backup (CRC checked) becomes the saved file
#   POST /api/machine/delete body "<backup file name>": deletes that backup from sglog/machine_backups
#   POST /api/tldel        body "<job log name>\n...": deletes only the time-lapse of those jobs (the logs stay)
#   POST /api/logdel       body "<job log name>\n...": deletes job logs (<date>_<name>.csv / boot<n>_<name>.csv)
#   POST /api/wtdel        body "<wait test log name>\n...": deletes sglog/waittest/waittest_<h>mm_<date>_<time>.csv (not the one being written)
#                          and their .txt, never the running job's; tilt_*.csv are not touched
#   (cmd "mset NAME OLD NEW" = one live machine setting, libsgtap sgmach.c)
#   (cmd "lcdswap NAME RESET" = replace the image of a running lcdshow, RESET 0/1; cmd "lcdshow NAME UV SECS" / "lcdoff": show a stream image on the exposure LCD with the UV off (UV 0) or up to 100 %,
#    fan 100 % on all the time, 1-30 s, idle printer only, libsgtap sgdisp.c; NAME = text | grid | full | a file sglcd/<name>.bin)
#   POST /api/clock        body "YYYY-MM-DD HH:MM:SS" (the browser's wall time): sets the system clock, only while it
#                          is unset (before 2020) and the year is 2024-2039; the router sync in hook.sh still wins later
#   POST /api/calib?k=K[&plate=P] body = calibration details (JSON, < 8 KB): appended to
#                          sglog/calibration.log, then "k K [P]" as above
#   POST /api/calskip      persists sglog/CAL_SKIP (one-time first-run wizard skip)
#   GET  /api/stock/check  verify the cached stock image and that the printer is idle
#   POST /api/stock/restore body "RESTORE STOCK V1.5.9\nauth:<password>": arm eMMC update, then reboot
#   POST /api/password     body "<new password>\nauth:<current password>": changes the printer (= telnet root) password
# PASSWORD: the root password of mod/shadow (bind-mounted over /etc/shadow by hook.sh). A critical endpoint takes the
# password as the LAST line of its body, "auth:<password>" (take_auth), and answers 403 unless auth_check accepts it:
#   set pa [take_auth $body]; set m [auth_check [lindex $pa 1]]; if {$m ne ""} { return [err $c 403 $m] }
# 5 wrong passwords lock the critical endpoints for 5 minutes. The password is never logged or stored.
# LOGIN: every POST except /api/login, /api/logout and /api/clock needs the header
#   X-SG-Token: <32 hex> from POST /api/login (body = the printer password, same 5-wrong lock; answer {"ok":true,"token":..,"ttl":s});
#   missing / unknown = 401 {"error":"login required"}. Tokens live in memory only (a restart ends all logins), at most 20; a login has NO
#   time limit (it ends by log out, a restart or a password change). GET /api/session -> {"in":b,"left":s,"ttl":s}
#   (left / ttl = a huge constant), POST /api/logout (this login), POST /api/logout_all.
#   GET  /api/ssh          {"avail":b,"on":b,"boot":b,"keys":n}; avail = 0 in images built without SSH=1
#   POST /api/ssh          body "0" = off, "1" = on with the saved keys, "1\n<public key lines>" = save these ssh-ed25519 keys instead, then on
#   GET  /api/ping
#   GET  /api/popup        checks /dev/fb0 for an active touchscreen modal ("confirm" 1-button, "dual" 2-button error, or "dual_std" 2-button Window 9 e.g. Power-Loss Recovery)
#   POST /api/popup/dismiss injects a touch tap (/dev/input/event0) on the chosen modal button
# Answers reflect Access-Control-Allow-Origin only for a validated Origin (http://<allowed-host>:3030), never "*".
# DNS-rebinding defense: Host must be an IPv4 literal, localhost, the system hostname (or <hostname>.local),
# or a hostname listed in /customer/mod/allowed_hosts (or SGWEBD_ALLOWED_HOSTS).
# Env (tests): SGWEBD_PORT (list), SGWEBD_LIVEDIR, SGWEBD_CSVDIR, SGWEBD_MACHFILE, SGWEBD_SHADOW, SGWEBD_ETCSHADOW,
#              SGWEBD_HOSTNAME, SGWEBD_ALLOWED_HOSTS, SGWEBD_ALLOWED_HOSTS_FILE.

set ports   [env SGWEBD_PORT {80 8080}]
set livedir [env SGWEBD_LIVEDIR /tmp/sgweb]
set csvdir  [env SGWEBD_CSVDIR /media/mmcblk0p2/sglog]
set page_src /customer/mod/www/index.html
set page     $page_src
set page_gz  /customer/mod/www/app.gz.bin
set page_rt  [file join $livedir index.html]
set page_ver ""
set page_gz_mt 0
proc ensure_www {{force 0}} {
    global page page_src page_gz page_rt page_ver page_gz_mt livedir
    if {![file isfile $page_gz] || ([file isfile $page_src] && [file size $page_src] > 4096)} {
        set page $page_src
        set page_ver ""
        if {[file isfile $page_src]} {
            catch { set page_ver "[file mtime $page_src]-[file size $page_src]" }
        }
        if {[file isfile $page_src] && ($force || ![file isfile $page_rt] || [file size $page_rt] > 256)} {
            catch {file mkdir $livedir}
            catch {
                set f [open "$page_rt.tmp" w]
                puts -nonewline $f "<!doctype html><script>location.replace(\"$page_src\")</script>\n"
                close $f
                exec chmod 644 "$page_rt.tmp"
                file rename -force "$page_rt.tmp" $page_rt
            }
        }
        return
    }
    set mt 0
    catch { set mt [file mtime $page_gz] }
    if {!$force && [file isfile $page_rt] && [file size $page_rt] > 1000 && $page_ver ne "" && $mt == $page_gz_mt} {
        set page $page_rt
        return
    }
    catch {file mkdir $livedir}
    if {![catch {exec /bin/sh -c {gzip -dc "$1" > "$2.tmp" && chmod 644 "$2.tmp" && mv -f "$2.tmp" "$2"} _ $page_gz $page_rt} err]} {
        set page $page_rt
        set page_gz_mt $mt
        if {[catch {set page_ver [string range [lindex [exec md5sum $page_gz] 0] 0 7]}]} {
            set page_ver [file size $page_gz]
        }
        log "unpacked $page_gz -> $page_rt (v=$page_ver)"
    } else {
        log "unpack $page_gz failed: $err"
    }
}
set mfile   [env SGWEBD_MACHFILE /media/mmcblk0p1/machine_param_ref.bin]
set mbakdir $csvdir/machine_backups
set moddir  [file dirname [info script]]
set stockscript [file join $moddir stock_restore.sh]
set cfwscript   [file join $moddir cfw_update.sh]
set gaugescript [file join $moddir gauge_mode.sh]
set cfwstage    [env SGWEBD_CFWSTAGE /tmp/cfw_stage]
set cfgstage    [env SGWEBD_CFGSTAGE /tmp/sgcfg_stage]
set cfgbakdir   $csvdir/config_backups
set targetfile  [file join $moddir TARGET]
set stock_ver "V1.5.9"
if {[file exists $targetfile]} {
    catch {
        set tf [open $targetfile r]
        foreach line [split [read $tf] "\n"] {
            if {[string match "STOCK_VERSION=*" $line]} {
                set v [string trim [string range $line 14 end]]
                if {$v ne ""} { set stock_ver $v }
            }
        }
        close $tf
    }
}
set shadowfile [env SGWEBD_SHADOW [file join [file dirname [info script]] shadow]]
set etcshadow [env SGWEBD_ETCSHADOW /etc/shadow]
set allowed_hosts_file [env SGWEBD_ALLOWED_HOSTS_FILE [file join $moddir allowed_hosts]]
set allowed_hosts_env  [env SGWEBD_ALLOWED_HOSTS ""]
set hostname_override  [env SGWEBD_HOSTNAME ""]
set auth_fails {}
set auth_until {}
set seq 0
set sess {}          ;# login sessions: token -> expiry (seconds of uptime)
set sess_ttl 604800  ;# sliding login session TTL: 7 days of uptime
set req_tok ""       ;# the X-SG-Token header of the request being handled
set req_cors ""      ;# validated Origin header for CORS reflection (never "*")
set req_ip "unknown" ;# client IP for per-IP login lockout
set active_conns 0
source [file join [file dirname [info script]] machlib.tcl]

proc log {msg} {
    puts "[clock format [clock seconds] -format {%Y-%m-%d %H:%M:%S}] $msg"
    flush stdout
}

proc cors_hdrs {} {
    global req_cors
    if {$req_cors ne ""} {
        return "Access-Control-Allow-Origin: $req_cors\r\nVary: Origin\r\n"
    }
    return "Vary: Origin\r\n"
}

proc reply {c code body {ctype application/json} {extra {}}} {
    set text [dict get {200 OK 204 {No Content} 302 Found 400 {Bad Request} 401 Unauthorized 403 Forbidden
                        404 {Not Found} 405 {Method Not Allowed} 413 {Payload Too Large}
                        500 {Internal Server Error}} $code]
    $c puts -nonewline "HTTP/1.1 $code $text\r\nContent-Type: $ctype\r\nContent-Length: [string length $body]\r\n"
    $c puts -nonewline "[cors_hdrs]Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
    $c puts -nonewline "Access-Control-Allow-Headers: Content-Type, X-SG-Token\r\nCache-Control: no-store\r\nConnection: close\r\n"
    foreach {k v} $extra { $c puts -nonewline "$k: $v\r\n" }
    $c puts -nonewline "\r\n$body"
}

proc err {c code msg} { reply $c $code "{\"error\":\"[json_esc $msg]\"}" }

proc json_esc {s} {
    string map [list \
        "\\" "\\\\" "\"" "\\\"" "\n" " " "\r" "" "\t" " " \
        "\x00" "" "\x01" "" "\x02" "" "\x03" "" "\x04" "" "\x05" "" "\x06" "" "\x07" "" \
        "\x08" "" "\x0b" "" "\x0c" "" "\x0e" "" "\x0f" "" "\x10" "" "\x11" "" "\x12" "" \
        "\x13" "" "\x14" "" "\x15" "" "\x16" "" "\x17" "" "\x18" "" "\x19" "" "\x1a" "" \
        "\x1b" "" "\x1c" "" "\x1d" "" "\x1e" "" "\x1f" ""] $s
}

proc url_dec {s} {
    set s [string map {+ " "} $s]
    set out ""
    set i 0
    set n [string length $s]
    while {$i < $n} {
        set ch [string index $s $i]
        if {$ch eq "%" && $i + 2 < $n && [scan [string range $s [expr {$i + 1}] [expr {$i + 2}]] %x v] == 1} {
            append out [format %c $v]
            incr i 3
        } else {
            append out $ch
            incr i
        }
    }
    return $out
}

proc kv_parse {text} {
    set d {}
    foreach line [split $text "\n"] {
        set i [string first "=" $line]
        if {$i > 0} {
            dict set d [string range $line 0 $i-1] [string range $line [expr {$i + 1}] end]
        }
    }
    return $d
}

proc kv_get {d k {def ""}} {
    if {[dict exists $d $k]} { return [dict get $d $k] }
    return $def
}

# the first line of what stock_restore.sh printed, when it is a plain sentence (shown on the page)
proc stock_msg {result} {
    set line [lindex [split $result "\n"] 0]
    if {[regexp {^[A-Za-z0-9 .,'-]{1,80}$} $line] && ![string match "child process*" $line]} { return $line }
    return "stock restore unavailable"
}

proc cfw_msg {result} {
    set line [string trim [lindex [split $result "\n"] 0]]
    if {$line ne "" && ![string match "child process*" $line]} {
        return [json_esc [string range $line 0 159]]
    }
    return "CFW update check failed"
}

proc cfg_cur_info {} {
    global moddir targetfile stock_ver
    set d [dict create TARGET "" LABEL "" BOARD "" STOCK_VERSION $stock_ver VERSION "" BUILD ""]
    if {[file isfile $targetfile]} {
        catch {
            set f [open $targetfile r]
            set td [kv_parse [read $f]]
            close $f
            foreach {sk dk} {TARGET_ID TARGET LABEL LABEL BOARD BOARD STOCK_VERSION STOCK_VERSION} {
                set v [kv_get $td $sk]
                if {$v ne ""} { dict set d $dk $v }
            }
        }
    }
    foreach {fn dk} {VERSION VERSION BUILD BUILD} {
        set p [file join $moddir $fn]
        if {[file isfile $p]} {
            catch {
                set f [open $p r]
                set v [string trim [lindex [split [read $f] "\n"] 0]]
                close $f
                if {$v ne ""} { dict set d $dk $v }
            }
        }
    }
    return $d
}

proc cfg_is_printing {} {
    global livedir
    set lp [file join $livedir live.json]
    if {![file isfile $lp]} { return 0 }
    set busy 0
    catch {
        set f [open $lp r]
        set t [read $f]
        close $f
        if {[string first "\"job\":\{\"active\":1" $t] >= 0} { set busy 1 }
    }
    return $busy
}

# Future-proof full config backup: packs all sglog/ config files & subdirs (excluding runtime logs,
# media, and backup folders), machine_param_ref.bin, and non-secret mod flags into a verified .tar.gz.
proc cfg_pack {out_tgz} {
    global csvdir mfile moddir
    set info [cfg_cur_info]
    set created [clock format [clock seconds] -format {%Y-%m-%d %H:%M:%S UTC} -gmt 1]
    set sh {
        set -e
        csvdir=$1; mfile=$2; moddir=$3; out_tgz=$4
        tgt=$5; lbl=$6; brd=$7; sver=$8; ver=$9; bld=${10}; created=${11}
        tmp="/tmp/sgcfg_pack_$$"
        rm -rf "$tmp"
        mkdir -p "$tmp/sglog"
        trap 'rm -rf "$tmp"' EXIT

        n_sg=0
        if [ -d "$csvdir" ]; then
            for item in "$csvdir"/*; do
                [ -e "$item" ] || continue
                base=$(basename "$item")
                case "$base" in .* ) continue ;; esac
                if [ -f "$item" ] && [ ! -L "$item" ]; then
                    inc=1
                    case "$base" in
                        calibration.log) inc=1 ;;
                        *.csv|*.txt|*.log|*.bin|*.tar|*.tar.gz|*.tgz|*.zip|*.gz|*.mp4|*.h264|*.jpg|*.jpeg|*.png|*.tmp|*.bak|*.new) inc=0 ;;
                    esac
                    if [ "$inc" = 1 ]; then
                        sz=$(wc -c < "$item" | tr -d ' ')
                        if [ "$sz" -le 262144 ]; then
                            cp "$item" "$tmp/sglog/$base"
                            n_sg=$((n_sg + 1))
                        fi
                    fi
                elif [ -d "$item" ] && [ ! -L "$item" ]; then
                    case "$base" in
                        timelapse|waittest|mod_backup|machine_backups|config_backups|live_backup*|tmp*|logs|log) continue ;;
                    esac
                    (cd "$csvdir" && find "$base" -maxdepth 3 -type f 2>/dev/null) | while IFS= read -r rel; do
                        [ -n "$rel" ] || continue
                        bn=$(basename "$rel")
                        case "$bn" in
                            .*|*.csv|*.bin|*.tar|*.tar.gz|*.tgz|*.zip|*.gz|*.mp4|*.h264|*.jpg|*.jpeg|*.png|*.tmp|*.bak|*.new) continue ;;
                        esac
                        src="$csvdir/$rel"
                        [ -f "$src" ] && [ ! -L "$src" ] || continue
                        sz=$(wc -c < "$src" | tr -d ' ')
                        [ "$sz" -le 262144 ] || continue
                        dst="$tmp/sglog/$rel"
                        mkdir -p "$(dirname "$dst")"
                        cp "$src" "$dst"
                    done
                fi
            done
        fi
        n_sg=$(find "$tmp/sglog" -type f 2>/dev/null | wc -l | tr -d ' ')
        [ "$n_sg" -gt 0 ] || rmdir "$tmp/sglog" 2>/dev/null || true

        has_mach=0
        if [ -f "$mfile" ] && [ ! -L "$mfile" ]; then
            sz=$(wc -c < "$mfile" | tr -d ' ')
            if [ "$sz" -gt 0 ] && [ "$sz" -le 65536 ]; then
                mkdir -p "$tmp/machine"
                cp "$mfile" "$tmp/machine/machine_param_ref.bin"
                has_mach=1
            fi
        fi

        n_mod=0
        for mf in telnet_enable cloud_enable tz_min; do
            src="$moddir/$mf"
            if [ -f "$src" ] && [ ! -L "$src" ]; then
                sz=$(wc -c < "$src" | tr -d ' ')
                if [ "$sz" -le 4096 ]; then
                    mkdir -p "$tmp/mod"
                    cp "$src" "$tmp/mod/$mf"
                    n_mod=$((n_mod + 1))
                fi
            fi
        done

        : > "$tmp/MD5SUMS"
        (cd "$tmp" && find sglog machine mod -type f 2>/dev/null | sort | while IFS= read -r p; do
            md5sum "$p"
        done) > "$tmp/MD5SUMS"

        {
            printf 'FORMAT=1\n'
            printf 'TARGET=%s\n' "$tgt"
            printf 'LABEL=%s\n' "$lbl"
            printf 'BOARD=%s\n' "$brd"
            printf 'STOCK_VERSION=%s\n' "$sver"
            printf 'VERSION=%s\n' "$ver"
            printf 'BUILD=%s\n' "$bld"
            printf 'CREATED=%s\n' "$created"
            printf 'HAS_MACHINE=%s\n' "$has_mach"
            printf 'SGLOG_FILES=%s\n' "$n_sg"
            printf 'MOD_FILES=%s\n' "$n_mod"
        } > "$tmp/MANIFEST"

        parts="MANIFEST MD5SUMS"
        [ -d "$tmp/sglog" ] && parts="$parts sglog"
        [ -d "$tmp/machine" ] && parts="$parts machine"
        [ -d "$tmp/mod" ] && parts="$parts mod"
        (cd "$tmp" && tar cf - $parts 2>/dev/null) | gzip -c > "$out_tgz"
    }
    exec /bin/sh -c $sh _ $csvdir $mfile $moddir $out_tgz \
        [kv_get $info TARGET] [kv_get $info LABEL] [kv_get $info BOARD] \
        [kv_get $info STOCK_VERSION] [kv_get $info VERSION] [kv_get $info BUILD] $created
}

proc telnet_running {} {
    expr {![catch {exec pidof telnetd}]}
}

proc telnet_flag {} {
    global moddir
    file exists [file join $moddir telnet_enable]
}

proc telnet_set {on} {
    global moddir
    set flag [file join $moddir telnet_enable]
    if {$on} {
        if {[shadow_is_locked]} { return "set the printer password first before enabling telnet" }
        # Never start telnet unless our bound /etc/shadow is active
        set ok 0
        catch {
            set f [open /proc/mounts r]
            set m [read $f]
            close $f
            if {[string first " /etc/shadow " $m] >= 0} { set ok 1 }
        }
        if {!$ok} { return "root password shadow not mounted" }
        set f [open $flag w]
        close $f
        if {![telnet_running]} {
            catch {exec /bin/sh -c {
                if [ -x /usr/sbin/telnetd ]; then /usr/sbin/telnetd -l /bin/login </dev/null >/dev/null 2>&1
                elif [ -x /sbin/telnetd ]; then /sbin/telnetd -l /bin/login </dev/null >/dev/null 2>&1
                else busybox telnetd -l /bin/login </dev/null >/dev/null 2>&1; fi
            }}
        }
        if {![telnet_running]} { return "could not start telnetd" }
        log "telnet enabled (port 23)"
    } else {
        catch {file delete $flag}
        if {[file exists $flag]} { return "could not remove telnet_enable flag" }
        catch {exec killall telnetd}
        log "telnet disabled"
    }
    return ""
}

proc ssh_do {what} {
    global moddir
    exec /bin/sh [file join $moddir sgssh.sh] $what
}

proc ssh_running {} {
    expr {![catch {exec pidof sgsshd}]}
}

proc ssh_key_count {} {
    global moddir
    set p [file join $moddir ssh authorized_keys]
    if {![file exists $p]} { return 0 }
    set n 0
    if {![catch {set f [open $p r]}]} {
        set data [read $f]
        close $f
        foreach line [split $data "\n"] {
            set line [string trim $line]
            if {[regexp {^ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAI[A-Za-z0-9+/]{43}( [A-Za-z0-9@._ -]*)?$} $line]} {
                incr n
            }
        }
    }
    return $n
}

proc ssh_json {} {
    global moddir
    if {![file exists [file join $moddir sgssh.sh]] || ![file exists [file join $moddir sgsshd]]} {
        return "\"avail\":0,\"on\":0,\"boot\":0,\"keys\":0"
    }
    return "\"avail\":1,\"on\":[ssh_running],\"boot\":[file exists [file join $moddir ssh_enable]],\"keys\":[ssh_key_count]"
}

# "" = every line is an ssh-ed25519 public key (options in front of a key are refused), else the message
proc ssh_keys_bad {lines} {
    if {[llength $lines] < 1 || [llength $lines] > 8} { return "enter 1 to 8 public keys, one per line" }
    foreach l $lines {
        if {![regexp {^ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAI[A-Za-z0-9+/]{43}( [A-Za-z0-9@._ -]*)?$} $l]} {
            return "not an ssh-ed25519 public key (the content of id_ed25519.pub)"
        }
    }
    return ""
}

proc ssh_set {on lines} {
    global moddir
    set flag [file join $moddir ssh_enable]
    set dir [file join $moddir ssh]
    if {![file exists [file join $moddir sgssh.sh]]} { return "this firmware image has no SSH server" }
    if {!$on} {
        catch {file delete $flag}
        catch {ssh_do stop}
        if {[file exists $flag]} { return "could not remove ssh_enable flag" }
        log "ssh disabled"
        return ""
    }
    if {[llength $lines] > 0} {
        set m [ssh_keys_bad $lines]
        if {$m ne ""} { return $m }
        file mkdir $dir
        set new [file join $dir authorized_keys.new]
        set f [open $new w]
        $f puts [join $lines "\n"]
        $f close
        file rename -force $new [file join $dir authorized_keys]
    }
    if {[catch {ssh_do keys} n] || $n < 1} { return "add your public key first" }
    set f [open $flag w]
    $f close
    if {[catch {ssh_do start} m]} {
        catch {file delete $flag}
        return "could not start SSH: [lindex [split $m \n] 0]"
    }
    catch {exec sync}
    log "ssh enabled (port 22, $n key(s))"
    return ""
}

proc cloud_flag {} {
    global moddir
    file exists [file join $moddir cloud_enable]
}

proc cloud_blocked {} {
    set b 0
    catch {
        set f [open /proc/mounts r]
        set m [read $f]
        close $f
        if {[string first " /config/hosts " $m] >= 0} { set b 1 }
    }
    if {!$b} {
        catch {
            set r [exec ip route]
            if {[string first "blackhole " $r] >= 0} { set b 1 }
        }
    }
    return $b
}

proc cloud_set {on} {
    global moddir
    set flag [file join $moddir cloud_enable]
    if {$on} {
        set f [open $flag w]
        close $f
        catch {exec /bin/sh -c {
            if grep -q " /config/hosts " /proc/mounts; then
                umount /config/hosts 2>/dev/null || umount -l /config/hosts 2>/dev/null
            fi
            for a in $(cat /customer/mod/blackhole_ips 2>/dev/null); do
                ip route del blackhole "$a/32" 2>/dev/null || ip route del blackhole "$a" 2>/dev/null
            done
            ip route 2>/dev/null | awk '/^blackhole /{print $2}' | while read r; do
                ip route del blackhole "$r" 2>/dev/null
            done
            sync
        }}
        if {[cloud_blocked]} { return "could not remove cloud block" }
        log "Elegoo cloud enabled (hosts unmounted, blackhole routes removed)"
    } else {
        catch {file delete $flag}
        if {[file exists $flag]} { return "could not remove cloud_enable flag" }
        catch {exec /bin/sh -c {
            if [ -f /customer/mod/hosts ] && ! grep -q " /config/hosts " /proc/mounts; then
                mount -o bind /customer/mod/hosts /config/hosts 2>/dev/null
            fi
            for a in $(cat /customer/mod/blackhole_ips 2>/dev/null); do
                ip route add blackhole "$a/32" 2>/dev/null
            done
            sync
        }}
        log "Elegoo cloud blocked (hosts bound, blackhole routes active)"
    }
    return ""
}

# ---- printer password = the root password in mod/shadow ($5$ = SHA-256 crypt, made by busybox mkpasswd) ----
proc shadow_read {} {
    global shadowfile
    if {[catch {set f [open $shadowfile r]; set d [read $f]; close $f}]} { return "" }
    return $d
}

proc shadow_root_hash {} {
    foreach l [split [shadow_read] "\n"] {
        if {[string match "root:*" $l]} { return [lindex [split $l :] 1] }
    }
    return ""
}

# 1 = root account is locked ("!" / "*") or has no $5$ password yet (first-boot setup required)
proc shadow_is_locked {} {
    set h [shadow_root_hash]
    return [expr {![regexp {^\$5\$[^$]+\$[./0-9A-Za-z]+$} $h]}]
}

# the hash of pw with the given salt ("" when mkpasswd fails); the password goes in on stdin, never in a command line
proc pw_hash {pw salt} {
    if {[catch {exec mkpasswd -P 0 -m sha256 -S $salt << "$pw\n"} h]} { return "" }
    return [string trim $h]
}

# "" = the password is right, else the message for the page (per-IP lockout)
proc auth_check {pw} {
    global auth_fails auth_until req_ip
    set now [clock seconds]
    set ip [expr {$req_ip ne "" ? $req_ip : "unknown"}]
    # purge expired lockouts so the dicts stay bounded
    foreach {k u} $auth_until {
        if {$u <= $now} { dict unset auth_until $k }
    }
    if {[dict exists $auth_until $ip]} {
        set until [dict get $auth_until $ip]
        if {$now < $until} {
            return "too many wrong passwords, try again in [expr {($until - $now + 59) / 60}] min"
        }
    }
    if {$pw eq ""} { return "password required" }
    set h [shadow_root_hash]
    if {![regexp {^\$5\$([^$]+)\$[./0-9A-Za-z]+$} $h -> salt]} {
        log "password check unavailable: no usable root hash"
        return "password check unavailable"
    }
    set got [pw_hash $pw $salt]
    if {$got eq ""} { log "password check unavailable: mkpasswd failed"; return "password check unavailable" }
    if {$got eq $h} {
        catch {dict unset auth_fails $ip}
        return ""
    }
    if {[dict size $auth_fails] >= 32 && ![dict exists $auth_fails $ip]} {
        set auth_fails {}
    }
    set f [expr {[dict exists $auth_fails $ip] ? [dict get $auth_fails $ip] + 1 : 1}]
    dict set auth_fails $ip $f
    log "wrong password from $ip ($f)"
    if {$f >= 5} {
        if {[dict size $auth_until] >= 32 && ![dict exists $auth_until $ip]} {
            set auth_until {}
        }
        dict set auth_until $ip [expr {$now + 300}]
        dict unset auth_fails $ip
        log "5 wrong passwords from $ip: critical actions locked for 5 min"
    }
    return "wrong password"
}

# a protected body is "<payload>\nauth:<password>" -> {payload password}
proc take_auth {body} {
    set i [string last "\nauth:" $body]
    if {$i < 0} { return [list $body ""] }
    return [list [string range $body 0 $i-1] [string range $body [expr {$i + 6}] end]]
}

# new root password: "" = done, else the error. Atomic (temp file + rename), the old file stays as shadow.bak.
proc pw_set {new} {
    global shadowfile etcshadow
    if {[string length $new] < 1 || [string length $new] > 64 || [string first "\n" $new] >= 0 || [string first "\r" $new] >= 0} {
        return "the new password needs 1 to 64 characters"
    }
    if {[catch {string map {" " ""} [string trim [exec od -An -tx1 -N8 /dev/urandom]]} salt] || [string length $salt] != 16} {
        set salt [format %016x [clock microseconds]]
    }
    set h [pw_hash $new $salt]
    if {![regexp {^\$5\$[^$]+\$[./0-9A-Za-z]+$} $h]} { return "hashing failed" }
    set out {}
    set found 0
    foreach l [split [shadow_read] "\n"] {
        if {[string match "root:*" $l]} {
            set f [split $l :]
            set l [join [lreplace $f 1 1 $h] :]
            set found 1
        }
        lappend out $l
    }
    if {!$found} { return "no root entry in the shadow file" }
    set tmp $shadowfile.new
    if {[catch {
        exec cp $shadowfile $shadowfile.bak
        set f [open $tmp w]; puts -nonewline $f [join $out "\n"]; close $f
        exec chmod 600 $tmp $shadowfile.bak
        exec sync
    } e]} { catch {file delete $tmp}; return "could not write the shadow file ($e)" }
    if {[shadow_root_hash_of $tmp] ne $h} { catch {file delete $tmp}; return "read-back of the new shadow file failed" }
    if {[catch {exec mv -f $tmp $shadowfile; exec sync} e]} { return "could not replace the shadow file ($e)" }
    catch {file delete $shadowfile.bak}
    # /etc/shadow is a bind mount of the OLD file (now replaced, so a second bind cannot stack on it): unmount, bind the new one.
    # A power cut here loses nothing: the rename above is atomic and hook.sh binds the file again at the next boot.
    if {![catch {exec grep -q " $etcshadow " /proc/mounts}]} {
        catch {exec umount $etcshadow}
        set bound 0
        for {set k 0} {$k < 5 && !$bound} {incr k} {
            if {[catch {exec mount -o bind $shadowfile $etcshadow} e]} { log "password: bind attempt $k failed: $e"; after 200 } else { set bound 1 }
        }
        if {!$bound} { return "saved, but /etc/shadow was not updated: restart the printer" }
    }
    return ""
}

proc shadow_root_hash_of {file} {
    if {[catch {set f [open $file r]; set d [read $f]; close $f}]} { return "" }
    foreach l [split $d "\n"] {
        if {[string match "root:*" $l]} { return [lindex [split $l :] 1] }
    }
    return ""
}

# ---- login sessions (for the writes of the page): a random token kept in memory only, sent as X-SG-Token ----
proc mono {} {
    if {[catch {set f [open /proc/uptime r]; set d [read $f]; close $f}]} { return [clock seconds] }
    return [expr {int([lindex $d 0])}]
}

proc sess_purge {} {
    global sess
    set now [mono]
    foreach {t e} $sess { if {$e <= $now} { dict unset sess $t } }
}

# the seconds left of the login of this request (0 = not logged in); touch = restart the time limit
proc sess_left {touch} {
    global sess sess_ttl req_tok
    sess_purge
    if {$req_tok eq "" || ![dict exists $sess $req_tok]} { return 0 }
    if {$touch} { dict set sess $req_tok [expr {[mono] + $sess_ttl}] }
    return [expr {[dict get $sess $req_tok] - [mono]}]
}

proc sess_new {} {
    global sess sess_ttl
    sess_purge
    if {[catch {string map {" " ""} [string trim [exec od -An -tx1 -N16 /dev/urandom]]} tok] || ![regexp {^[0-9a-f]{32}$} $tok]} { return "" }
    while {[dict size $sess] >= 20} {                      ;# never more than 20 logins: the oldest goes
        set oldt ""; set olde 0
        foreach {t e} $sess { if {$oldt eq "" || $e < $olde} { set oldt $t; set olde $e } }
        dict unset sess $oldt
    }
    dict set sess $tok [expr {[mono] + $sess_ttl}]
    return $tok
}

# a command for libsgtap: temp file + rename, so it never reads half a line
proc send_cmd {line} {
    global livedir seq
    file mkdir $livedir
    # fixed width, so the ids sort in order (jimsh's format ignores zero padding)
    set id [clock milliseconds][string range 0000[expr {[incr seq] % 10000}] end-3 end]
    set f [open $livedir/.tmp$id w]
    $f puts $line
    $f close
    file rename $livedir/.tmp$id $livedir/cmd.$id
    log "cmd $id: $line"
    return $id
}

proc valid_k {k} {
    if {![regexp {^-?[0-9]+(\.[0-9]+)?$} $k]} { return 0 }
    set a [expr {abs($k)}]
    expr {$a >= 1 && $a <= 100000}
}

proc valid_plate {p} {
    if {![regexp {^[0-9]+(\.[0-9]+)?$} $p]} { return 0 }
    expr {$p >= 50 && $p <= 5000}
}

# vat temperatures: same range as libsgtap (sgheat.c)
proc valid_t {t max} {
    expr {[regexp {^[1-9][0-9]$} $t] && $t >= 20 && $t <= $max}
}

# dynamic wait: same ranges as libsgtap (sgwait.c)
proc valid_wait {g w m} {
    expr {$g >= 0.05 && $g <= 20 && $w >= 0.5 && $w <= 600 && $m >= 0.5}
}

# tilt profile: same ranges as libsgtap (sgtilt.c tp_valid)
proc valid_tilt {vals} {
    if {[llength $vals] != 13} { return 0 }
    set i 0
    foreach v $vals {
        if {![regexp {^(0|[1-9][0-9]{0,2})$} $v]} { return 0 }   ;# no leading 0 (octal in expr)
        if {$i == 0} {
            if {$v > 999} { return 0 }
        } elseif {$i in {5 6 11 12}} {
            if {$v % 2 || ($v != 0 && ($v < 10 || $v > 120))} { return 0 }
        } elseif {$v % 2 || $v < 10 || $v > 144} { return 0 }
        incr i
    }
    return 1
}

# slow layers: same set rules as libsgtap (sgtilt.c sl_valid)
proc valid_slowset {vals} {
    if {[llength $vals] != 6} { return 0 }
    set i 0
    foreach v $vals {
        if {![regexp {^(0|[1-9][0-9]{0,2})$} $v] || $v % 2} { return 0 }
        if {$i >= 4} {
            if {$v != 0 && ($v < 10 || $v > 120)} { return 0 }
        } elseif {$v < 10 || $v > 144} { return 0 }
        incr i
    }
    return 1
}

# layer list -> {layers ranges} or error "line N: ..." (sgtilt.c sl_parse)
proc slow_parse {text} {
    set rs {}
    set ln 0
    foreach line [split $text \n] {
        incr ln
        set i [string first # $line]
        if {$i >= 0} { set line [string range $line 0 $i-1] }
        foreach tok [split [string map {, " " \t " " \r " "} $line] " "] {
            if {$tok eq ""} continue
            if {[regexp {^([1-9][0-9]{0,5})(-([1-9][0-9]{0,5}))?$} $tok -> a - b]} {
                if {$b eq ""} { set b $a }
                if {$a <= 100000 && $b <= 100000 && $b >= $a} {
                    lappend rs [list $a $b]
                    continue
                }
            }
            return -code error "line $ln: '$tok' is not a layer or range"
        }
    }
    if {[llength $rs] > 512} { return -code error "more than 512 ranges" }
    set m {}
    foreach r [lsort -integer -index 0 $rs] {
        lassign $r a b
        if {[llength $m] && $a <= [lindex $m end 1] + 1} {
            if {$b > [lindex $m end 1]} { lset m end 1 $b }
        } else {
            lappend m [list $a $b]
        }
    }
    set nl 0
    foreach r $m { incr nl [expr {[lindex $r 1] - [lindex $r 0] + 1}] }
    list $nl [llength $m]
}

# print file name without extension: one path element, no control characters
proc valid_stem {n} {
    expr {$n ne "" && [string length $n] <= 150 && ![regexp {[/\\\x01-\x1f]} $n] &&
          [string index $n 0] ne "."}
}

# settings profile name (sgwait.c prof_name): letters, digits, space - _ . ; 1-32 characters, no space at either end, not starting with a dot;
# "Standard" is the unnamed snapshot (no name in the command)
proc valid_profile {n} {
    expr {[regexp {^[A-Za-z0-9_.-]([A-Za-z0-9 _.-]{0,30}[A-Za-z0-9_.-])?$} $n] && [string index $n 0] ne "." && [string tolower $n] ne "standard"}
}

# one backup of the saved machine settings file; keeps the newest 10
proc mach_backup {label} {
    global mfile mbakdir
    file mkdir $mbakdir
    regsub -all {[^A-Za-z0-9_-]} $label _ label
    set name [clock format [clock seconds] -format {%Y%m%d_%H%M%S}]_[string range $label 0 39].bin
    file copy -force $mfile $mbakdir/$name
    set all [lsort [glob -nocomplain -directory $mbakdir *.bin]]
    while {[llength $all] > 10} { file delete [lindex $all 0]; set all [lrange $all 1 end] }
    return $name
}

# touchscreen modal detection (/dev/fb0) and dismissal (/dev/input/event0)
proc fb_px {f yoff stride x y} {
    seek $f [expr {($yoff + $y) * $stride + $x * 4}]
    set b [read $f 4]
    if {[string bytelength $b] != 4} { return {-1 -1 -1} }
    return [list [unpack $b -uintle 16 8] [unpack $b -uintle 8 8] [unpack $b -uintle 0 8]]
}

proc fb_is_green {rgb} {
    lassign $rgb r g b
    expr {$g >= 145 && $r <= 110 && $b <= 75 && ($g - $r) >= 60}
}

proc fb_is_grey {rgb lo hi} {
    lassign $rgb r g b
    expr {$r >= $lo && $r <= $hi && abs($r - $g) <= 10 && abs($g - $b) <= 10}
}

proc fb_check_dual {f yoff stride hy by1 by2 bt1 bt2 bm} {
    foreach pt [list [list 100 $hy] [list 380 $hy]] {
        if {![fb_is_grey [fb_px $f $yoff $stride [lindex $pt 0] [lindex $pt 1]] 30 80]} { return 0 }
    }
    foreach pt [list [list 60 $bt1] [list 136 $bt1] [list 210 $bt1] [list 60 $bt2] [list 136 $bt2] [list 210 $bt2]] {
        if {![fb_is_green [fb_px $f $yoff $stride [lindex $pt 0] [lindex $pt 1]]]} { return 0 }
    }
    foreach pt [list [list 252 $bt1] [list 434 $bt1] [list 252 $bt2] [list 434 $bt2] [list 434 $bm]] {
        if {![fb_is_grey [fb_px $f $yoff $stride [lindex $pt 0] [lindex $pt 1]] 15 55]} { return 0 }
    }
    foreach pt [list [list 60 $by1] [list 420 $by1] [list 60 $by2] [list 420 $by2]] {
        if {![fb_is_grey [fb_px $f $yoff $stride [lindex $pt 0] [lindex $pt 1]] 15 60]} { return 0 }
    }
    foreach pt [list [list 12 $bm] [list 468 $bm]] {
        lassign [fb_px $f $yoff $stride [lindex $pt 0] [lindex $pt 1]] r g b
        if {$r < 0 || $r > 25 || $g > 25 || $b > 25} { return 0 }
    }
    return 1
}

# Returns:
#   "confirm"  — 1-button green Confirm modal (y=200..510, btn y=452..486)
#   "dual_pl"  — 2-button Power-Loss Recovery modal on Main screen (y=160..549, btns y=486..549: left green Continue, right dark Cancel)
#   "dual_std" — 2-button standard Window 9 modal (y=200..510, btns y=446..510: left green Confirm, right dark Cancel)
#   "dual"     — 2-button Printing Error modal on Print screen (y=200..590, btns y=527..590: left green Cancel printing, right dark Mandatory)
#   ""         — no modal visible
proc popup_state {} {
    set res ""
    catch {
        set yoff 0
        set stride 1920
        catch {
            set pf [open /sys/class/graphics/fb0/pan r]
            set parts [split [string trim [read $pf]] ,]
            close $pf
            if {[llength $parts] >= 2 && [string is integer -strict [lindex $parts 1]]} {
                set yoff [lindex $parts 1]
            }
        }
        catch {
            set sf [open /sys/class/graphics/fb0/stride r]
            set sv [string trim [read $sf]]
            close $sf
            if {[string is integer -strict $sv] && $sv > 0} { set stride $sv }
        }
        set f [open /dev/fb0 r]
        fconfigure $f -translation binary
        # 1) Single-button green Confirm modal (y=200..510)
        set ok 1
        foreach pt {{100 220} {380 220}} {
            if {![fb_is_grey [fb_px $f $yoff $stride [lindex $pt 0] [lindex $pt 1]] 30 80]} { set ok 0; break }
        }
        if {$ok} {
            foreach pt {{175 452} {240 452} {305 452} {175 486} {240 486} {305 486}} {
                if {![fb_is_green [fb_px $f $yoff $stride [lindex $pt 0] [lindex $pt 1]]]} { set ok 0; break }
            }
        }
        if {$ok} {
            foreach pt {{100 469} {380 469} {240 415}} {
                if {![fb_is_grey [fb_px $f $yoff $stride [lindex $pt 0] [lindex $pt 1]] 15 60]} { set ok 0; break }
            }
        }
        if {$ok} {
            set res "confirm"
        } elseif {[fb_check_dual $f $yoff $stride 180 220 475 492 543 518]} {
            set res "dual_pl"
        } elseif {[fb_check_dual $f $yoff $stride 220 260 436 452 503 478]} {
            set res "dual_std"
        } elseif {[fb_check_dual $f $yoff $stride 220 260 515 533 584 559]} {
            set res "dual"
        }
        close $f
    }
    return $res
}

proc popup_resume_info {} {
    set rfile ""
    set rlayer -1
    catch {
        set f [open /media/mmcblk0p1/ui_param_ref.bin r]
        fconfigure $f -translation binary
        set s [read $f 4096]
        close $f
        set i [string first "\{" $s]
        if {$i >= 0} { set s [string range $s $i end] }
        set j [string last "\}" $s]
        if {$j >= 0} { set s [string range $s 0 $j] }
        if {[regexp {"resume_print"[ \t]*:[ \t]*1[^0-9]} $s]} {
            if {[regexp {"resume_file_path"[ \t]*:[ \t]*"([^"]+)"} $s -> fp]} {
                set rfile [file tail $fp]
            }
            if {[regexp {"resume_layer"[ \t]*:[ \t]*([0-9]+)} $s -> ly]} {
                set rlayer $ly
            }
        }
    }
    return [list $rfile $rlayer]
}

proc ev_pkt {type code val} {
    set b ""
    pack b 0 -intle 32 0
    pack b 0 -intle 32 32
    pack b $type -intle 16 64
    pack b $code -intle 16 80
    pack b $val -intle 32 96
    return $b
}

proc popup_tap {x y} {
    set ev [open /dev/input/event0 w]
    fconfigure $ev -translation binary -buffering none
    set down ""
    append down [ev_pkt 3 57 0]
    append down [ev_pkt 3 53 $x]
    append down [ev_pkt 3 54 $y]
    append down [ev_pkt 3 0 $x]
    append down [ev_pkt 3 1 $y]
    append down [ev_pkt 1 330 1]
    append down [ev_pkt 0 0 0]
    puts -nonewline $ev $down
    after 260
    set up ""
    append up [ev_pkt 3 57 -1]
    append up [ev_pkt 1 330 0]
    append up [ev_pkt 0 0 0]
    puts -nonewline $ev $up
    close $ev
    after 350
}

# ---- DNS-rebinding protection: allow only IPv4 literals or configured hostnames in Host ----
proc valid_ipv4 {h} {
    if {![regexp {^(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})\.(0|[1-9][0-9]{0,2})$} $h -> a b c d]} {
        return 0
    }
    expr {$a <= 255 && $b <= 255 && $c <= 255 && $d <= 255}
}

proc valid_hostname_syntax {h} {
    if {$h eq "" || [string length $h] > 253} { return 0 }
    regexp {^[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?(\.[a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?)*$} $h
}

proc configured_hostnames {} {
    global allowed_hosts_file allowed_hosts_env hostname_override
    set out {localhost}
    set sh $hostname_override
    if {$sh eq ""} {
        foreach hf {/proc/sys/kernel/hostname /etc/hostname} {
            if {[file isfile $hf]} {
                set v ""
                catch {
                    set f [open $hf r]
                    set v [string trim [read $f]]
                    close $f
                }
                if {$v ne ""} { set sh $v; break }
            }
        }
    }
    set sh [string tolower [string trim $sh]]
    if {$sh ne "" && $sh ne "(none)" && [valid_hostname_syntax $sh]} {
        if {!($sh in $out)} { lappend out $sh }
        if {$sh ne "localhost" && [string first "." $sh] < 0 && !("$sh.local" in $out)} {
            lappend out "$sh.local"
        }
    }
    if {$allowed_hosts_env ne ""} {
        foreach tok [split [string map {, " " \t " " \r " " \n " "} $allowed_hosts_env] " "] {
            set tok [string tolower [string trim $tok]]
            if {$tok ne "" && [valid_hostname_syntax $tok] && !($tok in $out)} {
                lappend out $tok
            }
        }
    }
    if {[file isfile $allowed_hosts_file]} {
        catch {
            set f [open $allowed_hosts_file r]
            set data [read $f]
            close $f
            foreach line [split $data "\n"] {
                set ci [string first "#" $line]
                if {$ci == 0} continue
                if {$ci > 0} { set line [string range $line 0 $ci-1] }
                foreach tok [split [string map {, " " \t " " \r " "} $line] " "] {
                    set tok [string tolower [string trim $tok]]
                    if {$tok ne "" && [valid_hostname_syntax $tok] && !($tok in $out)} {
                        lappend out $tok
                    }
                }
            }
        }
    }
    return $out
}

proc parse_host_hdr {raw} {
    if {![regexp {^([^: ]+)(:([1-9][0-9]{0,4}))?$} $raw -> h - p]} { return "" }
    if {$p ne "" && $p > 65535} { return "" }
    set h [string tolower $h]
    if {![valid_ipv4 $h] && ![valid_hostname_syntax $h]} { return "" }
    return $h
}

proc valid_host {h} {
    if {$h eq ""} { return 0 }
    if {[valid_ipv4 $h]} { return 1 }
    if {![valid_hostname_syntax $h]} { return 0 }
    expr {$h in [configured_hostnames]}
}

proc valid_origin {origin host} {
    expr {$host ne "" && [valid_host $host] && [string tolower $origin] eq "http://$host:3030"}
}

proc handle {c method path query host body origin} {
    global moddir csvdir page page_rt page_ver mfile mbakdir mach_keys livedir stockscript cfwscript gaugescript cfwstage cfgstage cfgbakdir stock_ver sess sess_ttl req_tok
    if {$method eq "OPTIONS"} { return [reply $c 204 ""] }
    # every write needs a login, except login, first-time setup_password (only when locked), logout, clock, calskip, and gauge notice ack
    if {$method eq "POST" && [lsearch {/api/login /api/setup_password /api/logout /api/clock /api/calskip /api/gauge/notice/ack} $path] < 0 && ![sess_left 1]} {
        return [err $c 401 "login required"]
    }
    # sensitive GET downloads also require a valid login session
    if {$method eq "GET" && [lsearch {/api/config/backup /api/diag /api/pfile /api/stm32_bl.bin} $path] >= 0 && ![sess_left 1]} {
        return [err $c 401 "login required"]
    }
    switch -- "$method $path" {
        "GET /api/session" {
            set left [sess_left 0]
            set locked [shadow_is_locked]
            reply $c 200 "{\"in\":[expr {$left > 0 ? "true" : "false"}],\"left\":$left,\"ttl\":$sess_ttl,\"setup\":[expr {$locked ? "true" : "false"}]}"
        }
        "POST /api/setup_password" {
            if {![valid_origin $origin $host]} { return [err $c 403 "open the printer dashboard to set the password"] }
            if {![shadow_is_locked]} { return [err $c 403 "password is already set"] }
            set nw [string trimright $body "\r\n"]
            if {[string length $nw] < 4 || [string length $nw] > 64 || [string first "\n" $nw] >= 0 || [string first "\r" $nw] >= 0} {
                return [err $c 400 "choose a password with 4 to 64 characters"]
            }
            set m [pw_set $nw]
            if {$m ne ""} { log "initial password setup failed: $m"; return [err $c 400 $m] }
            set tok [sess_new]
            if {$tok eq ""} { return [err $c 500 "password saved, but could not create session"] }
            log "initial password configured"
            reply $c 200 "{\"ok\":true,\"token\":\"$tok\",\"ttl\":$sess_ttl}"
        }
        "POST /api/login" {
            if {![valid_origin $origin $host]} { return [err $c 403 "open the printer dashboard to log in"] }
            if {[shadow_is_locked]} { return [err $c 403 "first-time password setup required"] }
            set m [auth_check [string trimright $body "\r\n"]]
            if {$m ne ""} { return [err $c 403 $m] }
            set tok [sess_new]
            if {$tok eq ""} { return [err $c 500 "could not make a login token"] }
            log "login"
            reply $c 200 "{\"ok\":true,\"token\":\"$tok\",\"ttl\":$sess_ttl}"
        }
        "POST /api/logout" {
            if {$req_tok ne ""} { catch {dict unset sess $req_tok} }
            reply $c 200 {{"ok":true}}
        }
        "POST /api/logout_all" {
            set sess {}
            log "all logins ended"
            reply $c 200 {{"ok":true}}
        }
        "GET /" - "GET /index.html" {
            ensure_www 0
            set loc "http://$host:3030$page"
            if {$page eq $page_rt && $page_ver ne ""} { set loc "http://$host:3030$page?v=$page_ver" }
            reply $c 302 "" text/plain [list Location $loc]
        }
        "GET /api/ping" {
            ensure_www 0
            set rb ""
            if {[file isfile /tmp/cfw_need_reboot]} {
                catch {
                    set rf [open /tmp/cfw_need_reboot r]
                    set rb [string trim [$rf read]]
                    $rf close
                }
                if {$rb eq ""} { set rb "new CFW" }
            }
            set locked [shadow_is_locked]
            reply $c 200 "{\"ok\":true,\"www\":\"[json_esc $page_ver]\",\"reboot\":\"[json_esc $rb]\",\"setup\":[expr {$locked ? "true" : "false"}]}"
        }
        "GET /api/popup" {
            set kind [popup_state]
            set extra ""
            if {$kind eq "dual_pl" || $kind eq "dual_std"} {
                lassign [popup_resume_info] rf rl
                if {$rf ne ""} {
                    set extra ",\"resume_file\":\"[json_esc $rf]\",\"resume_layer\":$rl"
                }
            }
            reply $c 200 "{\"ok\":true,\"open\":[expr {$kind ne "" ? "true" : "false"}],\"kind\":\"$kind\"$extra}"
        }
        "POST /api/popup/dismiss" {
            set kind [popup_state]
            if {$kind eq ""} {
                return [reply $c 200 {{"ok":true,"open":false,"kind":"","already":true}}]
            }
            set act [string trim $body]
            if {$kind eq "confirm"} {
                if {$act ne "" && $act ne "confirm"} {
                    return [err $c 400 "unexpected action for confirm dialog"]
                }
                set tx 240; set ty 331
            } elseif {$kind eq "dual"} {
                if {$act eq "cancel"} {
                    set tx 135; set ty 241
                } elseif {$act eq "continue"} {
                    set tx 344; set ty 241
                } else {
                    return [err $c 400 "specify cancel or continue"]
                }
            } elseif {$kind eq "dual_pl"} {
                if {$act eq "confirm"} {
                    set tx 135; set ty 282
                } elseif {$act eq "cancel"} {
                    set tx 344; set ty 282
                } else {
                    return [err $c 400 "specify confirm or cancel"]
                }
            } elseif {$kind eq "dual_std"} {
                if {$act eq "confirm"} {
                    set tx 135; set ty 322
                } elseif {$act eq "cancel"} {
                    set tx 344; set ty 322
                } else {
                    return [err $c 400 "specify confirm or cancel"]
                }
            } else {
                return [err $c 400 "unknown popup kind"]
            }
            if {[catch {popup_tap $tx $ty} e]} {
                log "popup dismiss ($kind/$act) failed: $e"
                return [err $c 500 "could not send touch event"]
            }
            set still [popup_state]
            set extra ""
            if {$still eq "dual_pl" || $still eq "dual_std"} {
                lassign [popup_resume_info] rf rl
                if {$rf ne ""} {
                    set extra ",\"resume_file\":\"[json_esc $rf]\",\"resume_layer\":$rl"
                }
            }
            log "popup dismiss ($kind/$act): still=$still"
            reply $c 200 "{\"ok\":true,\"open\":[expr {$still ne "" ? "true" : "false"}],\"kind\":\"$still\"$extra}"
        }
        "GET /api/stm32_bl.bin" {
            set blf "/media/mmcblk0p2/sglog/stm32_bl.bin"
            if {![file isfile $blf] || [file size $blf] != 16384} {
                return [err $c 404 "stm32_bl.bin not dumped yet"]
            }
            set sz [file size $blf]
            if {[catch {set fh [open $blf r]}]} {
                return [err $c 500 "cannot open stm32_bl.bin"]
            }
            $c puts -nonewline "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Disposition: attachment; filename=\"stm32_bl.bin\"\r\nContent-Length: $sz\r\n[cors_hdrs]Access-Control-Expose-Headers: Content-Disposition\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n"
            $fh copyto $c
            $fh close
        }
        "GET /api/diag" {
            set arch "/tmp/sgdiag.tar.gz"
            set stage "/tmp/sgdiag_stage"
            catch {exec /bin/sh -c {rm -rf /tmp/sgdiag_stage /tmp/sgdiag.tar.gz /tmp/sgdiag_sysinfo.txt}}
            set shcmd {
                stage="/tmp/sgdiag_stage"
                ids="/tmp/sgdiag_ids"
                rm -rf "$stage" "$ids"
                mkdir -p "$stage/tmp"
                # Collect literal MainboardIDs from app logs so even unlabeled/bare occurrences are masked
                for f in /media/mmcblk0p2/log1 /media/mmcblk0p2/log2; do
                    [ -f "$f" ] || continue
                    sed -n -E \
                        -e 's/.*"MainboardID"[[:space:]]*:[[:space:]]*"([^"]{8,})".*/\1/p' \
                        -e 's/.*\\"MainboardID\\"[[:space:]]*:[[:space:]]*\\"([^\\"]{8,})\\".*/\1/p' \
                        -e 's/.*sdcp\/(status|request|response|notice|attributes|error)\/([A-Za-z0-9_-]{8,}).*/\2/p' \
                        "$f" 2>/dev/null
                done | sort -u > "$ids"
                redact_sed() {
                    # Credential records can contain unquoted spaces, escaped JSON or repeated values.
                    # Mask the whole record when it matches one of these log formats.
                    sed -E \
                        -e 's/.*(^|[^[:alnum:]_])append[[:space:]]+(ssid|psk)([^[:alnum:]_]|$).*/<REDACTED: Wi-Fi configuration>/I' \
                        -e 's/(wlan connected[[:space:]]+bssid[[:space:]]+[^[:space:]]+[[:space:]]+ssid[[:space:]]+).*/\1<REDACTED>/I' \
                        -e 's/(dev_rtm_id[[:space:]]*[:=][[:space:]]*).*/\1<REDACTED>/I' \
                        -e 's/(rtm_userid_send[[:space:]]+changed[[:space:]]*:[[:space:]]*).*/\1<REDACTED>/I' \
                        -e 's/(user_id\[)[^]]*(\])/\1<REDACTED>\2/Ig' \
                        -e 's/.*agora.*/<REDACTED: Agora record>/I' \
                        -e 's/.*(^|[^[:alnum:]_])((cloud[ _-]?)?(user[ _-]?id([ _-]?num)?|uid)|(rtm|rtc|cloud)[ _-]?token|license)(\\*["'\''])?([[:space:]]*[:=]|[[:space:]]+).*/<REDACTED: cloud credentials or user ID>/I' \
                        -e 's/([0-9a-fA-F]{2}:){5}[0-9a-fA-F]{2}/XX:XX:XX:XX:XX:XX/g' \
                        -e 's/([0-9a-fA-F]{2}-){5}[0-9a-fA-F]{2}/XX-XX-XX-XX-XX-XX/g' \
                        -e 's/127\.0\.0\.1/__SG_LOOPBACK__/g' \
                        -e 's/0\.0\.0\.0/__SG_ZEROIP__/g' \
                        -e 's/(^|[^0-9A-Za-z.])([0-9]{1,3}\.){3}[0-9]{1,3}/\1<IP>/g' \
                        -e 's/__SG_LOOPBACK__/127.0.0.1/g' \
                        -e 's/__SG_ZEROIP__/0.0.0.0/g' \
                        -e 's/[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}/<UUID>/g' \
                        -e 's/[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}/<EMAIL>/g' \
                        -e 's/(^|[^A-Za-z0-9_])peer-[A-Za-z0-9_-]{3,}/\1peer-<REDACTED>/g' \
                        -e 's/((sdcp|elegoo|chitu)\/(status|request|response|notice|attributes|error|cmd|ack|data)\/)[A-Za-z0-9_-]+/\1<MAINBOARD_ID>/g' \
                        -e 's/(https?:\/\/[^[:space:]"'\''\\?]+)\?[^[:space:]"'\''\\<>]+/\1?<REDACTED>/g' \
                        -e 's/("([Ss][Ss][Ii][Dd]|[Bb][Ss][Ss][Ii][Dd]|[Ee][Ss][Ss][Ii][Dd]|[Ww][Ii][Ff][Ii]_[Ss][Ss][Ii][Dd]|[Ww][Ii][Ff][Ii]_[Nn][Aa][Mm][Ee]|[Aa][Pp]_[Ss][Ss][Ii][Dd]|[Pp][Ss][Kk]|[Pp][Aa][Ss][Ss][Ww][Oo][Rr][Dd]|[Pp][Aa][Ss][Ss][Ww][Dd]|[Pp][Ww][Dd]|[Pp][Aa][Ss][Ss][Pp][Hh][Rr][Aa][Ss][Ee]|[Ww][Ii][Ff][Ii]_[Pp][Ww][Dd]|[Ww][Ii][Ff][Ii]_[Pp][Aa][Ss][Ss]|[Ss][Ee][Cc][Rr][Ee][Tt]|[Tt][Oo][Kk][Ee][Nn]|[Aa][Cc][Cc][Ee][Ss][Ss]_[Tt][Oo][Kk][Ee][Nn]|[Rr][Ee][Ff][Rr][Ee][Ss][Hh]_[Tt][Oo][Kk][Ee][Nn]|[Aa][Uu][Tt][Hh]_[Tt][Oo][Kk][Ee][Nn]|[Rr][Tt][Mm]_?[Tt][Oo][Kk][Ee][Nn]|[Rr][Tt][Cc]_?[Tt][Oo][Kk][Ee][Nn]|[Oo][Ss][Ss]_?[Tt][Oo][Kk][Ee][Nn]|[Ss][Ee][Cc][Uu][Rr][Ii][Tt][Yy]_?[Tt][Oo][Kk][Ee][Nn]|[Aa][Pp][Ii]_?[Kk][Ee][Yy]|[Aa][Pp][Pp]_?[Kk][Ee][Yy]|[Aa][Pp][Pp]_?[Ii][Dd]|[Aa][Gg][Oo][Rr][Aa]_?[Aa][Pp][Pp]_?[Ii][Dd]|[Aa][Cc][Cc][Ee][Ss][Ss]_?[Kk][Ee][Yy]_?[Ii][Dd]|[Aa][Cc][Cc][Ee][Ss][Ss]_?[Kk][Ee][Yy]_?[Ss][Ee][Cc][Rr][Ee][Tt]|[Ll][Ii][Cc][Ee][Nn][Ss][Ee]|[Aa][Pp][Pp]_?[Ll][Ii][Cc][Ee][Nn][Ss][Ee]|[Aa][Gg][Oo][Rr][Aa]_?[Ll][Ii][Cc][Ee][Nn][Ss][Ee]|[Cc][Ee][Rr][Tt][Ii][Ff][Ii][Cc][Aa][Tt][Ee]|[Aa][Pp][Pp]_?[Cc][Ee][Rr][Tt][Ii][Ff][Ii][Cc][Aa][Tt][Ee]|[Ss][Ii][Gg]_?[Ee][Nn][Cc][Rr][Yy][Pp][Tt]_?[Dd][Aa][Tt][Aa]|[Ee][Nn][Cc][Rr][Yy][Pp][Tt]_?[Dd][Aa][Tt][Aa]|[Ss][Ii][Gg][Nn][Aa][Tt][Uu][Rr][Ee]|[Ss][Ii][Gg][Nn]|[Cc][Hh][Aa][Nn][Nn][Ee][Ll]|[Cc][Hh][Aa][Nn][Nn][Ee][Ll]_?[Nn][Aa][Mm][Ee]|[Mm][Aa][Ii][Nn][Bb][Oo][Aa][Rr][Dd]_?[Ii][Dd]|[Mm][Aa][Ii][Nn][Bb][Oo][Aa][Rr][Dd]_?[Ii][Pp]|[Bb][Oo][Aa][Rr][Dd]_?[Ii][Dd]|[Mm][Aa][Cc][Hh][Ii][Nn][Ee]_?[Nn][Aa][Mm][Ee]|[Mm][Aa][Cc][Hh][Ii][Nn][Ee]_?[Ii][Dd]|[Dd][Ee][Vv][Ii][Cc][Ee]_?[Ii][Dd]|[Dd][Ee][Vv]_?[Ii][Dd]|[Cc][Ll][Ii][Ee][Nn][Tt]_?[Ii][Dd]|[Ss][Ee][Rr][Ii][Aa][Ll]_?[Nn][Uu][Mm][Bb][Ee][Rr]|[Ss][Ee][Rr][Ii][Aa][Ll]|[Ss][Nn]|[Uu][Uu][Ii][Dd]|[Rr][Ee][Qq][Uu][Ee][Ss][Tt]_?[Ii][Dd]|[Rr][Ee][Qq]_?[Ii][Dd]|[Tt][Rr][Aa][Cc][Ee]_?[Ii][Dd]|[Tt][Aa][Ss][Kk]_?[Ii][Dd]|[Jj][Oo][Bb]_?[Ii][Dd]|[Ss][Ee][Ss][Ss][Ii][Oo][Nn]_?[Ii][Dd]|[Oo][Rr][Dd][Ee][Rr]_?[Ii][Dd]|[Uu][Ss][Ee][Rr]_?[Ii][Dd]_?[Nn][Uu][Mm]|[Uu][Ss][Ee][Rr]_?[Ii][Dd]|[Uu][Ii][Dd]|[Aa][Cc][Cc][Oo][Uu][Nn][Tt]|[Ee][Mm][Aa][Ii][Ll])"[[:space:]]*:[[:space:]]*)"[^"]*"/\1"<REDACTED>"/g' \
                        -e 's/(\\"([Ss][Ss][Ii][Dd]|[Bb][Ss][Ss][Ii][Dd]|[Ee][Ss][Ss][Ii][Dd]|[Pp][Ss][Kk]|[Pp][Aa][Ss][Ss][Ww][Oo][Rr][Dd]|[Pp][Aa][Ss][Ss][Ww][Dd]|[Pp][Ww][Dd]|[Ss][Ee][Cc][Rr][Ee][Tt]|[Tt][Oo][Kk][Ee][Nn]|[Aa][Cc][Cc][Ee][Ss][Ss]_[Tt][Oo][Kk][Ee][Nn]|[Rr][Tt][Mm]_?[Tt][Oo][Kk][Ee][Nn]|[Rr][Tt][Cc]_?[Tt][Oo][Kk][Ee][Nn]|[Aa][Pp][Ii]_?[Kk][Ee][Yy]|[Aa][Pp][Pp]_?[Ii][Dd]|[Ll][Ii][Cc][Ee][Nn][Ss][Ee]|[Ss][Ii][Gg]_?[Ee][Nn][Cc][Rr][Yy][Pp][Tt]_?[Dd][Aa][Tt][Aa]|[Ss][Ii][Gg][Nn][Aa][Tt][Uu][Rr][Ee]|[Cc][Hh][Aa][Nn][Nn][Ee][Ll]_?[Nn][Aa][Mm][Ee]|[Mm][Aa][Ii][Nn][Bb][Oo][Aa][Rr][Dd]_?[Ii][Dd]|[Mm][Aa][Ii][Nn][Bb][Oo][Aa][Rr][Dd]_?[Ii][Pp]|[Mm][Aa][Cc][Hh][Ii][Nn][Ee]_?[Nn][Aa][Mm][Ee]|[Dd][Ee][Vv][Ii][Cc][Ee]_?[Ii][Dd]|[Ss][Ee][Rr][Ii][Aa][Ll]_?[Nn][Uu][Mm][Bb][Ee][Rr]|[Ss][Ee][Rr][Ii][Aa][Ll]|[Ss][Nn]|[Uu][Uu][Ii][Dd]|[Rr][Ee][Qq][Uu][Ee][Ss][Tt]_?[Ii][Dd]|[Tt][Rr][Aa][Cc][Ee]_?[Ii][Dd]|[Tt][Aa][Ss][Kk]_?[Ii][Dd]|[Jj][Oo][Bb]_?[Ii][Dd]|[Uu][Ss][Ee][Rr]_?[Ii][Dd]_?[Nn][Uu][Mm]|[Uu][Ss][Ee][Rr]_?[Ii][Dd]|[Uu][Ii][Dd])\\"[[:space:]]*:[[:space:]]*)\\"[^\\"]*\\"/\1\\"<REDACTED>\\"/g' \
                        -e 's/("([Uu][Ss][Ee][Rr]_?[Ii][Dd]_?[Nn][Uu][Mm]|[Uu][Ss][Ee][Rr]_?[Ii][Dd]|[Uu][Ii][Dd]|[Aa][Cc][Cc][Oo][Uu][Nn][Tt]_?[Ii][Dd]|[Dd][Ee][Vv][Ii][Cc][Ee]_?[Ii][Dd]|[Mm][Aa][Cc][Hh][Ii][Nn][Ee]_?[Ii][Dd]|[Tt][Aa][Ss][Kk]_?[Ii][Dd]|[Jj][Oo][Bb]_?[Ii][Dd]|[Tt][Rr][Aa][Cc][Ee]_?[Ii][Dd]|[Rr][Ee][Qq][Uu][Ee][Ss][Tt]_?[Ii][Dd])"[[:space:]]*:[[:space:]]*)[0-9]+/\10/g' \
                        -e 's/(\\"([Uu][Ss][Ee][Rr]_?[Ii][Dd]_?[Nn][Uu][Mm]|[Uu][Ss][Ee][Rr]_?[Ii][Dd]|[Uu][Ii][Dd]|[Dd][Ee][Vv][Ii][Cc][Ee]_?[Ii][Dd]|[Tt][Aa][Ss][Kk]_?[Ii][Dd]|[Jj][Oo][Bb]_?[Ii][Dd]|[Tt][Rr][Aa][Cc][Ee]_?[Ii][Dd]|[Rr][Ee][Qq][Uu][Ee][Ss][Tt]_?[Ii][Dd])\\"[[:space:]]*:[[:space:]]*)[0-9]+/\10/g' \
                        -e 's/(set_network[[:space:]]+[0-9]+[[:space:]]+([Ss][Ss][Ii][Dd]|[Pp][Ss][Kk]|[Pp][Aa][Ss][Ss][Ww][Oo][Rr][Dd]|[Ii][Dd][Ee][Nn][Tt][Ii][Tt][Yy])[[:space:]]+).*/\1<REDACTED>/g' \
                        -e 's/(^|[^A-Za-z0-9_])([Aa][Uu][Tt][Hh][Oo][Rr][Ii][Zz][Aa][Tt][Ii][Oo][Nn][[:space:]]*:[[:space:]]*)([Bb][Ee][Aa][Rr][Ee][Rr]|[Bb][Aa][Ss][Ii][Cc]|[Tt][Oo][Kk][Ee][Nn])[[:space:]]+[^[:space:],;{}'\''"]+/\1\2\3 <REDACTED>/g' \
                        -e 's/(^|[^A-Za-z0-9_])(([Ss][Ss][Ii][Dd]|[Bb][Ss][Ss][Ii][Dd]|[Ee][Ss][Ss][Ii][Dd]|[Ww][Ii][Ff][Ii]_[Ss][Ss][Ii][Dd]|[Ww][Ii][Ff][Ii]_[Nn][Aa][Mm][Ee]|[Pp][Ss][Kk]|[Pp][Aa][Ss][Ss][Ww][Oo][Rr][Dd]|[Pp][Aa][Ss][Ss][Ww][Dd]|[Pp][Ww][Dd]|[Pp][Aa][Ss][Ss][Pp][Hh][Rr][Aa][Ss][Ee]|[Ww][Ii][Ff][Ii]_[Pp][Ww][Dd]|[Ss][Ee][Cc][Rr][Ee][Tt]|[Tt][Oo][Kk][Ee][Nn]|[Aa][Cc][Cc][Ee][Ss][Ss]_[Tt][Oo][Kk][Ee][Nn]|[Rr][Tt][Mm]_?[Tt][Oo][Kk][Ee][Nn]|[Rr][Tt][Cc]_?[Tt][Oo][Kk][Ee][Nn]|[Oo][Ss][Ss]_?[Tt][Oo][Kk][Ee][Nn]|[Ss][Ee][Cc][Uu][Rr][Ii][Tt][Yy]_?[Tt][Oo][Kk][Ee][Nn]|[Aa][Pp][Ii]_?[Kk][Ee][Yy]|[Aa][Pp][Pp]_?[Ii][Dd]|[Aa][Gg][Oo][Rr][Aa]_?[Aa][Pp][Pp]_?[Ii][Dd]|[Ll][Ii][Cc][Ee][Nn][Ss][Ee]|[Aa][Pp][Pp]_?[Ll][Ii][Cc][Ee][Nn][Ss][Ee]|[Cc][Ee][Rr][Tt][Ii][Ff][Ii][Cc][Aa][Tt][Ee]|[Ss][Ii][Gg]_?[Ee][Nn][Cc][Rr][Yy][Pp][Tt]_?[Dd][Aa][Tt][Aa]|[Ee][Nn][Cc][Rr][Yy][Pp][Tt]_?[Dd][Aa][Tt][Aa]|[Ss][Ii][Gg][Nn][Aa][Tt][Uu][Rr][Ee]|[Cc][Hh][Aa][Nn][Nn][Ee][Ll]_?[Nn][Aa][Mm][Ee]|[Mm][Aa][Ii][Nn][Bb][Oo][Aa][Rr][Dd]_?[Ii][Dd]|[Mm][Aa][Ii][Nn][Bb][Oo][Aa][Rr][Dd]_?[Ii][Pp]|[Bb][Oo][Aa][Rr][Dd]_?[Ii][Dd]|[Mm][Aa][Cc][Hh][Ii][Nn][Ee]_?[Nn][Aa][Mm][Ee]|[Mm][Aa][Cc][Hh][Ii][Nn][Ee]_?[Ii][Dd]|[Dd][Ee][Vv][Ii][Cc][Ee]_?[Ii][Dd]|[Cc][Ll][Ii][Ee][Nn][Tt]_?[Ii][Dd]|[Ss][Ee][Rr][Ii][Aa][Ll]_?[Nn][Uu][Mm][Bb][Ee][Rr]|[Rr][Ee][Qq][Uu][Ee][Ss][Tt]_?[Ii][Dd]|[Rr][Ee][Qq]_?[Ii][Dd]|[Tt][Rr][Aa][Cc][Ee]_?[Ii][Dd]|[Tt][Aa][Ss][Kk]_?[Ii][Dd]|[Jj][Oo][Bb]_?[Ii][Dd]|[Ss][Ee][Ss][Ss][Ii][Oo][Nn]_?[Ii][Dd]|[Uu][Ss][Ee][Rr]_?[Ii][Dd]_?[Nn][Uu][Mm]|[Uu][Ss][Ee][Rr]_?[Ii][Dd]|[Uu][Ii][Dd]|[Uu][Uu][Ii][Dd]|[Aa][Uu][Tt][Hh][Oo][Rr][Ii][Zz][Aa][Tt][Ii][Oo][Nn]|[Xx]-[Ss][Gg]-[Tt][Oo][Kk][Ee][Nn])[[:space:]]*[=:][[:space:]]*)("[^"]*"|'\''[^'\'']*'\''|[^[:space:],;{}'\''"]*)/\1\2<REDACTED>/g' \
                        -e 's/(^|[^A-Za-z0-9_])([Ss][Nn][=:][[:space:]]*)[A-Za-z0-9_-]{4,}/\1\2<REDACTED>/g'
                }
                redact() {
                    if [ -s "$ids" ]; then
                        redact_sed | awk -v idf="$ids" '
                            BEGIN { n=0; while ((getline k < idf) > 0) if (length(k) >= 8) { n++; a[n]=k } close(idf) }
                            {
                                s = $0
                                for (i = 1; i <= n; i++) {
                                    k = a[i]; kl = length(k)
                                    while ((p = index(s, k)) > 0)
                                        s = substr(s, 1, p - 1) "<MAINBOARD_ID>" substr(s, p + kl)
                                }
                                print s
                            }'
                    else
                        redact_sed
                    fi
                }
                stage_redact() {
                    [ -f "$1" ] || return 0
                    rel="${1#/}"
                    mkdir -p "$stage/$(dirname "$rel")"
                    redact < "$1" > "$stage/$rel"
                }
                stage_copy() {
                    [ -f "$1" ] || return 0
                    rel="${1#/}"
                    mkdir -p "$stage/$(dirname "$rel")"
                    cp "$1" "$stage/$rel"
                }
                {
                    echo "=== CFW ==="
                    echo "VERSION=$(cat /customer/mod/VERSION 2>/dev/null)"
                    echo "BUILD=$(cat /customer/mod/BUILD 2>/dev/null)"
                    echo "TARGET=$(cat /customer/mod/TARGET 2>/dev/null)"
                    echo "DATE=$(date -u '+%Y-%m-%d %H:%M:%S UTC' 2>/dev/null)"
                    echo "UPTIME=$(uptime 2>/dev/null)"
                    echo "UNAME=$(uname -a 2>/dev/null)"
                    echo ""; echo "=== MEMORY ==="; free 2>/dev/null
                    echo ""; echo "=== STORAGE ==="; df -h 2>/dev/null
                    echo ""; echo "=== PROCESSES ==="; ps 2>/dev/null
                    echo ""; echo "=== DIRS ==="
                    ls -la /media/mmcblk0p1 /media/mmcblk0p1/mg /media/mmcblk0p2 /media/mmcblk0p2/sglog /customer/mod 2>/dev/null
                    echo ""; echo "=== DMESG (tail 250) ==="; dmesg 2>/dev/null | tail -n 250
                } | redact > "$stage/tmp/sgdiag_sysinfo.txt"
                for p in /tmp/sgweb/live.json /tmp/mod_hook.log /tmp/sgwebd.log /tmp/sgcam.log /tmp/sgtl.log \
                         /media/mmcblk0p2/log1 /media/mmcblk0p2/log2 \
                         /media/mmcblk0p2/sglog/machguard.log /media/mmcblk0p2/sglog/MACHRESET \
                         /media/mmcblk0p1/mg/boot.log; do
                    stage_redact "$p"
                done
                for p in /media/mmcblk0p2/sglog/peel_log.csv /media/mmcblk0p2/sglog/peel_log_prev.csv \
                         /media/mmcblk0p2/sglog/LEVELS.csv \
                         /media/mmcblk0p2/sglog/WAIT /media/mmcblk0p2/sglog/WAITEARLY /media/mmcblk0p2/sglog/WAITOV \
                         /media/mmcblk0p2/sglog/WAIT2 /media/mmcblk0p2/sglog/K /media/mmcblk0p2/sglog/PLATE \
                         /media/mmcblk0p2/sglog/DYNLIFT /media/mmcblk0p2/sglog/SMARTPEEL /media/mmcblk0p2/sglog/TILTANGLE /media/mmcblk0p2/sglog/TILT \
                         /media/mmcblk0p2/sglog/TILT2 /media/mmcblk0p2/sglog/FAN /media/mmcblk0p2/sglog/UISLEEP \
                         /media/mmcblk0p2/sglog/RESIN /media/mmcblk0p2/sglog/SETTINGS /media/mmcblk0p2/sglog/QUIETTILT \
                         /media/mmcblk0p2/sglog/AUTOTARE_OFF /media/mmcblk0p2/sglog/ZLIFT /media/mmcblk0p2/sglog/GPOLL /media/mmcblk0p2/sglog/VATGUARD \
                         /media/mmcblk0p2/sglog/TILTAUTO /media/mmcblk0p2/sglog/MANUAL_ADV /media/mmcblk0p2/sglog/TILTCUSTOM /media/mmcblk0p2/sglog/TILTOFF \
                         /media/mmcblk0p2/sglog/SLOWTILT /media/mmcblk0p2/sglog/SLOWOFF /media/mmcblk0p2/sglog/GSYNC \
                         /media/mmcblk0p2/sglog/CPL /media/mmcblk0p2/sglog/ZCTRL /media/mmcblk0p2/sglog/EFC \
                         /media/mmcblk0p2/sglog/AW /media/mmcblk0p2/sglog/MX /media/mmcblk0p2/sglog/HEATBOOST /media/mmcblk0p2/sglog/DRYRUN; do
                    stage_copy "$p"
                done
                for p in /media/mmcblk0p2/sglog/resins/*.txt /media/mmcblk0p2/sglog/profiles/*.txt; do
                    [ -f "$p" ] && stage_copy "$p"
                done
                IFS='
'
                for p in $(ls -1t /media/mmcblk0p2/sglog/[0-9]*_*.csv /media/mmcblk0p2/sglog/[0-9]*_*.csv.gz /media/mmcblk0p2/sglog/boot[0-9]*_*.csv /media/mmcblk0p2/sglog/boot[0-9]*_*.csv.gz 2>/dev/null | grep -Ev '\.peel\.csv(\.gz)?$' | head -n 5); do
                    stage_copy "$p"
                    base="${p%.gz}"; base="${base%.csv}"
                    stage_copy "${base}.txt"
                    stage_copy "${base}.peel.csv"
                    stage_copy "${base}.peel.csv.gz"
                done
                unset IFS
                (cd "$stage" && tar cf - .) 2>/dev/null | gzip -c > /tmp/sgdiag.tar.gz
                rm -rf "$stage" "$ids"
            }
            if {[catch {exec /bin/sh -c $shcmd} err]} {
                catch {exec /bin/sh -c {rm -rf /tmp/sgdiag_stage /tmp/sgdiag_ids /tmp/sgdiag.tar.gz}}
                return [err $c 500 "diag pack failed"]
            }
            if {![file isfile $arch] || [file size $arch] <= 20} {
                catch {file delete $arch}
                return [err $c 500 "empty diag archive"]
            }
            set tgt "cfw"
            catch {
                set tf [open /customer/mod/TARGET r]
                set td [$tf read]
                $tf close
                if {[regexp {TARGET_ID=([A-Za-z0-9_]+)} $td -> tid]} { set tgt $tid }
            }
            set ts [clock format [clock seconds] -format {%Y%m%d_%H%M%S}]
            set fname "cfw_diag_${tgt}_${ts}.tar.gz"
            set sz [file size $arch]
            if {[catch {set fh [open $arch r]}]} {
                catch {file delete $arch}
                return [err $c 500 "cannot open diag archive"]
            }
            $c puts -nonewline "HTTP/1.1 200 OK\r\nContent-Type: application/gzip\r\nContent-Disposition: attachment; filename=\"$fname\"\r\nContent-Length: $sz\r\n[cors_hdrs]Access-Control-Expose-Headers: Content-Disposition\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n"
            while {![eof $fh]} {
                set ch [$fh read 65536]
                if {[string length $ch] > 0} { $c puts -nonewline $ch }
            }
            $fh close
            catch {file delete $arch}
        }
        "GET /api/lumen/sizes" {
            set out "\{"
            set first 1
            set dirs [list /media/mmcblk0p3]
            catch {
                foreach d [glob -nocomplain /media/sd*] {
                    if {[file isdirectory $d]} { lappend dirs $d }
                }
            }
            foreach dir $dirs {
                if {![file isdirectory $dir]} { continue }
                catch {
                    foreach lf [glob -nocomplain "$dir/*.lumen"] {
                        if {![file isfile $lf]} { continue }
                        set sz [file size $lf]
                        if {!$first} { append out "," }
                        set first 0
                        append out "\"[json_esc $lf]\":$sz"
                    }
                }
            }
            append out "\}"
            reply $c 200 $out
        }
        "GET /api/file_meta" {
            set out "\{"
            set first 1
            set dirs [list /media/mmcblk0p3]
            catch {
                foreach d [glob -nocomplain /media/sd*] {
                    if {[file isdirectory $d]} { lappend dirs $d }
                }
            }
            foreach dir $dirs {
                if {![file isdirectory $dir]} { continue }
                foreach ext {goo ctb lumen} {
                    catch {
                        foreach fp [glob -nocomplain "$dir/*.$ext"] {
                            if {![file isfile $fp]} { continue }
                            if {[regexp -nocase {\.lumen\.goo$} $fp]} { continue }
                            set um [file_lh_um $fp]
                            if {$um > 0} {
                                if {!$first} { append out "," }
                                set first 0
                                append out "\"[json_esc $fp]\":$um"
                            }
                        }
                    }
                }
            }
            append out "\}"
            reply $c 200 $out
        }
        "GET /api/lumen/inspect" {
            if {![file executable /customer/mod/sglumen]} { return [err $c 501 "sglumen not installed"] }
            if {![regexp {(^|&)path=([^&]+)(&|$)} $query -> - raw]} { return [err $c 400 "missing path"] }
            set fp [lumen_resolve_path [url_dec $raw]]
            if {$fp eq ""} { return [err $c 400 "bad lumen path"] }
            if {![file isfile $fp]} { return [err $c 404 "file not found"] }
            if {[catch {exec /customer/mod/sglumen inspect $fp} out]} {
                reply $c 400 "{\"ok\":false,\"err\":\"[json_esc $out]\"}"
            } else {
                reply $c 200 $out
            }
        }
        "GET /api/lumen/prev" {
            if {![file executable /customer/mod/sglumen]} { return [err $c 501 "sglumen not installed"] }
            if {![regexp {(^|&)path=([^&]+)(&|$)} $query -> - raw]} { return [err $c 400 "missing path"] }
            set fp [lumen_resolve_path [url_dec $raw]]
            if {$fp eq ""} { return [err $c 400 "bad lumen path"] }
            if {![file isfile $fp]} { return [err $c 404 "file not found"] }
            set tmp /tmp/sgweb/lumen_prev.png
            if {[catch {exec /customer/mod/sglumen prev $fp $tmp}]} {
                return [err $c 404 "no preview"]
            }
            if {![file isfile $tmp]} { return [err $c 404 "no preview"] }
            set sz [file size $tmp]
            set fh [open $tmp r]
            $c puts -nonewline "HTTP/1.1 200 OK\r\nContent-Type: image/png\r\nContent-Length: $sz\r\n[cors_hdrs]Cache-Control: max-age=60\r\nConnection: close\r\n\r\n"
            while {![eof $fh]} {
                set ch [$fh read 65536]
                if {[string length $ch] > 0} { $c puts -nonewline $ch }
            }
            $fh close
            catch {file delete $tmp}
        }
        "POST /api/lumen/proxy" {
            if {![file executable /customer/mod/sglumen]} { return [err $c 501 "sglumen not installed"] }
            set fp [lumen_resolve_path [string trim $body]]
            if {$fp eq ""} { return [err $c 400 "bad lumen path"] }
            if {![file isfile $fp]} { return [err $c 404 "file not found"] }
            # Virtual .goo mode: invalidate any cached RAM proxy in /tmp/sgweb/vgoo/ and validate the .lumen file
            set base [file tail $fp]
            catch {
                foreach old [glob -nocomplain "/tmp/sgweb/vgoo/*_$base.goo"] {
                    file delete $old
                }
                file delete "$fp.goo"
            }
            if {[catch {exec /customer/mod/sglumen validate $fp} out]} {
                reply $c 400 "{\"ok\":false,\"err\":\"[json_esc $out]\"}"
            } else {
                reply $c 200 "{\"ok\":true,\"virtual\":true,\"out\":\"[json_esc $out]\"}"
            }
        }
        "GET /api/pfile" {
            if {![regexp {(^|&)name=([^&]+)(&|$)} $query -> - raw]} { return [err $c 400 "missing name"] }
            set fn [url_dec $raw]
            if {$fn eq "" || [string first "/" $fn] >= 0 || [string first "\\" $fn] >= 0 || [string first ".." $fn] >= 0 || ![regexp -nocase {\.goo$} $fn]} {
                return [err $c 400 "bad filename"]
            }
            set fp "/media/mmcblk0p3/$fn"
            if {![file isfile $fp]} { return [err $c 404 "file not found"] }
            set sz [file size $fp]
            if {$sz <= 0 || $sz > 134217728} { return [err $c 413 "file too large"] }
            if {[catch {set fh [open $fp r]}]} { return [err $c 500 "cannot open file"] }
            if {[regexp {(^|&)head=1(&|$)} $query]} {
                set ch [$fh read 188]
                $fh close
                $c puts -nonewline "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: [string length $ch]\r\n[cors_hdrs]Cache-Control: no-store\r\nConnection: close\r\n\r\n"
                if {[string length $ch] > 0} { $c puts -nonewline $ch }
            } else {
                $c puts -nonewline "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: $sz\r\n[cors_hdrs]Cache-Control: no-store\r\nConnection: close\r\n\r\n"
                while {![eof $fh]} {
                    set ch [$fh read 65536]
                    if {[string length $ch] > 0} { $c puts -nonewline $ch }
                }
                $fh close
            }
        }
        "GET /api/telnet" {
            reply $c 200 "{\"on\":[telnet_running],\"boot\":[telnet_flag]}"
        }
        "POST /api/telnet" {
            set v [string trim $body]
            if {$v ne "0" && $v ne "1"} { return [err $c 400 "expected 0 or 1"] }
            set m [telnet_set $v]
            if {$m ne ""} { return [err $c 500 $m] }
            reply $c 200 "{\"ok\":true,\"on\":[telnet_running],\"boot\":[telnet_flag]}"
        }
        "GET /api/ssh" {
            reply $c 200 "{[ssh_json]}"
        }
        "POST /api/ssh" {
            if {![valid_origin $origin $host]} { return [err $c 403 "open the printer dashboard to change SSH"] }
            set lines {}
            foreach l [split $body "\n"] {
                set l [string trim $l]
                if {$l ne ""} { lappend lines $l }
            }
            set v [lindex $lines 0]
            if {$v ne "0" && $v ne "1"} { return [err $c 400 "expected 0 or 1"] }
            set m [ssh_set $v [lrange $lines 1 end]]
            if {$m ne ""} { return [err $c 400 $m] }
            reply $c 200 "{\"ok\":true,[ssh_json]}"
        }
        "GET /api/cloud" {
            reply $c 200 "{\"on\":[expr {![cloud_blocked]}],\"boot\":[cloud_flag]}"
        }
        "POST /api/cloud" {
            set v [string trim $body]
            if {$v ne "0" && $v ne "1"} { return [err $c 400 "expected 0 or 1"] }
            set m [cloud_set $v]
            if {$m ne ""} { return [err $c 500 $m] }
            reply $c 200 "{\"ok\":true,\"on\":[expr {![cloud_blocked]}],\"boot\":[cloud_flag]}"
        }
        "GET /api/cfw/info" {
            if {[catch {exec /bin/sh $cfwscript info} result]} {
                return [err $c 400 [cfw_msg $result]]
            }
            set d [kv_parse $result]
            reply $c 200 "{\"ok\":true,\"target\":\"[json_esc [kv_get $d TARGET]]\",\"label\":\"[json_esc [kv_get $d LABEL]]\",\"board\":\"[json_esc [kv_get $d BOARD]]\",\"stock_version\":\"[json_esc [kv_get $d STOCK_VERSION]]\",\"build\":\"[json_esc [kv_get $d BUILD]]\"}"
        }
        "POST /api/cfw/stage" {
            if {![valid_origin $origin $host]} { return [err $c 403 "open the printer dashboard to update CFW"] }
            if {[string length $body] < 16} { return [err $c 400 "empty update package"] }
            file mkdir $cfwstage
            set f [open [file join $cfwstage upload.b64] w]
            $f puts -nonewline $body
            $f close
            if {[catch {exec /bin/sh $cfwscript stage} result]} {
                log "cfw stage failed: $result"
                return [err $c 400 [cfw_msg $result]]
            }
            set d [kv_parse $result]
            set fjson {}
            foreach fn [split [kv_get $d FILES] ","] {
                if {$fn ne ""} { lappend fjson "\"[json_esc $fn]\"" }
            }
            set farr "\["
            append farr [join $fjson ,] "\]"
            log "cfw staged: [kv_get $d BUILD] ([kv_get $d TARGET], [kv_get $d CHANGED]/[kv_get $d TOTAL] files)"
            reply $c 200 "{\"ok\":true,\"target\":\"[json_esc [kv_get $d TARGET]]\",\"label\":\"[json_esc [kv_get $d LABEL]]\",\"board\":\"[json_esc [kv_get $d BOARD]]\",\"stock_version\":\"[json_esc [kv_get $d STOCK_VERSION]]\",\"build\":\"[json_esc [kv_get $d BUILD]]\",\"date\":\"[json_esc [kv_get $d DATE]]\",\"variant\":\"[json_esc [kv_get $d VARIANT]]\",\"total\":[kv_get $d TOTAL 0],\"changed\":[kv_get $d CHANGED 0],\"need_power_cycle\":[kv_get $d NEED_POWER_CYCLE 0],\"need_sgwebd_restart\":[kv_get $d NEED_SGWEBD_RESTART 0],\"files\":$farr}"
        }
        "POST /api/cfw/apply" {
            if {![valid_origin $origin $host]} { return [err $c 403 "open the printer dashboard to update CFW"] }
            set pa [take_auth $body]
            set m [auth_check [lindex $pa 1]]
            if {$m ne ""} { return [err $c 403 $m] }
            if {![regexp {^APPLY CFW (.+)$} [lindex $pa 0] -> want_build]} {
                return [err $c 400 "confirmation required"]
            }
            set st_build ""
            catch {
                set mf [open [file join $cfwstage pkg MANIFEST] r]
                set md [kv_parse [read $mf]]
                close $mf
                set st_build [kv_get $md BUILD]
            }
            if {$st_build eq "" || $st_build ne $want_build} {
                return [err $c 400 "staged package mismatch; please upload again"]
            }
            if {[catch {exec /bin/sh $cfwscript apply} result]} {
                log "cfw apply failed: $result"
                return [err $c 400 [cfw_msg $result]]
            }
            set d [kv_parse $result]
            set npc [kv_get $d NEED_POWER_CYCLE 0]
            set nsr [kv_get $d NEED_SGWEBD_RESTART 0]
            set ga40 [kv_get $d GAUGE_AUTO40 0]
            set gaver [kv_get $d GAUGE_AUTO40_VER ""]
            if {$npc} {
                catch {
                    set rf [open /tmp/cfw_need_reboot w]
                    $rf puts [kv_get $d BUILD]
                    $rf close
                }
            }
            log "cfw applied: [kv_get $d BUILD] (changed=[kv_get $d APPLIED], power_cycle=$npc, sgwebd_restart=$nsr, gauge_auto40=$ga40, backup=[kv_get $d BACKUP])"
            reply $c 200 "{\"ok\":true,\"applied\":[kv_get $d APPLIED 0],\"build\":\"[json_esc [kv_get $d BUILD]]\",\"need_power_cycle\":$npc,\"need_sgwebd_restart\":$nsr,\"gauge_auto40\":$ga40,\"gauge_auto40_ver\":\"[json_esc $gaver]\",\"backup\":\"[json_esc [kv_get $d BACKUP]]\"}"
            if {$nsr} {
                log "sgwebd updated: exiting for watchdog restart"
                after 400 {catch {exec kill [pid]}}
            }
        }
        "POST /api/cfw/clear" {
            catch {exec /bin/sh $cfwscript clear}
            reply $c 200 {{"ok":true}}
        }
        "GET /api/config/backup" {
            set arch "/tmp/sgcfg_backup.tar.gz"
            catch {file delete $arch}
            if {[catch {cfg_pack $arch} err]} {
                catch {file delete $arch}
                log "config backup failed: $err"
                return [err $c 500 "config backup failed"]
            }
            if {![file isfile $arch] || [file size $arch] <= 20} {
                catch {file delete $arch}
                return [err $c 500 "empty config backup"]
            }
            set info [cfg_cur_info]
            set tgt [kv_get $info TARGET "cfw"]
            if {$tgt eq ""} { set tgt "cfw" }
            set ts [clock format [clock seconds] -format {%Y%m%d_%H%M%S}]
            set fname "cfw_backup_${tgt}_${ts}.tar.gz"
            set sz [file size $arch]
            if {[catch {set fh [open $arch r]}]} {
                catch {file delete $arch}
                return [err $c 500 "cannot open config backup"]
            }
            $c puts -nonewline "HTTP/1.1 200 OK\r\nContent-Type: application/gzip\r\nContent-Disposition: attachment; filename=\"$fname\"\r\nContent-Length: $sz\r\n[cors_hdrs]Access-Control-Expose-Headers: Content-Disposition\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n"
            while {![eof $fh]} {
                set ch [$fh read 65536]
                if {[string length $ch] > 0} { $c puts -nonewline $ch }
            }
            $fh close
            catch {file delete $arch}
        }
        "POST /api/config/stage" {
            if {![valid_origin $origin $host]} { return [err $c 403 "open the printer dashboard to restore a backup"] }
            if {[cfg_is_printing]} { return [err $c 400 "cannot restore while a print is active"] }
            if {[string length $body] < 16} { return [err $c 400 "empty backup file"] }
            file mkdir $cfgstage
            set f [open [file join $cfgstage upload.b64] w]
            $f puts -nonewline $body
            $f close
            set sh {
                set -e
                st=$1
                b64="$st/upload.b64"
                tgz="$st/upload.tar.gz"
                pkg="$st/pkg"
                rm -rf "$pkg" "$tgz"
                mkdir -p "$pkg"
                base64 -d "$b64" > "$tgz" 2>/dev/null || { echo "invalid upload encoding"; exit 1; }
                rm -f "$b64"
                listing=$(gunzip -c "$tgz" 2>/dev/null | tar tvf - 2>/dev/null) || { echo "not a valid .tar.gz backup"; exit 1; }
                [ -n "$listing" ] || { echo "empty backup archive"; exit 1; }
                printf '%s\n' "$listing" | while IFS= read -r l; do
                    [ -n "$l" ] || continue
                    case "$l" in
                        -*|d*)
                            case "$l" in
                                *" -> "*|*" link to "*) echo "links are not allowed in backup"; exit 1 ;;
                            esac
                            ;;
                        *) echo "links or special files are not allowed in backup"; exit 1 ;;
                    esac
                done
                entries=$(gunzip -c "$tgz" 2>/dev/null | tar tf - 2>/dev/null) || { echo "not a valid .tar.gz backup"; exit 1; }
                [ -n "$entries" ] || { echo "empty backup archive"; exit 1; }
                printf '%s\n' "$entries" | while IFS= read -r raw; do
                    p=${raw#./}
                    p=${p%/}
                    [ -z "$p" ] || [ "$p" = "." ] && continue
                    case "$p" in
                        /*|*..*|*\\*) echo "unsafe path in backup"; exit 1 ;;
                        MANIFEST|MD5SUMS|sglog|sglog/*|machine|machine/machine_param_ref.bin|mod|mod/telnet_enable|mod/cloud_enable|mod/tz_min) ;;
                        *) echo "unexpected entry in backup: $p"; exit 1 ;;
                    esac
                done
                gunzip -c "$tgz" | tar xf - -C "$pkg" 2>/dev/null || { echo "failed to extract backup"; exit 1; }
                rm -f "$tgz"
                [ -z "$(find "$pkg" -type l 2>/dev/null)" ] || { echo "symlinks are not allowed in backup"; exit 1; }
                [ -z "$(find "$pkg" ! -type f ! -type d 2>/dev/null)" ] || { echo "special files are not allowed in backup"; exit 1; }
                [ -f "$pkg/MANIFEST" ] || { echo "invalid backup: MANIFEST missing"; exit 1; }
                [ -f "$pkg/MD5SUMS" ] || { echo "invalid backup: MD5SUMS missing"; exit 1; }
                if [ -s "$pkg/MD5SUMS" ]; then
                    (cd "$pkg" && md5sum -c MD5SUMS >/dev/null 2>&1) || { echo "checksum verification failed (corrupted backup)"; exit 1; }
                fi
                n_listed=$(wc -l < "$pkg/MD5SUMS" | tr -d ' ')
                n_actual=$(cd "$pkg" && find sglog machine mod -type f 2>/dev/null | wc -l | tr -d ' ')
                [ "$n_listed" = "$n_actual" ] || { echo "backup file list mismatch"; exit 1; }
                n_sg=$(find "$pkg/sglog" -type f 2>/dev/null | wc -l | tr -d ' ')
                n_res=$(find "$pkg/sglog/resins" -type f 2>/dev/null | wc -l | tr -d ' ')
                n_prof=$(find "$pkg/sglog/profiles" -type f 2>/dev/null | wc -l | tr -d ' ')
                n_mod=$(find "$pkg/mod" -type f 2>/dev/null | wc -l | tr -d ' ')
                has_efc=0; [ -f "$pkg/sglog/EFC" ] && has_efc=1
                has_cal=0; { [ -f "$pkg/sglog/K" ] || [ -f "$pkg/sglog/PLATE" ]; } && has_cal=1
                has_zl=0; [ -f "$pkg/sglog/ZLIFT" ] && has_zl=1
                has_set=0; [ -f "$pkg/sglog/SETTINGS" ] && has_set=1
                has_mach=0; [ -f "$pkg/machine/machine_param_ref.bin" ] && has_mach=1
                printf 'SGLOG=%s\nRESINS=%s\nPROFILES=%s\nMOD=%s\nHAS_EFC=%s\nHAS_CAL=%s\nHAS_ZLIFT=%s\nHAS_SETTINGS=%s\nHAS_MACHINE=%s\n' \
                    "$n_sg" "$n_res" "$n_prof" "$n_mod" "$has_efc" "$has_cal" "$has_zl" "$has_set" "$has_mach"
            }
            if {[catch {exec /bin/sh -c $sh _ $cfgstage} result]} {
                catch {exec rm -rf $cfgstage}
                log "config stage failed: $result"
                return [err $c 400 [cfw_msg $result]]
            }
            set st [kv_parse $result]
            set mf [open [file join $cfgstage pkg MANIFEST] r]
            set md [kv_parse [read $mf]]
            close $mf
            if {[kv_get $md FORMAT] ne "1"} {
                catch {exec rm -rf $cfgstage}
                return [err $c 400 "unsupported backup format"]
            }
            set cur [cfg_cur_info]
            set ctgt [kv_get $cur TARGET]
            set ptgt [kv_get $md TARGET]
            set tmatch [expr {$ptgt ne "" && $ctgt ne "" && $ptgt eq $ctgt ? 1 : 0}]
            set has_m [kv_get $st HAS_MACHINE 0]
            set mcrc 0
            if {$has_m} {
                lassign [mach_read [file join $cfgstage pkg machine machine_param_ref.bin]] mok - -
                if {$mok} { set mcrc 1 }
            }
            log "config staged: target=$ptgt (match=$tmatch), sglog=[kv_get $st SGLOG 0], resins=[kv_get $st RESINS 0], profiles=[kv_get $st PROFILES 0], mach=$has_m/$mcrc"
            reply $c 200 "{\"ok\":true,\"target\":\"[json_esc $ptgt]\",\"label\":\"[json_esc [kv_get $md LABEL]]\",\"board\":\"[json_esc [kv_get $md BOARD]]\",\"version\":\"[json_esc [kv_get $md VERSION]]\",\"build\":\"[json_esc [kv_get $md BUILD]]\",\"created\":\"[json_esc [kv_get $md CREATED]]\",\"cur_target\":\"[json_esc $ctgt]\",\"target_match\":$tmatch,\"sglog_count\":[kv_get $st SGLOG 0],\"resins_count\":[kv_get $st RESINS 0],\"profiles_count\":[kv_get $st PROFILES 0],\"mod_count\":[kv_get $st MOD 0],\"has_efc\":[kv_get $st HAS_EFC 0],\"has_cal\":[kv_get $st HAS_CAL 0],\"has_zlift\":[kv_get $st HAS_ZLIFT 0],\"has_settings\":[kv_get $st HAS_SETTINGS 0],\"has_machine\":$has_m,\"machine_crc_ok\":$mcrc}"
        }
        "POST /api/config/apply" {
            if {![valid_origin $origin $host]} { return [err $c 403 "open the printer dashboard to restore a backup"] }
            if {[cfg_is_printing]} { return [err $c 400 "cannot restore while a print is active"] }
            set pa [take_auth $body]
            set m [auth_check [lindex $pa 1]]
            if {$m ne ""} { return [err $c 403 $m] }
            if {![regexp {^RESTORE CONFIG ([0-9: A-Z-]+) ([01]) ([01]) ([01])$} [lindex $pa 0] -> want_cr do_sg do_mach do_mod]} {
                return [err $c 400 "confirmation required"]
            }
            if {!$do_sg && !$do_mach && !$do_mod} { return [err $c 400 "nothing selected to restore"] }
            set mpath [file join $cfgstage pkg MANIFEST]
            if {![file isfile $mpath]} { return [err $c 400 "no staged backup; please upload again"] }
            set mf [open $mpath r]
            set md [kv_parse [read $mf]]
            close $mf
            if {[kv_get $md CREATED] eq "" || [kv_get $md CREATED] ne $want_cr} {
                return [err $c 400 "staged backup mismatch; please upload again"]
            }
            set cur [cfg_cur_info]
            set ctgt [kv_get $cur TARGET]
            set ptgt [kv_get $md TARGET]
            set tmatch [expr {$ptgt ne "" && $ctgt ne "" && $ptgt eq $ctgt ? 1 : 0}]
            set msrc [file join $cfgstage pkg machine machine_param_ref.bin]
            if {$do_mach} {
                if {!$tmatch} { return [err $c 400 "refusing to restore machine settings from a different printer target ($ptgt != $ctgt)"] }
                if {![file isfile $msrc]} { return [err $c 400 "backup does not contain machine settings"] }
                lassign [mach_read $msrc] mok - -
                if {!$mok} { return [err $c 400 "backed-up machine settings failed CRC check"] }
            }
            # Automatic pre-restore safety backup (keep newest 5)
            file mkdir $cfgbakdir
            set bakname "before_restore_[clock format [clock seconds] -format {%Y%m%d_%H%M%S}].tar.gz"
            set bakpath [file join $cfgbakdir $bakname]
            catch {cfg_pack $bakpath}
            catch {
                set baks [lsort [glob -nocomplain [file join $cfgbakdir before_restore_*.tar.gz]]]
                foreach old [lrange $baks 0 end-5] { catch {file delete $old} }
            }
            set r_sg 0
            set r_mod 0
            set r_mach 0
            if {$do_sg || $do_mod} {
                set sh {
                    set -e
                    pkg=$1; csvdir=$2; moddir=$3; do_sg=$4; do_mod=$5
                    n_sg=0; n_mod=0
                    if [ "$do_sg" = 1 ] && [ -d "$pkg/sglog" ]; then
                        mkdir -p "$csvdir"
                        (cd "$pkg/sglog" && find . -type f 2>/dev/null | sed 's|^\./||') | while IFS= read -r rel; do
                            [ -n "$rel" ] || continue
                            dst="$csvdir/$rel"
                            mkdir -p "$(dirname "$dst")"
                            cp "$pkg/sglog/$rel" "$dst.tmp"
                            mv -f "$dst.tmp" "$dst"
                        done
                        n_sg=$(find "$pkg/sglog" -type f 2>/dev/null | wc -l | tr -d ' ')
                    fi
                    if [ "$do_mod" = 1 ] && [ -d "$pkg/mod" ]; then
                        for mf in telnet_enable cloud_enable tz_min; do
                            if [ -f "$pkg/mod/$mf" ]; then
                                cp "$pkg/mod/$mf" "$moddir/$mf.tmp"
                                mv -f "$moddir/$mf.tmp" "$moddir/$mf"
                                n_mod=$((n_mod + 1))
                            fi
                        done
                    fi
                    sync
                    printf 'RSG=%s\nRMOD=%s\n' "$n_sg" "$n_mod"
                }
                if {[catch {exec /bin/sh -c $sh _ [file join $cfgstage pkg] $csvdir $moddir $do_sg $do_mod} rres]} {
                    log "config apply failed: $rres"
                    return [err $c 500 "restore failed: [cfw_msg $rres]"]
                }
                set rd [kv_parse $rres]
                set r_sg [kv_get $rd RSG 0]
                set r_mod [kv_get $rd RMOD 0]
            }
            if {$do_mach} {
                set mbak [mach_backup before_cfg_restore]
                set mtmp [file dirname $mfile]/.machine_tmp
                file copy -force $msrc $mtmp
                lassign [mach_read $mtmp] mok2 - -
                if {!$mok2} {
                    catch {file delete $mtmp}
                    return [err $c 500 "machine settings check after copy failed"]
                }
                file rename -force $mtmp $mfile
                catch {exec sync}
                set r_mach 1
                log "config restore: machine_param_ref.bin restored (mach backup $mbak)"
            }
            catch {exec rm -rf $cfgstage}
            log "config restored: sglog=$r_sg, machine=$r_mach, mod=$r_mod (safety backup $bakname)"
            reply $c 200 "{\"ok\":true,\"restored_sglog\":$r_sg,\"restored_machine\":$r_mach,\"restored_mod\":$r_mod,\"backup\":\"[json_esc $bakname]\"}"
        }
        "POST /api/config/clear" {
            catch {exec rm -rf $cfgstage}
            reply $c 200 {{"ok":true}}
        }
        "GET /api/gauge/info" {
            if {![file exists $gaugescript]} {
                return [reply $c 200 {{"ok":true,"supported":0}}]
            }
            if {[catch {exec /bin/sh $gaugescript info} result]} {
                log "gauge info failed: $result"
                return [err $c 500 [cfw_msg $result]]
            }
            set d [kv_parse $result]
            set sup [kv_get $d SUPPORTED 0]
            if {$sup != 1} {
                return [reply $c 200 {{"ok":true,"supported":0}}]
            }
            reply $c 200 "{\"ok\":true,\"supported\":1,\"file_mode\":\"[json_esc [kv_get $d FILE_MODE]]\",\"live_mode\":\"[json_esc [kv_get $d LIVE_MODE]]\",\"live_hz\":[kv_get $d LIVE_HZ 0.0],\"pending_reboot\":[kv_get $d PENDING_REBOOT 0],\"auto_notice\":[kv_get $d AUTO_NOTICE 0],\"keep_5hz\":[kv_get $d KEEP_5HZ 0],\"version\":\"[json_esc [kv_get $d FILE_VER]]\",\"date\":\"[json_esc [kv_get $d FILE_DATE]]\",\"next_version\":\"[json_esc [kv_get $d NEXT_VER]]\",\"next_date\":\"[json_esc [kv_get $d NEXT_DATE]]\"}"
        }
        "POST /api/gauge/notice/ack" {
            if {![valid_origin $origin $host]} { return [err $c 403 "open the printer dashboard to dismiss notice"] }
            if {[file exists $gaugescript]} {
                catch {exec /bin/sh $gaugescript ack}
            }
            reply $c 200 {{"ok":true}}
        }
        "POST /api/gauge/mode" {
            if {![valid_origin $origin $host]} { return [err $c 403 "open the printer dashboard to change gauge mode"] }
            set pa [take_auth $body]
            set m [auth_check [lindex $pa 1]]
            if {$m ne ""} { return [err $c 403 $m] }
            if {![regexp {^GAUGE MODE (5hz|40hz)$} [lindex $pa 0] -> want_mode]} {
                return [err $c 400 "confirmation required"]
            }
            if {[catch {exec /bin/sh $gaugescript set $want_mode} result]} {
                log "gauge mode $want_mode failed: $result"
                return [err $c 400 [cfw_msg $result]]
            }
            set d [kv_parse $result]
            log "gauge mode switched to [kv_get $d MODE] (v[kv_get $d VERSION] / [kv_get $d DATE])"
            reply $c 200 "{\"ok\":true,\"mode\":\"[json_esc [kv_get $d MODE]]\",\"version\":\"[json_esc [kv_get $d VERSION]]\",\"date\":\"[json_esc [kv_get $d DATE]]\",\"need_power_cycle\":[kv_get $d NEED_POWER_CYCLE 1]}"
        }
        "GET /api/stock/check" {
            if {[catch {exec /bin/sh $stockscript check} result]} {
                log "stock restore check: $result"
                set msg [stock_msg $result]
                if {[string match "40Hz*" $msg] || [string match "Gauge board*" $msg]} {
                    set pend [expr {[string match "Gauge board*" $msg] ? "true" : "false"}]
                    return [reply $c 400 "{\"error\":\"[json_esc $msg]\",\"gauge_block\":true,\"gauge_pending\":$pend}"]
                }
                return [err $c 400 $msg]
            }
            reply $c 200 "{\"ok\":true,\"version\":\"$stock_ver\",\"md5\":\"$result\"}"
        }
        "POST /api/stock/restore" {
            if {![valid_origin $origin $host]} { return [err $c 403 "open the printer dashboard to restore stock"] }
            set pa [take_auth $body]
            if {[lindex $pa 0] ne "RESTORE STOCK $stock_ver"} { return [err $c 400 "confirmation text required"] }
            set m [auth_check [lindex $pa 1]]
            if {$m ne ""} { return [err $c 403 $m] }
            if {[catch {exec /bin/sh $stockscript arm} result]} {
                log "stock restore arm: $result"
                return [err $c 400 [stock_msg $result]]
            }
            log "stock restore armed: $result; stopping chitu and rebooting in 2 s"
            after 2000 {
                catch {exec /bin/sh -c {killall -TERM chitu 2>/dev/null || true; sleep 1}}
                if {[catch {exec /bin/sync; exec /sbin/reboot} rbres]} {
                    # never leave the printer armed without a reboot: the next power-on would flash
                    log "stock restore: reboot failed ($rbres), disarming"
                    catch {exec /bin/sh $stockscript disarm} dres
                    log "stock restore disarm: $dres"
                }
            }
            reply $c 200 {{"ok":true,"rebooting":true}}
        }
        "POST /api/password" {
            if {![valid_origin $origin $host]} { return [err $c 403 "open the printer dashboard to change the password"] }
            set pa [take_auth $body]
            set m [auth_check [lindex $pa 1]]
            if {$m ne ""} { return [err $c 403 $m] }
            set m [pw_set [lindex $pa 0]]
            if {$m ne ""} { log "password change failed: $m"; return [err $c 400 $m] }
            log "password changed"
            set sess {}
            reply $c 200 {{"ok":true,"loggedout":true}}
        }
        "POST /api/cmd" {
            set cmd [string trim $body]
            set dw ""
            if {[regexp {^tilt ([0-9][0-9 ]*[0-9])$} $cmd -> tv]} {
                if {![valid_tilt [split $tv " "]]} { return [err $c 400 "bad tilt values"] }
            } elseif {$cmd eq "tilt stock"} {
            } elseif {[regexp {^slowset ([0-9][0-9 ]*[0-9])$} $cmd -> sv]} {
                if {![valid_slowset [split $sv " "]]} { return [err $c 400 "bad slowset values"] }
            } elseif {[regexp {^mset ([a-z_]+) (-?[0-9]+) (-?[0-9]+)$} $cmd -> mk mo mn]} {
                if {![dict exists $mach_keys $mk] || $mn < [lindex [dict get $mach_keys $mk] 0] ||
                    $mn > [lindex [dict get $mach_keys $mk] 1]} { return [err $c 400 "mset key or value out of range"] }
            } elseif {[regexp {^lcdshow ([a-z0-9_-]{1,32}) ([0-9]{1,3}) ([0-9]{1,3})$} $cmd -> ln ld ls]} {
                if {$ld > 100 || $ls < 1 || $ls > 30} { return [err $c 400 "lcdshow parameter out of range"] }
            } elseif {[regexp {^lcdswap ([a-z0-9_-]{1,32}) [01]$} $cmd]} {
            } elseif {$cmd eq "lcdtest6"} {
            } elseif {[regexp {^lcdtest6 ([0-9]{1,3}) ([0-9]{3,4})$} $cmd -> t6u t6m]} {
                if {$t6u > 100 || $t6m < 200 || $t6m > 5000} { return [err $c 400 "lcdtest6 parameter out of range"] }
            } elseif {[regexp {^lcdclean ([123468]) ([0-9]{1,3}) ([0-9]{1,3}) ([0-9]{1,2})$} $cmd -> cnz cm cuv cs]} {
                if {$cm < 1 || $cm >= (1 << $cnz) || $cuv > 100 || $cs < 1 || $cs > 30} { return [err $c 400 "lcdclean parameter out of range"] }
            } elseif {[regexp {^mix ([0-9]{1,4})$} $cmd]} {
            } elseif {$cmd eq "resin off" || ([regexp {^resin (.+)$} $cmd -> rpn] && [valid_profile $rpn])} {
            } elseif {$cmd eq "tl on" || $cmd eq "tl off"} {
            } elseif {[regexp {^waitov [01]$} $cmd]} {
            } elseif {$cmd eq "expo off"} {
            } elseif {[regexp {^expo (-|[0-9]{1,5}) (-|[0-9]{1,5})$} $cmd -> eb en]} {
                if {($eb eq "-" && $en eq "-") || ($eb ne "-" && $eb > 60000) || ($en ne "-" && $en > 60000)} { return [err $c 400 "expo time out of range (0..60000 ms)"] }
            } elseif {$cmd eq "mx on" || $cmd eq "mx off"} {
            } elseif {[regexp {^mx from ([1-9][0-9]{0,4})$} $cmd]} {
            } elseif {[regexp {^mx set ([0-9]{1,5}(\.[0-9]{1,3})?) ([0-9]{1,5}(\.[0-9]{1,3})?) ([0-9]{1,5}(\.[0-9]{1,3})?) ([0-9]{1,5}(\.[0-9]{1,3})?) [01] [01]$} $cmd]} {
                foreach mxt [lrange [split $cmd " "] 2 5] { if {$mxt < 0.1 || $mxt > 60.0} { return [err $c 400 "mx exposure out of range (0.1..60 s)"] } }
            } elseif {[regexp {^mx set6 ([0-9]{1,5}(\.[0-9]{1,3})?) ([0-9]{1,5}(\.[0-9]{1,3})?) ([0-9]{1,5}(\.[0-9]{1,3})?) ([0-9]{1,5}(\.[0-9]{1,3})?) ([0-9]{1,5}(\.[0-9]{1,3})?) ([0-9]{1,5}(\.[0-9]{1,3})?) [01] [01]$} $cmd]} {
                foreach mxt [lrange [split $cmd " "] 2 7] { if {$mxt < 0.1 || $mxt > 60.0} { return [err $c 400 "mx6 exposure out of range (0.1..60 s)"] } }
            } elseif {[regexp {^mx set8 ([0-9]{1,5}(\.[0-9]{1,3})?) ([0-9]{1,5}(\.[0-9]{1,3})?) ([0-9]{1,5}(\.[0-9]{1,3})?) ([0-9]{1,5}(\.[0-9]{1,3})?) ([0-9]{1,5}(\.[0-9]{1,3})?) ([0-9]{1,5}(\.[0-9]{1,3})?) ([0-9]{1,5}(\.[0-9]{1,3})?) ([0-9]{1,5}(\.[0-9]{1,3})?) [01] [01]$} $cmd]} {
                foreach mxt [lrange [split $cmd " "] 2 9] { if {$mxt < 0.1 || $mxt > 60.0} { return [err $c 400 "mx8 exposure out of range (0.1..60 s)"] } }
            } elseif {$cmd eq "efc on" || $cmd eq "efc off" || $cmd eq "efc cal 0"} {
            } elseif {[regexp {^efc set ([012]) ([0-9]{1,4}) ([0-9]{2,3}) ([0-9]{2}) ([012]) ([0-9]{1,2})$} $cmd -> em ei eep edp et el]} {
                if {$ei > 1000 || $eep < 50 || $eep > 150 || $edp < 10 || $edp > 90 || $el > 30} { return [err $c 400 "efc parameter out of range"] }
            } elseif {[regexp {^efc cal 1 ([0-9]{1,4}) ([0-9]{1,4}) ([0-9]{1,4}) ([0-9]{1,4}) ([0-9]{1,4}) ([0-9]{1,4})$} $cmd -> c0 c1 c2 c3 c4 c5]} {
                foreach cz [list $c0 $c1 $c2 $c3 $c4 $c5] { if {$cz > 1000} { return [err $c 400 "efc calibration inset out of range (0..1000)"] } }
            } elseif {$cmd eq "aw on" || $cmd eq "aw off"} {
            } elseif {[regexp {^aw set ([23]) ([0-9]{3,4}) ([01]) ([0-9]{1,4}) ([01]) ([0-9]{1,4})(?: ([0-9]{2,3}))?$} $cmd -> aws awp awph awd awpr awfr awpc]} {
                if {$awp < 300 || $awp > 3000 || $awd > 5000 || $awfr > 1000 || ($awpc ne "" && ($awpc < 50 || $awpc > 100))} { return [err $c 400 "aw parameter out of range"] }
            } elseif {[regexp {^tiltmode [01]$} $cmd]} {
            } elseif {[regexp {^zlift (on|off)$} $cmd]} {
            } elseif {[regexp {^zlift (speed|[01]) ([0-9]+(\.[0-9]{1,3})?)$} $cmd -> - zsp]} {
                if {$zsp < 0.05 || $zsp > 5.0} { return [err $c 400 "zlift speed out of range (0.05..5.0)"] }
            } elseif {[regexp {^cpl (on|off|status)$} $cmd]} {
            } elseif {[regexp {^cpl dryskip [01]$} $cmd]} {
            } elseif {[regexp {^zctrl (off|status)$} $cmd]} {
            } elseif {[regexp {^zctrl ([01]) ([01])(?: ([0-9]{3,4})(?: ([0-9]+\.[0-9]{1,2})(?: ([0-9]+\.?[0-9]{0,2}))?)?)?$} $cmd -> zsq zhyb zfc zcu zhl]} {
                if {$zfc ne "" && ($zfc < 200 || $zfc > 1200)} { return [err $c 400 "zctrl fcap out of range (200..1200 g)"] }
                if {$zcu ne "" && ($zcu < 0.20 || $zcu > 1.50)} { return [err $c 400 "zctrl cushion out of range (0.20..1.50 mm)"] }
                if {$zhl ne "" && ($zhl < 1.0 || $zhl > 6.0)} { return [err $c 400 "zctrl hlift out of range (1.0..6.0 mm)"] }
            } elseif {[regexp {^wtest (stop|start [0-9]{1,2}(\.[0-9]{1,3})? [1-9][0-9]{0,2})$} $cmd]} {
            } elseif {[regexp {^xmove ([0-9]{1,3})(\.[0-9])?$} $cmd -> xi xd]} {
                if {$xi > 140 || ($xi == 140 && $xd ne "" && $xd ne ".0")} { return [err $c 400 "xmove angle out of range (0..140)"] }
            } elseif {$cmd eq "zmove top" || $cmd eq "zmove floor" || $cmd eq "zstop" || $cmd eq "zhome" || $cmd eq "sgzero" || $cmd eq "vatcheck start" || $cmd eq "vatcheck stop" || $cmd eq "vatguard 0" || $cmd eq "vatguard 1" || $cmd eq "vatguard det 0" || $cmd eq "vatguard det 1" || $cmd eq "vatguard det 2" || $cmd eq "vatguard det beep 0" || $cmd eq "vatguard det beep 1" || $cmd eq "vatguard det ignore" || $cmd eq "lvlprobe stop" || $cmd eq "lvlprobe clear" || $cmd eq "lvlprobe save" || $cmd eq "lvlblink 0"} {
            } elseif {[regexp {^lvlprobe (?:paper(?: ([0-9]{3}))?|center(?: ([0-9]{3})(?: (?:[4-9][0-9]|100))?)?)$} $cmd -> lfp lfg]} {
                if {$lfg eq ""} { set lfg $lfp }
                if {$lfg ne "" && ($lfg < 100 || $lfg > 600)} { return [err $c 400 "lvlprobe force out of range (100..600 g)"] }
            } elseif {[regexp {^lvlprobe jog [+-]0\.(0[1-9]|10)$} $cmd]} {
            } elseif {[regexp {^lvlprobe corner [0-3](?: ([0-9]{3})(?: (?:[4-9][0-9]|100))?)?$} $cmd -> lfg]} {
                if {$lfg ne "" && ($lfg < 100 || $lfg > 600)} { return [err $c 400 "lvlprobe corner force out of range (100..600 g)"] }
            } elseif {[regexp {^lvlblink 1( (-1|[0-4]))?$} $cmd]} {
            } elseif {[regexp {^zmove ([+-])?([0-9]{1,3})(\.[0-9]{1,2})?$} $cmd -> zs zi zd]} {
                if {[scan $zi %d zv] != 1 || $zv > 250} { return [err $c 400 "zmove distance out of range (0..250 mm)"] }
            } elseif {[regexp {^quiettilt [01]$} $cmd]} {
            } elseif {[regexp {^dynlift ([01]) ([0-9]{3,5})( ([01])( ([01]))?)?$} $cmd -> dlo dll dlasx dlas dlsx dlsuc]} {
                if {$dll < 100 || $dll > 20000} { return [err $c 400 "dynlift limit out of range (100..20000 g)"] }
            } elseif {[regexp {^dynlift (autoslow|suction) [01]$} $cmd]} {
            } elseif {[regexp {^dynlift ([01]) ([0-9]{3,5}) ([0-9]{2,5}) ([0-9]{1,2}) ([0-9]{1,3})( ([0-9]{1,6}))?$} $cmd -> dlo dll dlw dls dlf dlx dlst]} {
                if {$dll < 100 || $dll > 20000 || $dlw < 50 || $dlw >= $dll || $dls < 1 || $dls > 90 || $dlf < 1 || $dlf > 100} { return [err $c 400 "dynlift parameter out of range"] }
                if {$dlst ne "" && ([scan $dlst %d dlsn] != 1 || $dlsn < 1 || $dlsn > 100000)} { return [err $c 400 "dynlift settle out of range"] }
            } elseif {$cmd eq "dynlift reset"} {
            } elseif {[regexp {^gsync ([01] [01] [0-9]{1,3}|search)$} $cmd]} {
            } elseif {[regexp {^(slowlayers|tilt2|joblog|calskip|dryrun) [01]$} $cmd]} {
            } elseif {[regexp {^slowbeep (0|1|test)$} $cmd]} {
            } elseif {$cmd eq "lcdoff"} {
            } elseif {$cmd eq "bldump"} {
            } elseif {[regexp {^uisleep ([1-9][0-9]{0,2}) ([1-9][0-9]{0,2})$} $cmd -> ui up]} {
                if {$ui < 5 || $ui > 500 || $up < 5 || $up > 500} { return [err $c 400 "uisleep out of range (5..500)"] }
            } elseif {[regexp {^fan set ([012]) ([0-9]{1,3})$} $cmd -> fe fpct]} {
                if {$fpct < 20 || $fpct > 100} { return [err $c 400 "fan duty out of range (35..100%)"] }
            } elseif {[regexp {^fan test ([0-9]{1,3})$} $cmd -> fpct]} {
                if {$fpct < 0 || $fpct > 100} { return [err $c 400 "fan test duty out of range (0..100%)"] }
            } elseif {[regexp {^peel set ([01]) ([0-9]{2,3}) ([0-9]{1,3}) ([0-9]{1,2}(\.[0-9])?) ([0-9]{1,2}(\.[0-9])?) ([01])( ([01]))?$} $cmd -> pon pmin_deg pbl pwin - pgrad - pvis - psnap]} {
                if {$pmin_deg < 40 || $pmin_deg > 130 || $pbl < 0 || $pbl > 999 || $pwin < 0 || $pwin > 40 || $pgrad < 10 || $pgrad > 80} { return [err $c 400 "peel parameter out of range"] }
            } elseif {[regexp {^peel set ([01]) ([0-9]{2,3}) ([0-9]{2,3}) ([0-9]{1,3}) ([0-9]{1,2}(\.[0-9])?) ([0-9]{1,2}(\.[0-9])?) ([0-9]{1,3}(\.[0-9])?) ([012])( ([0-9]{2,3}))?$} $cmd -> pon pmin_deg pbase pbl pwin - pgrad - pband - pvis - pgpct]} {
                if {$pmin_deg < 40 || $pmin_deg > 130 || $pbase < 60 || $pbase > 140 || $pbase < $pmin_deg || $pbl < 0 || $pbl > 999 || $pwin < 0 || $pwin > 40 || $pgrad < 10 || $pgrad > 80 || $pband < 0 || $pband > 100 || ($pgpct ne "" && ($pgpct < 50 || $pgpct > 150))} { return [err $c 400 "peel parameter out of range"] }
            } elseif {[regexp {^peel auto [01]$} $cmd]} {
            } elseif {[regexp {^tiltauto ([01]) ([012])( ([0-9]{1,3}))?$} $cmd -> taon tapre tastx tast]} {
                if {$tast ne "" && $tast != 0 && ($tast < 80 || $tast > 700)} { return [err $c 400 "tiltauto stress out of range (0 or 80..700 g/cm2)"] }
            } elseif {[regexp {^manadv ([01]) ([0-9]{1,2}) ([01]) ([01]) ([01]) ([0-9]{1,4}) ([01]) ([0-9]{2,3}) ([01]) ([01]) ([0-9]{2}) ([0-9]{1,2})$} $cmd -> mra mrr mdwr mdwa mdws mrsq mdlsm mdlst mdln mdlaw mdlm mdlr]} {
                if {$mrr > 10 || ($mrsq != 0 && ($mrsq < 1500 || $mrsq > 6000)) || $mdlst < 80 || $mdlst > 700 || $mdlm < 10 || $mdlm > 40 || $mdlr < 4 || $mdlr > 15} {
                    return [err $c 400 "manadv parameter out of range"]
                }
            } elseif {[regexp {^settings (save|restore) (.+)$} $cmd -> - pn]} {
                if {![valid_profile $pn]} { return [err $c 400 "bad profile name"] }
            } elseif {[regexp {^waitearly ([0-9]{1,3}) ([0-9]+\.?[0-9]*) ([0-9]+\.?[0-9]*) ([0-9]+\.?[0-9]*)$} $cmd -> wen weg wem wemx]} {
                if {$wen > 999 || $weg < 0.05 || $weg > 30 || $wem < 0.3 || $wem > 60 || $wemx < 2 || $wemx > 300} { return [err $c 400 "waitearly parameter out of range"] }
            } elseif {[regexp {^waitmin2 ([0-9]+\.?[0-9]*) ([0-9]{1,5})( ([0-9]+\.?[0-9]*))?( ([0-9]+\.?[0-9]*))?( ([0-9]{1,5}))?$} $cmd -> m2 m2n - g2 - w2 - ng2]} {
                # MIN2 N [GRAD2 [WIN2 [NG]]]: the page sends all five since the two-set Dynamic wait; ranges as in libsgtap
                if {$m2 < 0.6 || ($g2 ne "" && ($g2 < 0.05 || $g2 > 20)) || ($w2 ne "" && ($w2 < 0.6 || $w2 > 600))} { return [err $c 400 "waitmin2 parameter out of range"] }
            } elseif {[regexp {^heatboost [01]$} $cmd]} {
                # 16K Viscosity Auto-Heat Boost toggle (RAM-only +2 C steps up to +6 C / 40 C)
            } elseif {[regexp {^wait ([01]) ([01]) ([0-9]+\.?[0-9]*) ([0-9]+\.?[0-9]*) ([0-9]+\.?[0-9]*)( [01])?( [01])?( ([0-9]+\.?[0-9]*))?$} $cmd -> dw wh wg ww wm db wt - wmax]} {
                if {$wg < 0.05 || $wg > 30 || $ww < 0.3 || $ww > 600 || $wm < 0.3 || ($wmax ne "" && ($wmax < 2 || $wmax > 300))} { return [err $c 400 "wait parameter out of range"] }
            } elseif {![regexp {^(tare|untare|auto [01]|k (-?[0-9.]+)( ([0-9.]+))?|heat [01] ([0-9]+) [01] ([0-9]+)( [01])?|settings (save|restore|defaults))$} $cmd -> - k - pl tpre tprint - -] ||
                ($k ne "" && ![valid_k $k]) ||
                ($pl ne "" && ![valid_plate $pl]) ||
                ($tpre ne "" && (![valid_t $tpre 45] || ![valid_t $tprint 45]))} {
                return [err $c 400 "unknown or invalid command"]
            }
            reply $c 200 "{\"ok\":true,\"id\":\"[send_cmd $cmd]\"}"
        }
        "POST /api/slow" {
            set i [string first \n $body]
            set name [string trimright [string range $body 0 $i-1] \r]
            if {$i < 0 || ![valid_stem $name]} { return [err $c 400 "bad file name"] }
            set text [string range $body $i+1 end]
            if {[catch {slow_parse $text} res]} { return [err $c 400 $res] }
            file mkdir $csvdir/layertilt
            set f [open $csvdir/layertilt/.tmp w]
            $f puts -nonewline $text
            $f close
            file rename -force $csvdir/layertilt/.tmp $csvdir/layertilt/$name.txt
            log "slow layers $name: [lindex $res 0] layers, [lindex $res 1] ranges"
            reply $c 200 "{\"ok\":true,\"nl\":[lindex $res 0],\"nr\":[lindex $res 1]}"
        }
        "POST /api/flex" {
            set w [string trim $body]
            if {$w ne "on" && $w ne "off"} { return [err $c 400 "bad flex command"] }
            if {![file exists $mfile]} { return [err $c 400 "no machine settings file"] }
            set bak [mach_backup flex_$w]
            log "flex plate $w: backup $bak"
            reply $c 200 "{\"ok\":true,\"id\":\"[send_cmd "flex $w"]\",\"backup\":\"$bak\"}"
        }
        "POST /api/zmotion" {
            set w [string trim $body]
            if {![regexp {^([1-9][0-9]?(\.[0-9]{1,2})?) ([01]) ([1-9][0-9]{1,2}(\.[0-9]{1,2})?) ([1-9][0-9]?(\.[0-9]{1,2})?)$} $w -> ls - lm ld - hs -]} {
                return [err $c 400 "bad zmotion command"]
            }
            if {$ls < 1.0 || $ls > 12.0 || $ld < 10.0 || $ld > 230.0 || $hs < 2.0 || $hs > 10.0} {
                return [err $c 400 "zmotion parameter out of range"]
            }
            if {![file exists $mfile]} { return [err $c 400 "no machine settings file"] }
            set bak [mach_backup zmotion]
            log "zmotion ($w): backup $bak"
            reply $c 200 "{\"ok\":true,\"id\":\"[send_cmd "zmotion $w"]\",\"backup\":\"$bak\"}"
        }
        "POST /api/resin" {
            set i [string first \n $body]
            set name [string trimright [string range $body 0 $i-1] \r]
            if {$i < 0 || ![valid_profile $name] || $name eq "off"} { return [err $c 400 "bad resin name"] }
            set rows {}
            set seen {}
            set efcline ""
            set xyline ""
            set heatline ""
            set tauline ""
            set manlines {}
            foreach ln [split [string range $body $i+1 end] \n] {
                set ln [string trim $ln]
                if {$ln eq ""} continue
                if {[regexp {^#efc ([0-2]) ([0-9]{1,4}) ([0-9]{2,3}) ([0-9]{2}) ([0-2])$} $ln -> em ei ee ed et]} {
                    foreach v {em ei ee ed et} { set x [string trimleft [set $v] 0]; if {$x eq ""} { set x 0 }; set $v $x }
                    if {$ei > 1000 || $ee < 50 || $ee > 150 || $ed < 10 || $ed > 90} { return [err $c 400 "efc out of range: $ln"] }
                    set efcline "#efc $em $ei $ee $ed $et"
                    continue
                }
                if {[regexp {^#xy ([0-9]{4,5}) ([0-9]{4,5}) ([0-1])$} $ln -> xyx xyy xya]} {
                    foreach v {xyx xyy xya} { set x [string trimleft [set $v] 0]; if {$x eq ""} { set x 0 }; set $v $x }
                    if {$xyx < 9500 || $xyx > 10500 || $xyy < 9500 || $xyy > 10500} { return [err $c 400 "xy out of range: $ln"] }
                    set xyline "#xy $xyx $xyy $xya"
                    continue
                }
                if {[regexp {^#heat ([0-1]) ([0-9]{2})$} $ln -> hon ht]} {
                    foreach v {hon ht} { set x [string trimleft [set $v] 0]; if {$x eq ""} { set x 0 }; set $v $x }
                    if {$ht < 20 || $ht > 45} { return [err $c 400 "heat out of range: $ln"] }
                    set heatline "#heat $hon $ht"
                    continue
                }
                if {[regexp {^#tauto ([01]) ([012])( ([0-9]{1,3}))?$} $ln -> taon tapre - tast]} {
                    if {$tast eq ""} { set tast 0 }
                    if {$tast != 0 && ($tast < 80 || $tast > 700)} { return [err $c 400 "tauto stress out of range: $ln"] }
                    set tauline "#tauto $taon $tapre $tast"
                    continue
                }
                if {[regexp {^#wait ([01]) ([01]) ([0-9]+\.?[0-9]*) ([0-9]+\.?[0-9]*) ([0-9]+\.?[0-9]*) ([01]) ([01]) ([0-9]+\.?[0-9]*)$} $ln -> dw wh wg ww wm db wt wmax]} {
                    if {$wg < 0.05 || $wg > 30 || $ww < 0.3 || $ww > 600 || $wm < 0.3 || $wmax < 2 || $wmax > 300} { return [err $c 400 "wait out of range: $ln"] }
                    lappend manlines $ln
                    continue
                }
                if {[regexp {^#wearly ([0-9]{1,3}) ([0-9]+\.?[0-9]*) ([0-9]+\.?[0-9]*) ([0-9]+\.?[0-9]*)$} $ln -> wen weg wem wemx]} {
                    if {$wen > 999 || $weg < 0.05 || $weg > 30 || $wem < 0.3 || $wem > 60 || $wemx < 2 || $wemx > 300} { return [err $c 400 "wearly out of range: $ln"] }
                    lappend manlines $ln
                    continue
                }
                if {[regexp {^#tilt ([0-9][0-9 ]*[0-9])$} $ln -> tv]} {
                    if {![valid_tilt [split $tv " "]]} { return [err $c 400 "bad tilt values: $ln"] }
                    lappend manlines $ln
                    continue
                }
                if {[regexp {^#dl ([01]) ([0-9]{3,5})( ([01])( ([01]))?)?$} $ln -> dlo dll - dlas - dlsuc]} {
                    if {$dll < 100 || $dll > 20000} { return [err $c 400 "dl out of range: $ln"] }
                    lappend manlines $ln
                    continue
                }
                if {[regexp {^#peel set ([01]) ([0-9]{2,3}) ([0-9]{1,3}) ([0-9]{1,2}(\.[0-9])?) ([0-9]{1,2}(\.[0-9])?) ([01])( ([01]))?$} $ln -> pon pmin_deg pbl pwin - pgrad - pvis - psnap]} {
                    if {$pmin_deg < 40 || $pmin_deg > 130 || $pbl < 0 || $pbl > 999 || $pwin < 0 || $pwin > 40 || $pgrad < 10 || $pgrad > 80} { return [err $c 400 "peel out of range: $ln"] }
                    lappend manlines $ln
                    continue
                }
                if {[regexp {^#man ([01]) ([0-9]{1,2}) ([01]) ([01]) ([01]) ([0-9]{1,4}) ([01]) ([0-9]{2,3}) ([01]) ([01]) ([0-9]{2}) ([0-9]{1,2})$} $ln -> mra mrr mdwr mdwa mdws mrsq mdlsm mdlst mdln mdlaw mdlm mdlr]} {
                    if {$mrr > 10 || ($mrsq != 0 && ($mrsq < 1500 || $mrsq > 6000)) || $mdlst < 80 || $mdlst > 700 || $mdlm < 10 || $mdlm > 40 || $mdlr < 4 || $mdlr > 15} { return [err $c 400 "man out of range: $ln"] }
                    lappend manlines $ln
                    continue
                }
                set buv ""
                if {[regexp {^([0-9]{1,4}) ([0-9]{1,5}) ([0-9]{1,5}) ([0-9]{1,6}) ([0-9]{1,6}) ([0-9]{1,3}) (-|[0-9]{1,2}) (-|[0-9]{1,2})( ([0-9]{1,3}))?$} $ln -> um b n wb wn uv botn trn _ buv]} {
                } elseif {[regexp {^([0-9]{1,4}) ([0-9]{1,5}) ([0-9]{1,5}) ([0-9]{1,6}) ([0-9]{1,6}) ([0-9]{1,3})$} $ln -> um b n wb wn uv]} {
                    set botn "-"; set trn "-"
                } elseif {[regexp {^([0-9]{1,4}) ([0-9]{1,5}) ([0-9]{1,5}) ([0-9]{1,6}) ([0-9]{1,6})$} $ln -> um b n wb wn]} {
                    set uv 0; set botn "-"; set trn "-"
                } elseif {[regexp {^([0-9]{1,4}) ([0-9]{1,5}) ([0-9]{1,5})$} $ln -> um b n]} {
                    set wb 0; set wn 0; set uv 0; set botn "-"; set trn "-"
                } else {
                    return [err $c 400 "bad row: $ln"]
                }
                if {$buv eq ""} { set buv $uv }
                foreach v {um b n wb wn uv buv} { set x [string trimleft [set $v] 0]; if {$x eq ""} { set x 0 }; set $v $x }
                foreach v {botn trn} {
                    if {[set $v] ne "-"} {
                        set x [string trimleft [set $v] 0]; if {$x eq ""} { set x 0 }; set $v $x
                    }
                }
                if {$um < 1 || $um > 2000 || $b > 60000 || $n > 60000 || $wb > 900000 || $wn > 900000 || ($uv != 0 && ($uv < 30 || $uv > 100)) || ($buv != 0 && ($buv < 30 || $buv > 100)) || ($botn ne "-" && ($botn < 1 || $botn > 20)) || ($trn ne "-" && ($trn < 0 || $trn > 30))} { return [err $c 400 "row out of range: $ln"] }
                if {$um in $seen} { return [err $c 400 "thickness $um um twice"] }
                lappend seen $um
                if {$buv != $uv} {
                    lappend rows "$um $b $n $wb $wn $uv $botn $trn $buv"
                } elseif {$botn eq "-" && $trn eq "-"} {
                    lappend rows "$um $b $n $wb $wn $uv"
                } else {
                    lappend rows "$um $b $n $wb $wn $uv $botn $trn"
                }
            }
            if {[llength $rows] < 1 || [llength $rows] > 16} { return [err $c 400 "1 to 16 rows"] }
            if {$efcline ne ""} { lappend rows $efcline }
            if {$xyline ne ""} { lappend rows $xyline }
            if {$heatline ne ""} { lappend rows $heatline }
            if {$tauline ne ""} { lappend rows $tauline }
            foreach ml $manlines { lappend rows $ml }
            file mkdir $csvdir/resins
            set f [open $csvdir/resins/.tmp w]
            puts $f [join $rows \n]
            close $f
            file rename -force $csvdir/resins/.tmp $csvdir/resins/$name.txt
            log "resin profile $name: [llength $rows] rows"
            reply $c 200 {{"ok":true}}
        }
        "POST /api/resindel" {
            set name [string trim $body]
            if {![valid_profile $name]} { return [err $c 400 "bad resin name"] }
            file delete $csvdir/resins/$name.txt
            log "resin profile $name: deleted"
            reply $c 200 {{"ok":true}}
        }
        "POST /api/slowdel" {
            set name [string trim $body]
            if {![valid_stem $name]} { return [err $c 400 "bad file name"] }
            file delete $csvdir/layertilt/$name.txt
            log "slow layers $name: deleted"
            reply $c 200 {{"ok":true}}
        }
        "POST /api/fprof" {
            set i [string first \n $body]
            set name [string trimright [string range $body 0 $i-1] \r]
            set prof [string trim [string range $body $i+1 end]]
            if {$i < 0 || ![valid_stem $name] || ($prof ne "" && ![valid_profile $prof] && $prof ne "Standard")} { return [err $c 400 "bad file or profile name"] }
            file mkdir $csvdir/fileprofile
            if {$prof eq ""} {
                file delete $csvdir/fileprofile/$name.txt
            } else {
                set f [open $csvdir/fileprofile/.tmp w]
                puts $f $prof
                close $f
                file rename -force $csvdir/fileprofile/.tmp $csvdir/fileprofile/$name.txt
            }
            log "file profile $name: [expr {$prof eq "" ? "none" : $prof}]"
            reply $c 200 {{"ok":true}}
        }
        "POST /api/profdel" {
            set name [string trim $body]
            if {![valid_profile $name]} { return [err $c 400 "bad profile name"] }
            file delete $csvdir/profiles/$name.txt
            if {[file isdirectory $csvdir/fileprofile]} {
                foreach f [glob -nocomplain -directory $csvdir/fileprofile *.txt] {
                    if {![catch {set h [open $f]; set v [string trim [read $h]]; close $h}] && $v eq $name} { file delete $f }
                }
            }
            log "profile $name: deleted"
            reply $c 200 {{"ok":true}}
        }
        "POST /api/machine" {
            set lines [split [string trim $body] \n]
            set label [string trim [lindex $lines 0]]
            set pairs {}
            foreach l [lrange $lines 1 end] {
                set l [string trim $l]
                if {$l eq ""} continue
                if {![regexp {^([a-z_]+) (-?[0-9]+)$} $l -> k v] || ![dict exists $mach_keys $k]} {
                    return [err $c 400 "bad setting line"]
                }
                lassign [dict get $mach_keys $k] lo hi
                if {$v < $lo || $v > $hi} { return [err $c 400 "$k outside $lo..$hi"] }
                lappend pairs $k $v
            }
            if {[llength $pairs] == 0 || [llength $pairs] > 80} { return [err $c 400 "no settings"] }
            lassign [mach_read $mfile] ok json crc
            if {!$ok} { return [err $c 400 "the saved settings file is not valid, nothing written"] }
            if {[catch {mach_patch $json $pairs} njson]} { return [err $c 400 $njson] }
            set bak [mach_backup $label]
            set tmp [file dirname $mfile]/.machine_tmp
            if {[catch {
                mach_write $mfile $njson $tmp
                lassign [mach_read $tmp] ok2 j2 c2
            } e] || !$ok2 || $j2 ne $njson} {
                catch {file delete $tmp}
                return [err $c 500 "check after writing failed, nothing changed"]
            }
            file rename -force $tmp $mfile
            log "machine settings: [expr {[llength $pairs] / 2}] changed ($pairs), backup $bak"
            reply $c 200 "{\"ok\":true,\"n\":[expr {[llength $pairs] / 2}],\"backup\":\"$bak\"}"
        }
        "POST /api/machine/restore" {
            set name [string trim $body]
            if {![regexp {^[0-9]{8}_[0-9]{6}_[A-Za-z0-9_-]{0,40}\.bin$} $name]} { return [err $c 400 "bad backup name"] }
            lassign [mach_read $mbakdir/$name] ok json crc
            if {!$ok} { return [err $c 400 "that backup is not valid"] }
            set bak [mach_backup before_restore]
            set tmp [file dirname $mfile]/.machine_tmp
            file copy -force $mbakdir/$name $tmp
            lassign [mach_read $tmp] ok2 j2 c2
            if {!$ok2} { catch {file delete $tmp}; return [err $c 500 "check after copying failed, nothing changed"] }
            file rename -force $tmp $mfile
            log "machine settings: restored $name (before: $bak)"
            reply $c 200 "{\"ok\":true,\"backup\":\"$bak\"}"
        }
        "POST /api/machine/delete" {
            set name [string trim $body]
            if {![regexp {^[0-9]{8}_[0-9]{6}_[A-Za-z0-9_-]{0,40}\.bin$} $name]} { return [err $c 400 "bad backup name"] }
            if {![file isfile $mbakdir/$name]} { return [err $c 404 "no such backup"] }
            file delete $mbakdir/$name
            log "machine settings: deleted backup $name"
            reply $c 200 "{\"ok\":true}"
        }
        "POST /api/wtdel" {
            set running ""
            catch {
                set f [open $livedir/live.json]
                set txt [$f read]
                $f close
                regexp {"wt":\{"st":1,.*?"file":"([^"]*)"} $txt -> running
            }
            set n 0
            set skipped {}
            foreach l [split $body \n] {
                set name [string trim $l]
                if {$name eq ""} continue
                if {![regexp {^waittest_[0-9]\.[0-9]{3}mm_(boot[0-9]+|[0-9]{8}_[0-9]{6})\.csv$} $name] || $name eq $running} {
                    lappend skipped $name
                    continue
                }
                file delete $csvdir/waittest/$name
                incr n
            }
            log "wait test logs deleted: $n, skipped: [llength $skipped]"
            reply $c 200 "{\"ok\":true,\"deleted\":$n,\"skipped\":[llength $skipped]}"
        }
        "POST /api/logdel" {
            set running ""
            catch {
                set f [open $livedir/live.json]
                set txt [$f read]
                $f close
                regexp {"job":\{"active":1,"phase":"[^"]*","layer":-?[0-9]+,"csv":"([^"]*)"} $txt -> running
            }
            set n 0
            set skipped {}
            foreach l [split $body \n] {
                set name [string trim $l]
                if {$name eq ""} continue
                if {![regexp {^(boot[0-9]+|[0-9]{8}_[0-9]{6})_[A-Za-z0-9_.-]+\.csv(\.gz)?$} $name] || $name eq $running} {
                    lappend skipped $name
                    continue
                }
                regsub {\.csv(\.gz)?$} $name {} stem
                file delete $csvdir/$name
                file delete $csvdir/$stem.csv
                file delete $csvdir/$stem.csv.gz
                file delete $csvdir/$stem.txt
                file delete $csvdir/$stem.peel.csv
                file delete $csvdir/$stem.peel.csv.gz
                file delete $csvdir/$stem.h264
                file delete /media/mmcblk0p3/.timelapse/$stem.h264
                incr n
            }
            log "job logs deleted: $n, skipped: [llength $skipped]"
            reply $c 200 "{\"ok\":true,\"deleted\":$n,\"skipped\":[llength $skipped]}"
        }
        "POST /api/tldel" {
            set running ""
            catch {
                set f [open $livedir/live.json]
                set txt [$f read]
                $f close
                regexp {"job":\{"active":1,"phase":"[^"]*","layer":-?[0-9]+,"csv":"([^"]*)"} $txt -> running
            }
            set n 0
            set skipped {}
            foreach l [split $body \n] {
                set name [string trim $l]
                if {$name eq ""} continue
                if {![regexp {^(boot[0-9]+|[0-9]{8}_[0-9]{6})_[A-Za-z0-9_.-]+\.csv(\.gz)?$} $name] || $name eq $running} {
                    lappend skipped $name
                    continue
                }
                regsub {\.csv(\.gz)?$} $name {} stem
                set had 0
                foreach fn [list $csvdir/$stem.h264 /media/mmcblk0p3/.timelapse/$stem.h264] {
                    if {[file exists $fn]} { file delete $fn; set had 1 }
                }
                incr n $had
            }
            log "timelapses deleted: $n, skipped: [llength $skipped]"
            reply $c 200 "{\"ok\":true,\"deleted\":$n,\"skipped\":[llength $skipped]}"
        }
        "POST /api/clock" {
            set t [string trim $body]
            set tz ""
            if {![regexp {^(20[0-9][0-9])-([01][0-9])-([0-3][0-9]) ([0-2][0-9]):([0-5][0-9]):([0-5][0-9])(?:\s+(-?[0-9]+))?$} $t -> y mo d h mi se tz] ||
                $y < 2024 || $y > 2039 || $mo < 1 || $mo > 12 || $d < 1 || $d > 31 || $h > 23} {
                return [err $c 400 "bad time"]
            }
            set dt "$y-$mo-$d $h:$mi:$se"
            set cur [clock seconds]
            set unset [expr {$cur < 1577836800}]
            set logged [expr {[sess_left 1] > 0}]
            if {!$unset && !$logged} {
                return [reply $c 200 {{"ok":true,"set":false}}]
            }
            set tz_changed 0
            if {$tz ne "" && $tz >= -720 && $tz <= 840} {
                set tzfile "$moddir/tz_min"
                if {$logged || ![file exists $tzfile]} {
                    set oldtz ""
                    catch { set f [open $tzfile r]; set oldtz [string trim [read $f]]; close $f }
                    if {$oldtz ne $tz} {
                        catch { set f [open $tzfile w]; puts $f $tz; close $f; set tz_changed 1 }
                    }
                }
            }
            set new_s 0
            catch { set new_s [clock scan $dt -format {%Y-%m-%d %H:%M:%S} -gmt 1] }
            if {!$unset && !($tz ne "" && $tz != 0 && abs($new_s - $cur) > 120)} {
                return [reply $c 200 [expr {$tz_changed ? {{"ok":true,"set":false,"tz":true}} : {{"ok":true,"set":false}}}]]
            }
            if {[catch {exec date -u -s $dt}]} { return [err $c 500 "could not set the clock"] }
            log "clock set from the browser: $dt (tz=${tz}m)"
            reply $c 200 {{"ok":true,"set":true}}
        }
        "POST /api/calib" {
            if {![regexp {(^|&)k=(-?[0-9.]+)(&|$)} $query -> - k] || ![valid_k $k]} {
                return [err $c 400 "bad k"]
            }
            set plate ""
            if {[regexp {(^|&)plate=([^&]+)(&|$)} $query -> - plate]} {
                if {![valid_plate $plate]} {
                    return [err $c 400 "bad plate weight"]
                }
            }
            file mkdir $csvdir
            catch {file delete $csvdir/CAL_SKIP}
            set f [open $csvdir/calibration.log a]
            $f puts "[clock format [clock seconds] -format {%Y-%m-%d %H:%M:%S} -gmt 1] k=$k[expr {$plate ne "" ? " plate=$plate" : ""}] [string map {\n { } \r {}} $body]"
            $f close
            set kcmd [expr {$plate ne "" ? "k $k $plate" : "k $k"}]
            reply $c 200 "{\"ok\":true,\"id\":\"[send_cmd $kcmd]\"}"
        }
        "POST /api/calskip" {
            if {[shadow_is_locked]} { return [err $c 403 "first-time password setup required"] }
            set logged [expr {[sess_left 1] > 0}]
            set v [string trim $body]
            if {$v eq ""} { set v "1" }
            if {$v ne "0" && $v ne "1"} { return [err $c 400 "expected 0 or 1"] }
            if {!$logged} {
                if {$v ne "1" || [file exists $csvdir/K] || [file exists $csvdir/CAL_SKIP]} {
                    return [reply $c 200 {{"ok":true,"skipped":false}}]
                }
            }
            file mkdir $csvdir
            if {$v eq "1"} {
                set f [open $csvdir/CAL_SKIP w]
                $f close
            } else {
                catch {file delete $csvdir/CAL_SKIP}
            }
            reply $c 200 "{\"ok\":true,\"skipped\":true,\"id\":\"[send_cmd "calskip $v"]\"}"
        }
        default {
            if {$path in {/ /index.html /api/ping /api/popup /api/popup/dismiss /api/stm32_bl.bin /api/diag /api/pfile /api/file_meta /api/lumen/sizes /api/lumen/inspect /api/lumen/prev /api/lumen/proxy /api/telnet /api/ssh /api/cloud /api/cfw/info /api/cfw/stage /api/cfw/apply /api/cfw/clear /api/config/backup /api/config/stage /api/config/apply /api/config/clear /api/gauge/info /api/gauge/mode /api/gauge/notice/ack /api/stock/check /api/stock/restore /api/password /api/setup_password /api/cmd /api/calib /api/calskip /api/slow /api/slowdel /api/resin /api/resindel /api/fprof /api/profdel /api/flex /api/zmotion /api/machine /api/machine/restore /api/machine/delete /api/logdel /api/tldel /api/clock}} {
                err $c 405 "method not allowed"
            } else {
                err $c 404 "not found"
            }
        }
    }
}

# non-blocking reads (a browser may open a connection and send nothing for a while);
# a request is handled once its headers and body are complete, then the connection closes
proc drop {c} {
    global buf tmr ext peer_ip active_conns
    if {[info exists peer_ip($c)]} {
        unset peer_ip($c)
        if {$active_conns > 0} { incr active_conns -1 }
    }
    catch {if {[info exists tmr($c)]} { after cancel $tmr($c); unset tmr($c) }}
    catch {$c close}
    catch {unset buf($c)}
    catch {unset ext($c)}
}

proc on_read {c} {
    global buf tmr ext peer_ip req_tok req_cors req_ip
    if {[catch {$c read} d] || ($d eq "" && [$c eof])} { return [drop $c] }
    append buf($c) $d
    set r $buf($c)
    set i [string first "\r\n\r\n" $r]
    if {$i < 0} {
        if {[string length $r] > 16384} { drop $c }
        return
    }
    set head [split [string range $r 0 $i-1] \n]
    set reqline [string trimright [lindex $head 0] \r]
    set method ""
    set path ""
    set query ""
    set req_ok [regexp {^([A-Z]+) ([^ ?]*)(\?([^ ]*))? HTTP/1\.[01]$} $reqline -> method path - query]
    set len 0
    set host_raw ""
    set host_cnt 0
    set origin ""
    set origin_cnt 0
    set req_tok ""
    set req_cors ""
    set req_ip [expr {[info exists peer_ip($c)] ? $peer_ip($c) : "unknown"}]
    foreach h [lrange $head 1 end] {
        set hl [string trimright $h "\r"]
        regexp -nocase {^x-sg-token: *([0-9a-f]{32})} $hl -> req_tok
        regexp -nocase {^content-length: *([0-9]+)} $hl -> len
        if {[regexp -nocase {^host:(.*)$} $hl -> rh]} {
            incr host_cnt
            set host_raw [string trim $rh]
        }
        if {[regexp -nocase {^origin:(.*)$} $hl -> ro]} {
            incr origin_cnt
            set origin [string trim $ro]
        }
    }
    if {$origin_cnt > 1} { set origin "" }
    set host [expr {$host_cnt == 1 ? [parse_host_hdr $host_raw] : ""}]
    set host_ok [expr {$host ne "" && [valid_host $host]}]
    if {$host_ok && [valid_origin $origin $host]} { set req_cors $origin }
    set is_stage [expr {$req_ok && $method eq "POST" && ($path eq "/api/cfw/stage" || $path eq "/api/config/stage")}]
    set stage_auth [expr {$is_stage && $host_ok && [valid_origin $origin $host] && [sess_left 0] > 0}]
    set maxlen [expr {$stage_auth ? 4194304 : 8192}]
    if {$maxlen > 8192 && ![info exists ext($c)]} {
        set ext($c) 1
        catch {if {[info exists tmr($c)]} { after cancel $tmr($c) }}
        set tmr($c) [after 60000 [list drop $c]]
    }
    set early_reject [expr {$is_stage && $host_ok && $len > 8192 && !$stage_auth}]
    if {!$early_reject && $req_ok && $host_ok && $len <= $maxlen && [string length $r] < $i + 4 + $len} { return }
    $c readable {}
    $c ndelay 0
    if {[catch {
        if {!$req_ok} {
            err $c 400 "bad request"
        } elseif {$host eq ""} {
            err $c 400 "bad Host header"
        } elseif {!$host_ok} {
            log "rejected untrusted Host: $host"
            err $c 403 "untrusted Host header"
        } elseif {$early_reject} {
            if {![sess_left 0]} {
                err $c 401 "login required"
            } else {
                err $c 403 "open the printer dashboard to upload"
            }
        } elseif {$len > $maxlen} {
            err $c 413 "body too large"
        } else {
            handle $c $method $path $query $host [string range $r $i+4 [expr {$i + 3 + $len}]] $origin
        }
    } e]} { log "error: $e" }
    drop $c
}

proc accept {srv} {
    global tmr peer_ip active_conns
    set peer ""
    if {[catch {$srv accept peer} c]} {
        if {[catch {$srv accept} c]} { return }
        catch {set peer [$c peername]}
    }
    if {$active_conns >= 16} {
        catch {$c close}
        return
    }
    incr active_conns
    set ip "unknown"
    if {[regexp {^([^: ]+)} $peer -> p]} { set ip $p }
    set peer_ip($c) $ip
    $c ndelay 1
    $c readable [list on_read $c]
    set tmr($c) [after 10000 [list drop $c]]
}

# Local headless SDCP v3 WebSocket client (127.0.0.1:3030) for on-printer Auto-Pause (Cmd 129) / Stop (Cmd 130).
# Uses RFC 6455 client-masked text frames with 7-bit-safe mask bytes (0x37 0x5a 0x2c 0x61) so ASCII JSON stays single-byte.
proc ws_pack_text {msg} {
    set n [string bytelength $msg]
    set hdr ""
    pack hdr 0x81 -intbe 8 0
    if {$n < 126} {
        pack hdr [expr {0x80 | $n}] -intbe 8 8
        pack hdr 0x375a2c61 -intbe 32 16
    } else {
        pack hdr 0xfe -intbe 8 8
        pack hdr $n -intbe 16 16
        pack hdr 0x375a2c61 -intbe 32 32
    }
    set mk {55 90 44 97}
    set body ""
    for {set i 0} {$i < $n} {incr i} {
        scan [string index $msg $i] %c ch
        append body [format %c [expr {$ch ^ [lindex $mk [expr {$i & 3}]]}]]
    }
    return "${hdr}${body}"
}

# Only an explicit zero Ack in the response to our command confirms delivery.
# A matching id can arrive before the Ack in a partial socket read.
proc sdcp_command_ack {buf} {
    foreach frame [split $buf "\x81"] {
        if {[string first "sg000000000000000000000000000002" $frame] < 0} continue
        if {[regexp {"Ack"\s*:\s*(-?[0-9]+)\s*[,\}]} $frame -> ack]} { return $ack }
    }
    return ""
}

proc sdcp_job_active {start} {
    global livedir
    if {[catch {
        set f [open [file join $livedir live.json] r]
        set data [read $f]
        close $f
    }]} { return -1 }
    return [expr {[regexp {"job":\{"active":1,.*"start":([0-9]+),"log":} $data -> current] && $current eq $start}]
}

proc det_pause_failed {job ly} {
    global livedir
    if {[catch {
        set tmp [file join $livedir det_pause.tmp]
        set f [open $tmp w]
        puts -nonewline $f "$job $ly"
        close $f
        file rename -force $tmp [file join $livedir det_pause.failed]
    } err]} { log "cannot report pause failure: $err" }
}

proc sdcp_local_cmd {cmd_num {job ""}} {
    set sdcp_port [env SGWEBD_SDCP_PORT 3030]
    set ok 0
    set err ""
    if {[catch {
        set s [socket stream 127.0.0.1:$sdcp_port]
        fconfigure $s -translation binary -buffering none
        $s ndelay 1
        set req "GET /websocket HTTP/1.1\r\nHost: 127.0.0.1:$sdcp_port\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: c2d3ZWJkYXV0b3BhdXNlMQ==\r\nSec-WebSocket-Version: 13\r\n\r\n"
        $s puts -nonewline $req
        set buf ""
        for {set t 0} {$t < 40} {incr t} {
            set d ""
            catch { set d [$s read] }
            if {$d ne ""} { append buf $d }
            if {[string first "\r\n\r\n" $buf] >= 0} break
            after 25
        }
        if {[string first " 101 " $buf] < 0} {
            error "ws upgrade failed"
        }
        set ts [clock seconds]
        set q0 "{\"Id\":\"\",\"Data\":{\"Cmd\":0,\"Data\":{},\"RequestID\":\"sg000000000000000000000000000001\",\"MainboardID\":\"\",\"TimeStamp\":$ts,\"From\":0},\"Topic\":\"sdcp/request/\"}"
        $s puts -nonewline [ws_pack_text $q0]
        set mb ""
        set rbuf ""
        for {set t 0} {$t < 60} {incr t} {
            set d ""
            catch { set d [$s read] }
            if {$d ne ""} { append rbuf $d }
            # Strip NUL bytes from 16-bit WS frame headers (\x81\x7e\x00\xNN) so Jim regexp scans the JSON payload
            set rtxt [string map [list "\x00" ""] $rbuf]
            if {[regexp {"MainboardID"\s*:\s*"([A-Za-z0-9_-]+)"} $rtxt -> mb]} break
            after 25
        }
        if {$mb eq ""} {
            error "MainboardID timeout"
        }
        set ts [clock seconds]
        set q1 "{\"Id\":\"\",\"Data\":{\"Cmd\":$cmd_num,\"Data\":{},\"RequestID\":\"sg000000000000000000000000000002\",\"MainboardID\":\"$mb\",\"TimeStamp\":$ts,\"From\":0},\"Topic\":\"sdcp/request/$mb\"}"
        if {$job ne "" && [sdcp_job_active $job] != 1} { error "print changed or unavailable" }
        $s puts -nonewline [ws_pack_text $q1]
        set abuf ""
        set got_ack 0
        for {set t 0} {$t < 40} {incr t} {
            set d ""
            catch { set d [$s read] }
            if {$d ne ""} { append abuf $d }
            set atxt [string map [list "\x00" ""] $abuf]
            set ack_v [sdcp_command_ack $atxt]
            if {$ack_v ne ""} {
                if {$ack_v != 0} { error "SDCP Ack=$ack_v" }
                set got_ack 1
                break
            }
            after 25
        }
        if {!$got_ack} {
            error "SDCP Ack timeout"
        }
        catch {$s close}
        set ok 1
    } err]} {
        catch {$s close}
        log "sdcp_local_cmd $cmd_num failed: $err"
        return 0
    }
    log "sdcp_local_cmd $cmd_num sent (ok=$ok)"
    return $ok
}

set sdcp_act_last ""
set sdcp_act_tries 0
proc sdcp_action_poll {} {
    global livedir sdcp_act_last sdcp_act_tries
    set reqf [file join $livedir sdcp_action.req]
    set det [expr {![file isfile $reqf]}]
    if {$det} { set reqf [file join $livedir det_pause.req] }
    if {[file isfile $reqf]} {
        set txt ""
        catch {
            set f [open $reqf r]
            set txt [string trim [read $f]]
            close $f
        }
        if {$txt ne $sdcp_act_last} {
            set sdcp_act_last $txt
            set sdcp_act_tries 0
        }
        if {[regexp {^(pause|stop) ([0-9]{1,6})( ([A-Za-z0-9_.-]{1,32}))?( ([0-9]{1,12}))?( ([0-9]{1,12}))?$} $txt -> act ly - rn - rts - job]} {
            set now [clock seconds]
            set active 1
            if {$det} { set active [sdcp_job_active $job] }
            if {($det && ($act ne "pause" || $job eq "" || $rts eq "" || $active == 0)) ||
                ($rts ne "" && ($now - $rts > 60 || $rts - $now > 60))} {
                log "ignoring stale sdcp_action ($act L$ly $rn)"
                if {$det && $job ne ""} { det_pause_failed $job $ly }
                catch { file delete $reqf }
                set sdcp_act_last ""
                set sdcp_act_tries 0
            } else {
                set cnum [expr {$act eq "pause" ? 129 : 130}]
                incr sdcp_act_tries
                log "$act requested at L$ly ($rn) attempt $sdcp_act_tries/5"
                set sent 0
                if {$active == 1} { set sent [sdcp_local_cmd $cnum $job] }
                if {$sent || $sdcp_act_tries >= 5} {
                    if {!$sent} {
                        if {$det} { det_pause_failed $job $ly }
                        log "sdcp_action $act L$ly ($rn) failed after $sdcp_act_tries attempts"
                    }
                    catch { file delete $reqf }
                    set sdcp_act_last ""
                    set sdcp_act_tries 0
                }
            }
        } else {
            catch { file delete $reqf }
            set sdcp_act_last ""
            set sdcp_act_tries 0
        }
    } else {
        set sdcp_act_last ""
        set sdcp_act_tries 0
    }
    after 1000 sdcp_action_poll
}

proc u32_to_f32 {u} {
    set s [expr {($u >> 31) & 1}]
    set e [expr {($u >> 23) & 0xff}]
    set m [expr {$u & 0x7fffff}]
    if {$e == 0 || $e == 255} { return 0.0 }
    set exp [expr {$e - 127 - 23}]
    set val [expr {8388608.0 + $m}]
    while {$exp > 0} { set val [expr {$val * 2.0}]; incr exp -1 }
    while {$exp < 0} { set val [expr {$val / 2.0}]; incr exp }
    if {$s} { set val [expr {-$val}] }
    return $val
}
proc file_lh_um {fp} {
    if {[regexp -nocase {\.lumen$} $fp]} {
        if {![file executable /customer/mod/sglumen]} { return 0 }
        if {[catch {exec /customer/mod/sglumen inspect $fp} out]} { return 0 }
        if {[regexp {"lh_um"\s*:\s*([0-9]+)} $out -> um] && $um >= 5 && $um <= 500} {
            return $um
        }
        return 0
    }
    set sz 0
    catch { set sz [file size $fp] }
    if {[catch {set fh [open $fp r]}]} { return 0 }
    catch { fconfigure $fh -translation binary }
    set u 0
    catch {
        if {[regexp -nocase {\.goo$} $fp] && $sz >= 195336} {
            set hdr [read $fh 12]
            if {[string bytelength $hdr] == 12 &&
                [unpack $hdr -uintbe 0 32] == 0x56332e30 &&
                [unpack $hdr -uintle 32 32] == 7 &&
                [unpack $hdr -uintbe 64 32] == 0x444c5000} {
                seek $fh 195332
                set b [read $fh 4]
                if {[string bytelength $b] == 4} { set u [unpack $b -uintbe 0 32] }
            }
        } elseif {[regexp -nocase {\.ctb$} $fp] && $sz >= 36} {
            set hdr [read $fh 20]
            if {[string bytelength $hdr] == 20} {
                set mg [unpack $hdr -uintle 0 32]
                set enc_v5 [expr {$mg == 0x12fd0107 && [unpack $hdr -uintle 64 32] == 0x30 && [unpack $hdr -uintle 128 32] >= 5}]
                if {!$enc_v5 && ($mg == 0x12fd0086 || $mg == 0x12fd0106 || $mg == 0x12fd0107)} {
                    seek $fh 32
                    set b [read $fh 4]
                    if {[string bytelength $b] == 4} { set u [unpack $b -uintle 0 32] }
                }
            }
        }
    }
    catch { close $fh }
    if {$u == 0} { return 0 }
    set um [expr {int([u32_to_f32 $u] * 1000.0 + 0.5)}]
    if {$um >= 5 && $um <= 500} { return $um }
    return 0
}
proc lumen_machine_name {} {
    if {[file exists /customer/mod/TARGET]} {
        set txt ""
        catch {
            set fh [open /customer/mod/TARGET r]
            set txt [$fh read]
            $fh close
        }
        if {[regexp {TARGET_ID=m5u_} $txt]} { return "Elegoo Mars 5 Ultra" }
        if {[regexp {TARGET_ID=s4u16k_} $txt]} { return "Elegoo Saturn 4 Ultra 16K" }
    }
    return "Elegoo Saturn 4 Ultra"
}

proc lumen_resolve_path {p} {
    set p [string trim $p]
    if {$p eq "" || [string first ".." $p] >= 0 || [string first "\\" $p] >= 0} { return "" }
    if {![regexp -nocase {\.lumen$} $p]} { return "" }
    if {[string match "/media/mmcblk0p3/*" $p] || [regexp {^/media/sd[a-z0-9]+/} $p]} {
        return $p
    }
    if {[string first "/" $p] < 0} {
        return "/media/mmcblk0p3/$p"
    }
    return ""
}

# Virtual .goo proxies now live purely in RAM (/tmp/sgweb/vgoo/) via libsgtap.so;
# no background disk proxy watcher is needed.
proc lumen_watch_poll {} {}

ensure_www 1
foreach port $ports {
    set srv [socket stream.server 0.0.0.0:$port]
    $srv readable [list accept $srv]
    log "sgwebd listening on $port"
}
after 1000 sdcp_action_poll
after 3000 lumen_watch_poll
vwait forever
