#!/bin/sh
# Optional SSH server (Dropbear, port 22), only in images built with SSH=1. Used by hook.sh and sgwebd.tcl.
#   sgssh.sh start | stop | running | keys
# Starts only when /customer/mod/ssh_enable exists AND ssh/authorized_keys has a real Ed25519 public key (the placeholder of the example file is not one).
M=${MOD_DIR:-/customer/mod}
D=$M/ssh
KEY='^ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAI[A-Za-z0-9+/]{43}( |$)'
keys() { [ -f $D/authorized_keys ] && grep -cE "$KEY" $D/authorized_keys || echo 0; }
running() { pidof sgsshd >/dev/null 2>&1; }
case "$1" in
keys) keys | head -n 1 ;;
running) running ;;
stop) killall sgsshd 2>/dev/null; exit 0 ;;          # open sessions too
start)
    [ -f $M/ssh_enable ] || { echo "SSH is off"; exit 1; }
    [ "$(keys | head -n 1)" -gt 0 ] || { echo "no valid public key"; exit 1; }
    running && exit 0
    # Dropbear refuses keys that others could change
    chown 0:0 $D $D/authorized_keys && chmod 700 $D && chmod 600 $D/authorized_keys || exit 1
    # -R: the host key is made here at the first connection; -D: /root is on the read-only rootfs
    $M/sgsshd -R -D $D -P /tmp/sgsshd.pid -p 22 </dev/null >/dev/null 2>&1 || { echo "sgsshd did not start"; exit 1; }
    sleep 1
    running || { echo "sgsshd did not stay up (port 22 in use?)"; exit 1; } ;;
*) echo "usage: $0 start|stop|running|keys"; exit 2 ;;
esac
