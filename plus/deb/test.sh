#!/usr/bin/env bash
# Runs in a bare debian:trixie container
set -u; fail=0
t() { local n="$1"; shift; if "$@" > /tmp/log 2>&1; then echo "PASS $n"; else echo "FAIL $n"; tail -8 /tmp/log; fail=1; fi; }
export DEBIAN_FRONTEND=noninteractive HOME=/tmp/home XDG_CONFIG_HOME=/tmp/home/.config; mkdir -p $HOME/.config; cd /tmp
apt-get update > /dev/null
t install apt-get install -y --no-install-recommends /kicad-plus.deb
nolibs() { ! find /opt/kicad-plus/bin /opt/kicad-plus/lib -type f -exec ldd {} \; 2>/dev/null | grep 'not found'; }
t no_missing_libraries nolibs
nopaths() { ! grep -rlaE '/home/[^/ ]+/Documents|/src/pcbnew/' /opt/kicad-plus/bin /opt/kicad-plus/lib; }
t no_paths_of_the_build_computer nopaths
t version kicad-plus-cli version
cp -r /demos/pic_programmer /tmp/p
t erc kicad-plus-cli sch erc -o /tmp/erc.rpt /tmp/p/pic_programmer.kicad_sch
t gerbers kicad-plus-cli pcb export gerbers -o /tmp/g/ /tmp/p/pic_programmer.kicad_pcb
libs() { test -d /opt/kicad-plus/share/kicad/footprints/Resistor_SMD.pretty && ls /opt/kicad-plus/share/kicad/symbols/Device* ; }
t libraries libs
apt-get install -y --no-install-recommends xvfb xauth desktop-file-utils > /dev/null 2>&1
gui() { LIBGL_ALWAYS_SOFTWARE=1 timeout 15 xvfb-run -a "$@"; [ $? = 124 ]; }
for p in kicad pcbnew eeschema; do t gui_$p gui /opt/kicad-plus/bin/$p; done
t menu_entries desktop-file-validate /usr/share/applications/kicad-plus-*.desktop
t settings_in_own_dir test -d $XDG_CONFIG_HOME/kicad-plus -a ! -e $XDG_CONFIG_HOME/kicad
t next_to_debian_kicad apt-get install -y --no-install-recommends kicad
t remove apt-get remove -y kicad-plus
t nothing_left test ! -e /opt/kicad-plus -a ! -e /usr/bin/kicad-plus -a -x /usr/bin/kicad
exit $fail
