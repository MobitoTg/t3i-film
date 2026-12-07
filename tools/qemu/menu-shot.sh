#!/usr/bin/env bash
# M5 S4 emulator proof: the Trash menu with the darkroom rows, status line and overlay counter, with a queue waiting.
# Runs on the t440 like darkroom-test.sh. Needs build/qemu/AUTOEXEC.BIN made with
# QEMU_DISPLAY_ON=y (qemu-eos never keeps Canon's display on, so the Trash key would pass). Output: build/m5s4/*.png, *.ppm, serial logs.
#
#   tools/qemu/menu-shot.sh [MODE]     MODE A (default) or M: the queue's mode; 3 photos wait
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
tools/make-sd-image.sh --size-mib 1024 --autoexec build/qemu/AUTOEXEC.BIN "$img" >/dev/null
$FAT mkdir "$img" /DCIM/100CANON
for n in 1 2 3; do $FAT put "$img" $OUT/photos/P$n.jpg "/DCIM/100CANON/IMG_000$n.JPG"; done
python3 tools/mkqueue.py --mode "$MODE" "$OUT/q.dat"
$FAT mkdir "$img" /T3IFILM
$FAT put "$img" "$OUT/q.dat" /T3IFILM/QUEUE.DAT

# boot; Trash at 40 s opens the menu, three Downs (clamped on the last row), VRAM dump at 52 s = the menu;
# Trash again at 54 s closes it, dump at 62 s = the shooting screen with the overlay counter
rm -f build/qemu-run/menu$MODE.bin build/qemu-run/over$MODE.bin
tools/qemu/run.sh --boot --display none --sd "$img" --timeout 66 \
    --mon-at 40 "sendkey delete" --mon-at 46 "sendkey kp_2" --mon-at 47 "sendkey kp_2" --mon-at 48 "sendkey kp_2" \
    --mon-at 52 "pmemsave 0x2007100 518400 menu$MODE.bin" \
    --mon-at 54 "sendkey delete" --mon-at 62 "pmemsave 0x2007100 518400 over$MODE.bin" >"$OUT/shot$MODE.serial" 2>&1 || true
for w in menu over; do
    python3 -I tools/qemu/vram2png.py build/qemu-run/$w$MODE.bin "$OUT/$w$MODE.ppm"
    convert "$OUT/$w$MODE.ppm" "$OUT/$w$MODE.png"
done
python3 -I tools/fatimg.py get "$img" /T3IFILM/LOG.TXT >"$OUT/LOG$MODE.TXT" || true
ls -la "$OUT"/menu$MODE.png "$OUT"/over$MODE.png
