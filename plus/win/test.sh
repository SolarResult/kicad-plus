#!/bin/bash
# Runs inside the Wine container: /setup.exe, /demos, results in /out.
set -u
export WINEPREFIX=/tmp/wine WINEDEBUG=-all WINEARCH=win64 HOME=/tmp LANG=C.UTF-8
export WINEDLLOVERRIDES="mscoree,mshtml=" LIBGL_ALWAYS_SOFTWARE=1
exec > >(tee /out/test.log) 2>&1
pids=()
check() { # check <name> <command...>
    local name="$1"; shift
    local t0=$SECONDS
    if "$@" > "/out/$name.log" 2>&1; then echo "PASS $name ($((SECONDS - t0))s)"
    else echo "FAIL $name ($((SECONDS - t0))s), see $name.log"; fi
}

Xvfb :7 -screen 0 1920x1200x24 +extension GLX > /dev/null 2>&1 &
export DISPLAY=:7
sleep 1
wineboot -i > /dev/null 2>&1; wineserver -w
U="$WINEPREFIX/drive_c/users/root"
INST="$U/AppData/Local/Programs/KiCad Plus"

# Stand-ins for a normal KiCad: these must survive everything below.
mkdir -p "$U/AppData/Roaming/kicad/11.0" "$U/Documents/KiCad/11.0" "$U/AppData/Local/KiCad/11.0"
echo keep | tee "$U/AppData/Roaming/kicad/11.0/kicad_common.json" "$U/Documents/KiCad/11.0/keep" "$U/AppData/Local/KiCad/11.0/keep" > /dev/null
wine reg add 'HKCU\Software\Classes\.kicad_pcb' /ve /d NormalKiCad /f > /dev/null 2>&1
wineserver -w
snapshot() { (cd "$U"; find AppData/Roaming/kicad Documents/KiCad AppData/Local/KiCad -type f -exec sha256sum {} +); wine reg query 'HKCU\Software\Classes\.kicad_pcb' /ve 2>/dev/null; }
before="$(snapshot)"

check install timeout 600 wine /setup.exe /S
wineserver -w
[[ -f "$INST/bin/kicad.exe" ]] || { echo "FAIL not installed"; exit 1; }
du -sh "$INST" | sed "s/^/installed size: /"
cli="$INST/bin/kicad-cli.exe"
cp -r /demos /tmp/demos
B=/tmp/demos/pic_programmer

check cli_version wine "$cli" version --format about
sed -n '1,4p' /out/cli_version.log
drc() { wine "$cli" pcb drc --format json -o /out/drc.json "$B/pic_programmer.kicad_pcb" && [[ -s /out/drc.json ]]; }
erc() { wine "$cli" sch erc --format json -o /out/erc.json "$B/pic_programmer.kicad_sch" && [[ -s /out/erc.json ]]; }
gerbers() { mkdir -p /out/gerber; wine "$cli" pcb export gerbers -o /out/gerber/ "$B/pic_programmer.kicad_pcb" && [[ $(ls /out/gerber | wc -l) -gt 5 ]]; }
step() { wine "$cli" pcb export step --subst-models -o /out/board.step "$B/pic_programmer.kicad_pcb"; [[ $(stat -c %s /out/board.step) -gt 10000 ]] && head -1 /out/board.step | grep -q ISO-10303-21; }
render() { wine "$cli" pcb render -o /out/render.png "$B/pic_programmer.kicad_pcb" && [[ -s /out/render.png ]]; }
netlist() { wine "$cli" sch export netlist --format spice -o /out/n.cir "$B/pic_programmer.kicad_sch" && [[ -s /out/n.cir ]]; }
# These demos are clean on Linux apart from library remarks. Anything else means the
# connections are computed differently (this caught a libc++ problem, see README).
connectivity() {
    local d
    for d in complex_hierarchy interf_u video; do
        wine "$cli" sch erc --format json -o "/out/erc_$d.json" "/tmp/demos/$d/$d.kicad_sch" || return 1
    done
    python3 - <<'PY'
import json, sys
ok = {"footprint_link_issues", "lib_symbol_issues", "lib_symbol_mismatch", "footprint_filter"}
bad = {(d, v["type"]) for d in ("complex_hierarchy", "interf_u", "video")
       for s in json.load(open(f"/out/erc_{d}.json"))["sheets"] for v in s["violations"]} 
# KiCad 11 reports the bus conflicts of the video demo on Linux as well
bad = {b for b in bad if b[1] not in ok and b != ("video", "bus_to_bus_conflict")}
print("unexpected:", bad)
sys.exit(bool(bad))
PY
}
python_() { wine "$INST/bin/python.exe" -c "import ssl, sqlite3, wx; print(ssl.OPENSSL_VERSION, wx.version())"; }
for c in drc erc gerbers step render netlist connectivity python_; do check "$c" "$c" & pids+=($!); done
wait "${pids[@]}"

# --- Programs with a window. The first start shows the setup wizard: Return walks through it.
gui() { # gui <name> <file in the title, once loaded> <program title> <exe> [file]
    local name="$1" title="$2$3" program="$3" exe="$4" id="" i; shift 4
    wine "$INST/bin/$exe" "$@" > "/out/gui_$name.out" 2>&1 &
    for i in $(seq 60); do
        sleep 1
        id="$(xdotool search --onlyvisible --name "$title" 2>/dev/null | head -1)"
        [[ -n "$id" ]] && break
        # No Return any more once the program is there: it could cancel the loading.
        xdotool search --onlyvisible --name "$program" > /dev/null 2>&1 && continue
        (( i > 5 && i % 2 )) && xdotool key Return
    done
    [[ -n "$id" ]] || { import -window root "/out/gui_$name.png"; echo "no window '$title'"; return 1; }
    xdotool windowmove "$id" 0 0 windowsize "$id" 1900 1150
    # Without a window manager Wine does not always repaint a resized canvas; scrolling does.
    sleep 2; xdotool mousemove 900 600 click 4 click 5
    sleep 4
    import -window root "/out/gui_$name.png"
    # An assertion means something in the build is wrong, even if the window opens.
    if grep -i assert "/out/gui_$name.out"; then return 1; fi
    # A window with only a few colours is an empty canvas.
    local colours; colours="$(identify -format %k "/out/gui_$name.png")"
    echo "colours: $colours"
    (( colours > 100 ))
}
close_all() { wine taskkill /f /im "$1" > /dev/null 2>&1; sleep 1; }
viewer3d() {
    local id i
    for i in $(seq 25); do
        # On an empty spot: a click on the board can open a selection menu that eats the shortcut.
        (( i % 8 == 1 )) && xdotool key Escape mousemove 1450 180 click 1 key --clearmodifiers alt+3
        sleep 1
        id="$(xdotool search --onlyvisible --name '3D Viewer' 2>/dev/null | head -1)"; [[ -n "$id" ]] && break
    done
    [[ -n "$id" ]] || { import -window root /out/gui_3dviewer.png; return 1; }
    xdotool windowmove "$id" 0 0 windowsize "$id" 1500 1000
    sleep 8; import -window root /out/gui_3dviewer.png
}
wineserver -w
D='Z:\tmp\demos\pic_programmer\pic_programmer'
check gui_pcbnew gui pcbnew 'pic_programmer.*' 'PCB Editor' pcbnew.exe "$D.kicad_pcb"
check gui_3dviewer viewer3d
close_all pcbnew.exe
check gui_kicad gui kicad 'pic_programmer.*' 'KiCad' kicad.exe "$D.kicad_pro"
close_all kicad.exe
check gui_eeschema gui eeschema 'pic_programmer.*' 'Schematic Editor' eeschema.exe "$D.kicad_sch"
close_all eeschema.exe
check gui_gerbview gui gerbview '' 'Gerber Viewer' gerbview.exe
close_all gerbview.exe

# --- Separation from a normal KiCad
settings_dir() { find "$U" -path '*Programs*' -prune -o -iname '*kicad*' -print; [[ -s "$U/AppData/Roaming/kicad-plus/11.0/kicad_common.json" ]]; }
untouched() { diff <(echo "$before") <(snapshot); }
no_assoc() { ! wine reg query 'HKCU\Software\Classes' /s 2>/dev/null | grep -i "kicad.\?plus"; }
shortcuts() { find "$WINEPREFIX/drive_c" -name '*.lnk'; [[ -f "$U/Desktop/KiCad Plus.lnk" ]]; }
check settings_in_own_dir settings_dir
check normal_kicad_untouched untouched
check no_file_associations no_assoc
check shortcuts shortcuts

# --- Update over the existing version, then uninstall
wineserver -w
echo mine > "$INST/my-own-file.txt"
touch "$INST/bin/stale.dll"; printf 'Fbin\\stale.dll\r\n' | iconv -t UTF-16LE >> "$INST/install-manifest.txt"
update() { timeout 600 wine /setup.exe /S && wineserver -w; [[ -f "$INST/bin/kicad.exe" && ! -e "$INST/bin/stale.dll" && -f "$INST/my-own-file.txt" ]]; }
check update_removes_old_files update
uninstall() {
    timeout 300 wine "$INST/uninstall.exe" /S; wineserver -w
    find "$INST" -type f
    [[ "$(find "$INST" -type f)" == "$INST/my-own-file.txt" ]] || return 1
    ! find "$WINEPREFIX/drive_c" -name 'KiCad Plus*.lnk' | grep . || return 1
    ! wine reg query 'HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\KiCadPlus' > /dev/null 2>&1
}
check uninstall uninstall
check normal_kicad_still_untouched untouched
check settings_kept_after_uninstall test -s "$U/AppData/Roaming/kicad-plus/11.0/kicad_common.json"
wineserver -k
chmod -R a+rwX /out
if grep -q '^FAIL' /out/test.log; then echo "RESULT: FAILED"; exit 1; fi
echo "RESULT: all passed in ${SECONDS}s"
