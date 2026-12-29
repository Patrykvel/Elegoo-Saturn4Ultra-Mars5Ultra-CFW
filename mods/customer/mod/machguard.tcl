# machguard.tcl - guard for the saved machine & UI settings files (step 8.24, extended for ui_param_ref.bin & wlan_entry).
# Files: /media/mmcblk0p1/machine_param_ref.bin (shape + CRC), ui_param_ref.bin (shape + CRC),
#        machine_info.bin (size only), wlan_entry (size only).
#   (no argument)  BOOT mode, started by app0.sh BEFORE the app: any missing / empty / invalid settings file is replaced by the
#                  newest valid backup (rolling boot backups first, then p1 mirror); valid files are saved as rolling backups when
#                  changed; missing / empty machine_info.bin or wlan_entry are restored.
#   snap           (machwatch.sh, every minute) the same backup step, nothing else.
#   restore [what] put the newest valid backup back over the settings file(s), keeping the bad file as suspect_*_NNNN.bin.
#                  what: mach (default), info (mach + machine_info.bin), ui (ui_param_ref.bin), all (all guarded files).
# Backups: sglog/machine_backups/boot/b0001.bin ... & ui/u0001.bin ... (last 12 each) AND a mirror on the boot partition,
# /media/mmcblk0p1/mg/g0001.bin ..., u0001.bin ... (last 3 each) + info_last.bin + wlan_last.bin: app0.sh runs BEFORE the exfat
# module is loaded, so at boot sglog (p2) does not exist yet and only the p1 mirror can be used.
# Log: sglog/machguard.log (p1 mg/boot.log while p2 is not mounted). Kill switch: /customer/mod/machguard_disable.
# Env (tests): MACHGUARD_FILE, MACHGUARD_UI, MACHGUARD_INFO, MACHGUARD_WLAN, MACHGUARD_BAKDIR, MACHGUARD_LOG.
source [file join [file dirname [info script]] machlib.tcl]
set mfile [env MACHGUARD_FILE /media/mmcblk0p1/machine_param_ref.bin]
set ufile [env MACHGUARD_UI /media/mmcblk0p1/ui_param_ref.bin]
set ifile [env MACHGUARD_INFO /media/mmcblk0p1/machine_info.bin]
set wfile [env MACHGUARD_WLAN /media/mmcblk0p1/wlan_entry]
set bakdir [env MACHGUARD_BAKDIR /media/mmcblk0p2/sglog/machine_backups]
set logf [env MACHGUARD_LOG /media/mmcblk0p2/sglog/machguard.log]
set bootdir $bakdir/boot
set uidir $bakdir/ui
set p1dir [file dirname $mfile]/mg
set p2ok [file isdirectory [file dirname $bakdir]]     ;# sglog exists (p2 mounted)
set keep 12
set keep1 3

proc glog {m} {
    global logf p1dir p2ok
    catch {
        if {$p2ok} { set lf $logf } else {
            file mkdir $p1dir
            set lf $p1dir/boot.log
            if {[file exists $lf] && [file size $lf] > 20000} { file delete $lf }
        }
        set f [open $lf a]
        $f puts "[clock format [clock seconds] -format {%Y-%m-%d %H:%M:%S}] $m"
        $f close
    }
}
proc md5 {f} { return [string range [lindex [exec md5sum $f] 0] 0 31] }
proc fsize {f} { if {[file exists $f]} { return [file size $f] } else { return 0 } }

# atomic-ish copy: temp file in the destination folder, then rename (optional sync on restore)
proc safe_copy {src dst {do_sync 0}} {
    set tmp [file dirname $dst]/.guard_tmp
    file copy -force $src $tmp
    file rename -force $tmp $dst
    if {$do_sync} { catch {exec sync} }
}

proc roll_list {dir pre} {
    return [lsort [glob -nocomplain -directory $dir ${pre}????.bin]]
}
proc boot_list {} { global bootdir; return [roll_list $bootdir b] }
proc p1_list {} { global p1dir; return [roll_list $p1dir g] }
proc ui_list {} { global uidir; return [roll_list $uidir u] }
proc p1_ui_list {} { global p1dir; return [roll_list $p1dir u] }

# numeric "key":value pairs of the JSON text -> number of keys whose value differs
proc json_diff {a b} {
    # a key can occur several times (sub-objects): number the occurrences so that they are compared in order
    foreach {- k v} [regexp -all -inline {"([a-z_0-9]+)":(-?[0-9.]+)} $a] {
        if {![info exists ca($k)]} { set ca($k) 0 }
        set A($k#[incr ca($k)]) $v
    }
    set n 0
    foreach {- k v} [regexp -all -inline {"([a-z_0-9]+)":(-?[0-9.]+)} $b] {
        if {![info exists cb($k)]} { set cb($k) 0 }
        set key $k#[incr cb($k)]
        if {[info exists A($key)] && $A($key) != $v} { incr n }
    }
    return $n
}

# one rolling set: dir/<pre>0001.bin ... ; the (valid) settings file is added when it differs from the newest. -> saved | same
proc roll_file {src dir pre keep json reader {do_sync 0}} {
    file mkdir $dir
    set l [roll_list $dir $pre]
    set newest [lindex $l end]
    if {$newest ne "" && [md5 $newest] eq [md5 $src]} { return same }
    set nn 1
    if {$newest ne ""} { set nn [expr {[string trimleft [string range [file tail $newest] 1 4] 0] + 1}] }
    set dst $dir/[format ${pre}%04d.bin $nn]
    safe_copy $src $dst $do_sync
    set d "first backup"
    if {$newest ne ""} {
        lassign [$reader $newest] nok njson
        set d "[json_diff $njson $json] values differ from [file tail $newest]"
    }
    glog "backup $dst ([file size $dst] bytes, $d)"
    set l [roll_list $dir $pre]
    while {[llength $l] > $keep} { file delete [lindex $l 0]; set l [lrange $l 1 end] }
    if {$do_sync} { catch {exec sync} }
    return saved
}

# keep a corrupt file for the record (last 3)
proc save_suspect {src pre} {
    global bootdir p1dir p2ok
    catch {
        if {![file exists $src]} { return }
        set sd [expr {$p2ok ? $bootdir : $p1dir}]
        file mkdir $sd
        set n 1
        set plen [string length $pre]
        foreach s [lsort [glob -nocomplain -directory $sd ${pre}????.bin]] {
            set num [string trimleft [string range [file tail $s] $plen [expr {$plen + 3}]] 0]
            if {$num eq ""} { set num 0 }
            set n [expr {$num + 1}]
        }
        file copy -force $src $sd/[format ${pre}%04d.bin $n]
        set s [lsort [glob -nocomplain -directory $sd ${pre}????.bin]]
        while {[llength $s] > 3} { file delete [lindex $s 0]; set s [lrange $s 1 end] }
    }
}

# backup step for machine_param_ref.bin: the p1 mirror always (synced), the p2 set when sglog exists. -> saved | same | invalid
proc snap {} {
    global mfile keep keep1 bootdir p1dir p2ok
    lassign [mach_read $mfile] ok json
    if {!$ok || ![mach_sane $json]} { return invalid }
    set r1 [roll_file $mfile $p1dir g $keep1 $json mach_read 1]
    set r2 same
    if {$p2ok} { set r2 [roll_file $mfile $bootdir b $keep $json mach_read 0] }
    if {$r1 eq "saved" || $r2 eq "saved"} { return saved }
    return same
}

# backup step for ui_param_ref.bin: p2 rolling set every minute; p1 mirror only at boot (force_p1),
# when missing on p1, when p2 is unmounted, or at most every 30 min (synced) to avoid dirtying vfat p1 during prints.
proc snap_ui {{force_p1 0}} {
    global ufile keep keep1 uidir p1dir p2ok
    lassign [ui_read $ufile] ok json
    if {!$ok} { return invalid }
    set r2 same
    if {$p2ok} { set r2 [roll_file $ufile $uidir u $keep $json ui_read 0] }
    set do_p1 [expr {$force_p1 || !$p2ok}]
    if {!$do_p1} {
        set pl [p1_ui_list]
        if {[llength $pl] == 0} {
            set do_p1 1
        } else {
            set age [expr {[clock seconds] - [file mtime [lindex $pl end]]}]
            if {$age < 0 || $age >= 1800} { set do_p1 1 }
        }
    }
    set r1 same
    if {$do_p1} { set r1 [roll_file $ufile $p1dir u $keep1 $json ui_read 1] }
    if {$r1 eq "saved" || $r2 eq "saved"} { return saved }
    return same
}

# machine_info.bin is rewritten by the app every minute or so during a print (344 KB): the copy is refreshed at boot (force) and then at most every 30 minutes
proc snap_info {{force 0}} {
    global ifile p1dir
    if {[fsize $ifile] == 0} { return }
    file mkdir $p1dir
    set b $p1dir/info_last.bin
    if {!$force && [file exists $b]} {
        set age [expr {[clock seconds] - [file mtime $b]}]
        if {$age >= 0 && $age < 1800} { return }
    }
    if {[file exists $b] && [md5 $b] eq [md5 $ifile]} { return }
    safe_copy $ifile $b 1
    glog "backup info_last.bin ([file size $b] bytes)"
}

proc restore_info {} {
    global ifile p1dir
    set b $p1dir/info_last.bin
    if {[fsize $b] == 0} { glog "no machine_info.bin backup"; return }
    if {[catch {safe_copy $b $ifile 1} e]} { glog "restoring machine_info.bin failed: $e"; return }
    glog "restored machine_info.bin ([file size $ifile] bytes)"
}

# wlan_entry holds Wi-Fi credentials (< 1 KB): mirror on p1 (synced) and p2 when changed
proc snap_wlan {} {
    global wfile p1dir bakdir p2ok
    if {[fsize $wfile] == 0} { return }
    file mkdir $p1dir
    set b $p1dir/wlan_last.bin
    if {![file exists $b] || [md5 $b] ne [md5 $wfile]} {
        safe_copy $wfile $b 1
        glog "backup wlan_last.bin ([file size $b] bytes)"
    }
    if {$p2ok} {
        file mkdir $bakdir
        set b2 $bakdir/wlan_last.bin
        if {![file exists $b2] || [md5 $b2] ne [md5 $wfile]} {
            safe_copy $wfile $b2 0
        }
    }
}

proc restore_wlan {} {
    global wfile p1dir bakdir p2ok
    set b ""
    if {$p2ok && [fsize $bakdir/wlan_last.bin] > 0} {
        set b $bakdir/wlan_last.bin
    } elseif {[fsize $p1dir/wlan_last.bin] > 0} {
        set b $p1dir/wlan_last.bin
    }
    if {$b eq ""} { glog "no wlan_entry backup"; return 0 }
    if {[catch {safe_copy $b $wfile 1} e]} { glog "restoring wlan_entry failed: $e"; return 0 }
    glog "restored wlan_entry from $b ([file size $wfile] bytes)"
    return 1
}

# newest valid backup over machine_param_ref.bin. -> 1 when restored
proc restore_best {} {
    global mfile bakdir p2ok
    set cands {}
    if {$p2ok} { set cands [lreverse [boot_list]] }
    foreach b [lreverse [p1_list]] { lappend cands $b }
    if {$p2ok} { foreach b [lreverse [lsort [glob -nocomplain -directory $bakdir *.bin]]] { lappend cands $b } }
    foreach b $cands {
        lassign [mach_read $b] bok bjson
        if {!$bok || ![mach_sane $bjson]} { continue }
        if {[catch {safe_copy $b $mfile 1} e]} { glog "restoring [file tail $b] failed: $e"; return 0 }
        glog "restored machine_param_ref.bin from [file tail $b]"
        return 1
    }
    glog "no valid machine_param_ref.bin backup to restore"
    return 0
}

# newest valid backup over ui_param_ref.bin. -> 1 when restored
proc restore_ui {} {
    global ufile p2ok
    set cands {}
    if {$p2ok} { set cands [lreverse [ui_list]] }
    foreach b [lreverse [p1_ui_list]] { lappend cands $b }
    foreach b $cands {
        lassign [ui_read $b] bok
        if {!$bok} { continue }
        if {[catch {safe_copy $b $ufile 1} e]} { glog "restoring ui [file tail $b] failed: $e"; return 0 }
        glog "restored ui_param_ref.bin from [file tail $b]"
        return 1
    }
    glog "no valid ui_param_ref.bin backup to restore"
    return 0
}

set mode [lindex [env MACHGUARD_MODE ""] 0]
if {[info exists argv] && [llength $argv] > 0} { set mode [lindex $argv 0] }

if {$mode eq "snap"} {
    catch {snap}
    catch {snap_ui}
    catch {snap_info}
    catch {snap_wlan}
    exit 0
}

if {$mode eq "restore"} {
    set what [expr {[info exists argv] && [llength $argv] > 1 ? [lindex $argv 1] : "mach"}]
    set ok 0
    if {$what eq "ui"} {
        save_suspect $ufile suspect_ui_
        set ok [restore_ui]
    } elseif {$what eq "all"} {
        save_suspect $mfile suspect_
        if {[restore_best]} { set ok 1 }
        save_suspect $ufile suspect_ui_
        if {[restore_ui]} { set ok 1 }
        restore_info
        if {[fsize $wfile] == 0} { restore_wlan }
    } else {
        save_suspect $mfile suspect_
        set ok [restore_best]
        if {$what eq "info"} {
            restore_info
            if {[fsize $wfile] == 0} { restore_wlan }
        }
    }
    exit [expr {$ok ? 0 : 1}]
}

# BOOT mode (runs before chitu starts)
if {[fsize $wfile] == 0} {
    glog "wlan_entry is [expr {[file exists $wfile] ? {empty} : {missing}}]"
    restore_wlan
} else {
    catch {snap_wlan}
}
if {[fsize $ifile] == 0} {
    glog "machine_info.bin is [expr {[file exists $ifile] ? {empty} : {missing}}]"
    restore_info
}
if {[fsize $ufile] == 0} {
    glog "ui_param_ref.bin is [expr {[file exists $ufile] ? {empty} : {missing}}]"
    restore_ui
} else {
    lassign [ui_read $ufile] uok
    if {!$uok} {
        glog "ui_param_ref.bin is NOT valid ([file size $ufile] bytes)"
        save_suspect $ufile suspect_ui_
        restore_ui
    } else {
        set ur [catch {snap_ui 1} ue]
        if {$ur} { glog "ui backup step failed: $ue" } else { glog "boot: ui_param_ref.bin ok ($ue)" }
    }
}
if {[fsize $mfile] == 0} {
    glog "saved machine settings file is [expr {[file exists $mfile] ? {empty} : {missing}}]"
    restore_best
} else {
    lassign [mach_read $mfile] ok mjson
    if {!$ok || ![mach_sane $mjson]} {
        glog "saved machine settings file is NOT valid ([file size $mfile] bytes, ok=$ok)"
        save_suspect $mfile suspect_
        restore_best
    } else {
        set r [catch {snap} e]
        if {$r} { glog "backup step failed: $e" } else { glog "boot: settings file ok ($e)" }
        catch {snap_info 1}
    }
}
