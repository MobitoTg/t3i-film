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

# boot, first button at 40 s (Trash opens the menu), Down twice at 46 s to sit on "Develop now", shot at 52 s
tools/qemu/run.sh --boot --display none --sd "$img" --timeout 60 \
    --mon-at 40 "sendkey delete" --mon-at 46 "sendkey kp_2" --mon-at 47 "sendkey kp_2" --mon-at 48 "sendkey kp_2" \
    --screendump "$OUT/menu$MODE.ppm" --shot-after 52 >"$OUT/menu$MODE.serial" 2>&1 || true
ls -la "$OUT"/menu$MODE.* 2>/dev/null
