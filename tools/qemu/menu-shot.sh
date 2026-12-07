#!/usr/bin/env bash
# M5 S4 emulator proof: the Trash menu with the darkroom rows, status line and overlay counter, with a queue waiting.
# Runs on the t440 like darkroom-test.sh. Needs build/qemu/AUTOEXEC.BIN and ten synthetic photos in build/m5s3/photos
# (darkroom-test.sh makes them). Output: build/m5s4/*.png, *.ppm, serial logs.
#
#   tools/qemu/menu-shot.sh [MODE]     MODE A (default) or M: the queue's mode; 3 photos wait
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
cd "$ROOT"
MODE=${1:-M}
OUT=${OUT:-$ROOT/build/m5s4}
FAT="python3 -I $ROOT/tools/fatimg.py"
mkdir -p "$OUT"
[ -s build/m5s3/photos/P3.jpg ] || { echo "menu-shot: run darkroom-test.sh once first (photos)" >&2; exit 2; }

img=$OUT/menu$MODE.img
tools/make-sd-image.sh --size-mib 1024 --autoexec build/qemu/AUTOEXEC.BIN "$img" >/dev/null
$FAT mkdir "$img" /DCIM/100CANON
for n in 1 2 3; do $FAT put "$img" build/m5s3/photos/P$n.jpg "/DCIM/100CANON/IMG_000$n.JPG"; done
python3 tools/mkqueue.py --mode "$MODE" "$OUT/q.dat"
$FAT mkdir "$img" /T3IFILM
$FAT put "$img" "$OUT/q.dat" /T3IFILM/QUEUE.DAT

# boot, first button at 40 s (Trash opens the menu), Down twice at 46 s to sit on "Develop now", shot at 52 s
tools/qemu/run.sh --boot --display none --sd "$img" --timeout 60 \
    --mon-at 40 "sendkey delete" --mon-at 46 "sendkey kp_2" --mon-at 47 "sendkey kp_2" --mon-at 48 "sendkey kp_2" \
    --screendump "$OUT/menu$MODE.ppm" --shot-after 52 >"$OUT/menu$MODE.serial" 2>&1 || true
ls -la "$OUT"/menu$MODE.* 2>/dev/null
