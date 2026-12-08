#!/usr/bin/env bash
# M5 S4 emulator proof: the Trash menu with the darkroom rows, status line and overlay counter, with a queue waiting.
# Runs on the t440 like darkroom-test.sh. Needs build/qemu/AUTOEXEC.BIN made with
# QEMU_DISPLAY_ON=y (qemu-eos never keeps Canon's display on, so the Trash key would pass). Output: build/m5s4/*.png, *.ppm, serial logs.
#
#   tools/qemu/menu-shot.sh [MODE]     MODE A (default) or M: the queue's mode; 3 photos wait
#   STOP=1 tools/qemu/menu-shot.sh M   the Stop sequence instead: Develop now, then Stop while the first photo runs;
#                                      stop$MODE.png is the "Stopping..." row, stopped$MODE.png the row after the photo finished
#                                      (STOP_AT / STOP_END: seconds of the Stop press and of the last shot)
#   RCP_DIR=recipes DOWNS=3 tools/qemu/menu-shot.sh M   those .RCP files on the card, and that many Downs before the menu
#                                      shot (default 3): a highlighted recipe row with its hint on the status line
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
cd "$ROOT"
MODE=${1:-M}
OUT=${OUT:-$ROOT/build/m5s4}
FAT="python3 -I $ROOT/tools/fatimg.py"
mkdir -p "$OUT"
mkdir -p "$OUT/photos"
for n in 1 2 3; do   # synthetic photos only
    [ -s "$OUT/photos/P$n.jpg" ] || convert -size "$((1824 + 32 * n))x$((1216 + 16 * n))" -seed "$n" plasma:fractal -depth 8 ppm:- 2>/dev/null | cjpeg -sample 2x1 -quality 88 -baseline -outfile "$OUT/photos/P$n.jpg"
done

img=$OUT/menu$MODE.img
tools/make-sd-image.sh --size-mib 1024 --autoexec build/qemu/AUTOEXEC.BIN ${RCP_DIR:+--recipes "$RCP_DIR"} "$img" >/dev/null
$FAT mkdir "$img" /DCIM/100CANON
for n in 1 2 3; do
    src=$OUT/photos/P$n.jpg
    if [ "${STOP:-}" = 1 ] && [ $n = 1 ]; then   # a body-sized first photo (about 3 s in the emulator): time to press Stop
        src=$OUT/photos/BIG.jpg
        [ -s "$src" ] || convert -size 5184x3456 -seed 7 plasma:fractal -depth 8 ppm:- 2>/dev/null | cjpeg -sample 2x1 -quality 88 -baseline -outfile "$src"
    fi
    $FAT put "$img" "$src" "/DCIM/100CANON/IMG_000$n.JPG"
done
python3 tools/mkqueue.py --mode "$MODE" "$OUT/q.dat"
$FAT mkdir "$img" /T3IFILM
$FAT put "$img" "$OUT/q.dat" /T3IFILM/QUEUE.DAT

# boot; Trash at 40 s opens the menu, DOWNS (3) Downs from 46 s, one a second (clamped on the last row), VRAM dump at 52 s = the menu;
# Trash again at 54 s closes it, dump at 62 s = the shooting screen with the overlay counter
SHOTS=(--mon-at 40 "sendkey delete")
for ((d = 0; d < ${DOWNS:-3}; d++)); do SHOTS+=(--mon-at "$((46 + d))" "sendkey kp_2"); done   # DOWNS <= 5
SHOTS+=(--mon-at 52 "pmemsave 0x2007100 518400 menu$MODE.bin"
       --mon-at 54 "sendkey delete" --mon-at 62 "pmemsave 0x2007100 518400 over$MODE.bin")
SHOTNAMES="menu over"
TMO=66
if [ "${STOP:-}" = 1 ]; then
    # no recipe files on the image: row 0 Stock, row 1 Develop now, row 2 Darkroom mode. SET on row 1 starts a develop, the
    # second SET (STOP_AT) stops it; the third SET, a second later, must change nothing.
    A=${STOP_AT:-49}; E=${STOP_END:-110}
    SHOTS=(--mon-at 40 "sendkey delete" --mon-at 46 "sendkey kp_2" --mon-at 48 "sendkey spc"
           --mon-at "$A" "sendkey spc" --mon-at "$((A + 1))" "sendkey spc"
           --mon-at "$((A + 2))" "pmemsave 0x2007100 518400 stop$MODE.bin"
           --mon-at "$E" "pmemsave 0x2007100 518400 stopped$MODE.bin")
    SHOTNAMES="stop stopped"
    TMO=$((E + 4))
fi
for w in $SHOTNAMES; do rm -f build/qemu-run/$w$MODE.bin; done
tools/qemu/run.sh --boot --display none --sd "$img" --timeout $TMO "${SHOTS[@]}" >"$OUT/shot$MODE.serial" 2>&1 || true
for w in $SHOTNAMES; do
    python3 -I tools/qemu/vram2png.py build/qemu-run/$w$MODE.bin "$OUT/$w$MODE.ppm"
    convert "$OUT/$w$MODE.ppm" "$OUT/$w$MODE.png"
done
python3 -I tools/fatimg.py get "$img" /T3IFILM/LOG.TXT >"$OUT/LOG$MODE.TXT" || true
for w in $SHOTNAMES; do ls -la "$OUT/$w$MODE.png"; done
