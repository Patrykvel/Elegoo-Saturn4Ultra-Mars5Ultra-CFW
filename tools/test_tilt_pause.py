"""Run the real Auto-Pause queue in Jim Tcl with a mock SDCP transport."""

from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

SGWEBD = Path(__file__).resolve().parents[1] / "mods/customer/mod/sgwebd.tcl"


@unittest.skipUnless(shutil.which("jimsh"), "requires Jim Tcl")
class TiltPauseTest(unittest.TestCase):
    def test_delivery(self):
        src = SGWEBD.read_text()
        start = src.index("proc sdcp_command_ack ")
        procs = src[start:src.index("\nensure_www 1", start)]
        with tempfile.TemporaryDirectory() as tmp:
            script = Path(tmp) / "test.tcl"
            script.write_text(procs + r'''
proc assert {x} {if {![uplevel 1 [list expr $x]]} {error "failed test $x"}}
set id sg000000000000000000000000000002
assert {[sdcp_command_ack "hello $id"] eq ""}
assert {[sdcp_command_ack "hello $id \"Ack\":0,"] eq "0"}
assert {[sdcp_command_ack "hello $id \"Ack\":17,"] eq "17"}
assert {[sdcp_command_ack "hello $id \"Ack\":0"] eq ""}
assert {[sdcp_command_ack "\"Ack\":0,\x81hello $id"] eq ""}
set livedir [pwd]
proc put {path value} {set f [open $path w]; puts $f $value; close $f}
proc log {text} {}
rename sdcp_local_cmd local_orig
proc sdcp_local_cmd {num job} {global attempts; lappend attempts $num; return 0}
set attempts {}
put det_pause.req "pause 381 nopeel [clock seconds] 456"
sdcp_action_poll
assert {![llength $attempts] && [file exists det_pause.req]}
put live.json { "job":{"active":1,"file":"x","start":456,"log":1} }
put sdcp_action.req "stop 0 debris [clock seconds]"
sdcp_action_poll
assert {$attempts eq "130" && [file exists det_pause.req]}
file delete sdcp_action.req
for {set i 0} {$i < 5} {incr i} {sdcp_action_poll}
assert {$attempts eq "130 129 129 129 129 129" && ![file exists det_pause.req]}
set f [open det_pause.failed r]
assert {[read $f] eq "456 381"}
close $f
put det_pause.req "pause 382 nopeel [clock seconds] 999"
sdcp_action_poll
assert {[llength $attempts] == 6 && ![file exists det_pause.req]}
put det_pause.req "pause 382 nopeel [expr {[clock seconds] - 61}] 456"
sdcp_action_poll
assert {[llength $attempts] == 6 && ![file exists det_pause.req]}
''')
            subprocess.run(["jimsh", script], cwd=tmp, check=True, timeout=10)
