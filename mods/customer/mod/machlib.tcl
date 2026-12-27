# machlib.tcl - the printer's saved machine & UI settings files (step 8.24), shared by sgwebd.tcl and machguard.tcl.
# /media/mmcblk0p1/machine_param_ref.bin = header (00 01, 0x80|k, k-1 x ff, rem) + JSON ('{' .. '}') + 00 02 02 + CRC-16/KERMIT (LE).
# /media/mmcblk0p1/ui_param_ref.bin      = header (00 03, len) + JSON ('{' .. '}') + 00 04 02 + CRC-16/KERMIT (LE).
# CRC-16/KERMIT: poly 0x1021 reflected = 0x8408, init 0, no final xor, low byte first.
# Verified on live files. Runs under the stock jimsh (Jim Tcl 0.80).
# Binary bytes are never put through a Tcl string: header and trailer are written with dd / printf.

# name {lo hi}: the settings the dashboard may change (same table as libsgtap sgmach.c and the page).
# Force limits scale by target gauge (16K UART k~100 vs 12K/M5U CS1237 k~400 -> ~1..10 kg level, ~1.5..12 kg foreign).
set _mach_is_16k 0
catch {
    set _tf [file join [file dirname [info script]] TARGET]
    if {[file exists $_tf]} {
        set _f [open $_tf r]; set _td [read $_f]; close $_f
        if {[regexp -line {^GAUGE_CS1237=([01])$} $_td -> _cs]} {
            set _mach_is_16k [expr {$_cs == 0}]
        } elseif {[regexp -line {^TARGET_ID=s4u16k_} $_td]} {
            set _mach_is_16k 1
        }
    }
}
set _lev_lim [expr {$_mach_is_16k ? {1000 10000} : {4000 40000}}]
set _for_lim [expr {$_mach_is_16k ? {1500 12000} : {6000 48000}}]
set mach_keys [list \
    i_hold {0 31}  i_run {0 31}  i_change_interval {1 31}  i_change_time {100 10000} \
    z_i_hold {0 31}  z_i_run {0 31}  sg_leveing_ths $_lev_lim  sg_foregin_triger_ths $_for_lim \
    before_n_layer_x_time_slow_mode {0 60000}  after_n_layer_x_time_slow_mode {0 60000} \
    before_n_layer_x_time_fast_mode {0 60000}  after_n_layer_x_time_fast_mode {0 60000}]
set MACH_HDR 23                           ;# only the fallback; the real length = the offset of the first '{' (mach_hdrlen)
set MACH_TRL 5

# header length of a machine settings file: the offset of the first '{' within its first 48 bytes (the header has none); 23 if not found
proc mach_hdrlen {path} {
    global MACH_HDR
    set i 0
    foreach x [split [exec od -An -tu1 -N48 $path]] {
        if {$x eq ""} continue
        if {$x == 123} { return $i }
        incr i
    }
    return $MACH_HDR
}

proc crc16k {s} {
    global crc16tab
    if {![info exists crc16tab]} {
        for {set n 0} {$n < 256} {incr n} {
            set c $n
            for {set i 0} {$i < 8} {incr i} {
                set c [expr {($c & 1) ? (($c >> 1) ^ 0x8408) : ($c >> 1)}]
            }
            lappend crc16tab $c
        }
    }
    set crc 0
    foreach ch [split $s ""] {
        scan $ch %c b
        set crc [expr {($crc >> 8) ^ [lindex $crc16tab [expr {($crc ^ $b) & 255}]]}]
    }
    return $crc
}

# -> {ok json crc_in_file}: ok 1 when header/trailer shape and the CRC are right
proc param_read {path rec_id crc_tag min_sz min_hdr} {
    global MACH_TRL
    if {![file exists $path]} { return {0 {} 0} }
    set sz [file size $path]
    if {$sz < $min_sz || $sz > 65536} { return {0 {} 0} }
    set hdr [mach_hdrlen $path]
    if {$hdr < $min_hdr || $hdr > 40 || $sz < $hdr + $MACH_TRL + 2} { return {0 {} 0} }
    set h [split [string trim [exec od -An -tu1 -N2 $path]]]
    set hb {}
    foreach x $h { if {$x ne ""} { lappend hb $x } }
    if {$hb ne $rec_id} { return {0 {} 0} }
    set n [expr {$sz - $hdr - $MACH_TRL}]
    set f [open $path r]
    $f seek $hdr
    set json [$f read $n]
    $f close
    if {[string length $json] != $n || [string index $json 0] ne "\{" || [string index $json end] ne "\}"} {
        return [list 0 {} 0]
    }
    set t [exec od -An -tu1 -j [expr {$sz - $MACH_TRL}] $path]
    set t [split [string trim $t]]
    set tr {}
    foreach x $t { if {$x ne ""} { lappend tr $x } }
    if {[llength $tr] != 5 || [lrange $tr 0 2] ne $crc_tag} { return [list 0 $json 0] }
    set crc [expr {[lindex $tr 3] + 256 * [lindex $tr 4]}]
    return [list [expr {[crc16k $json] == $crc}] $json $crc]
}

proc mach_read {path} {
    return [param_read $path {0 1} {0 2 2} 60 10]
}

# 1 = machine JSON has a sane foreign-matter guard limit (rejects 0x7fffffff / disabled guard saved to flash)
proc mach_sane {json} {
    if {[regexp {"sg_foregin_triger_ths":(-?[0-9]+)} $json - v]} {
        if {$v <= 0 || $v >= 1000000} { return 0 }
    }
    return 1
}

proc ui_read {path} {
    return [param_read $path {0 3} {0 4 2} 20 3]
}

# write header (copied from src) + json + trailer to dst
proc mach_write {src json dst} {
    set crc [crc16k $json]
    exec dd if=$src of=$dst bs=[mach_hdrlen $src] count=1 2>/dev/null
    set f [open $dst a]
    $f puts -nonewline $json
    $f close
    exec printf [format {\000\002\002\%03o\%03o} [expr {$crc & 255}] [expr {$crc >> 8}]] >> $dst
}

# apply {name value ...} to the JSON text; error if a name is not exactly once in it
proc mach_patch {json pairs} {
    foreach {k v} $pairs {
        set pat "\"$k\":(-?\[0-9\]+(\\.\[0-9\]+)?)"
        if {[regexp -all $pat $json] != 1} { error "setting $k not found in the saved file" }
        regsub $pat $json "\"$k\":$v" json
    }
    return $json
}
