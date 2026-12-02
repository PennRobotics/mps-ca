#!/bin/bash
# Drive the ORIGINAL game in DOSBox under a virtual X server, to capture
# reference screenshots/video for 1:1 comparisons.
#   DBX_GAME=/path/to/covert/files ./dbx.sh start
#   ./dbx.sh key 1        # press keys (xdotool names): 1 = VGA, 4 = AdLib, 2 = keyboard
#   ./dbx.sh shot name    # Ctrl+F5 screenshot -> $DBX_OUT/ref_name.png
#   ./dbx.sh video        # Ctrl+Alt+F5 toggles ZMBV recording
#   ./dbx.sh stop
# Needs: dosbox (0.74), Xvfb, xdotool.  Frames: ffmpeg -i x.avi f%05d.png
set -e
export DISPLAY=${DBX_DISPLAY:-:99}
OUT=${DBX_OUT:-$PWD/dosbox-capture}
RUN=${XDG_RUNTIME_DIR:-/tmp}/cae-dbx
mkdir -p "$RUN"
win() { cat "$RUN/win"; }
stopall() { for p in "$RUN/dosbox.pid" "$RUN/xvfb.pid"; do [ -f "$p" ] && kill "$(cat "$p")" 2>/dev/null || true; rm -f "$p"; done; }
case "$1" in
  start)
    [ -n "$DBX_GAME" ] || { echo "set DBX_GAME to your game folder"; exit 2; }
    mkdir -p "$OUT"
    stopall
    cat > "$RUN/ref.conf" <<CONF
[sdl]
fullscreen=false
output=surface
usescancodes=false
[dosbox]
machine=vga
captures=$OUT
memsize=16
[render]
frameskip=0
aspect=false
scaler=none
[cpu]
core=normal
cycles=fixed 6000
[sblaster]
sbtype=sb16
oplmode=opl2
[joystick]
joysticktype=none
[autoexec]
mount c "$DBX_GAME"
c:
covert
CONF
    Xvfb "$DISPLAY" -screen 0 800x600x24 >/dev/null 2>&1 & echo $! > "$RUN/xvfb.pid"
    sleep 1
    SDL_AUDIODRIVER=dummy dosbox -conf "$RUN/ref.conf" >"$RUN/dosbox.log" 2>&1 & echo $! > "$RUN/dosbox.pid"
    sleep 2
    xdotool search --name DOSBox | head -1 > "$RUN/win"
    echo "DOSBox window $(win)";;
  key) shift; for k in "$@"; do xdotool key --window "$(win)" --delay 60 "$k"; sleep 0.3; done;;
  shot)
    before=$(ls "$OUT"/*.png 2>/dev/null | wc -l)
    xdotool key --window "$(win)" ctrl+F5
    for i in $(seq 1 25); do sleep 0.2; [ "$(ls "$OUT"/*.png 2>/dev/null | wc -l)" -gt "$before" ] && break; done
    sleep 0.2
    f=$(ls -t "$OUT"/*.png | head -1)
    [ -n "$2" ] && cp "$f" "$OUT/ref_$2.png" && f="$OUT/ref_$2.png"
    echo "$f";;
  video) xdotool key --window "$(win)" ctrl+alt+F5;;
  stop) stopall;;
  *) echo "usage: $0 start|key K...|shot [name]|video|stop"; exit 2;;
esac
