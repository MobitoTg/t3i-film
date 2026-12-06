#!/usr/bin/env bash
# Build a bootable-card image for the emulator (architecture §13.6).
#
#   tools/make-sd-image.sh [--autoexec FILE] [--safe] [--recipes DIR]... [--dcim-jpeg FILE] [--size-mib N] [OUT]
#
# OUT defaults to build/sd.img. The image has an MBR with one FAT32 partition
# (like a real card). Its VBR carries the two strings Canon's boot code looks
# for: EOS_DEVELOP at 0x47 and BOOTDISK at 0x5C. The files are AUTOEXEC.BIN
# and an empty DCIM; --safe also creates T3IFILM/SAFE.
#
# Image file only: no root, and it refuses anything that is not a regular
# file, so a real card is never written. The default AUTOEXEC.BIN is the
# CONFIG_QEMU build, which hangs a real camera.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
AUTOEXEC=$ROOT/build/qemu/AUTOEXEC.BIN
OUT=$ROOT/build/sd.img
SAFE=0
RECIPES=()
DCIM_JPEG=
SIZE_MIB=512   # power of two: qemu's SD model wants that
START=2048     # first partition sector, like a card formatted by a PC

die() { echo "make-sd-image: $*" >&2; exit 2; }

while [ $# -gt 0 ]; do
    case "$1" in
        --autoexec) AUTOEXEC=${2:?}; shift 2 ;;
        --safe)     SAFE=1; shift ;;
        --recipes)  RECIPES+=("${2:?}"); shift 2 ;;
        --dcim-jpeg) DCIM_JPEG=${2:?}; shift 2 ;;
        --size-mib) SIZE_MIB=${2:?}; shift 2 ;;
        -h|--help)  sed -n '2,14p' "$0"; exit 0 ;;
        -*)         die "unknown option: $1" ;;
        *)          OUT=$1; shift ;;
    esac
done

[ -f "$AUTOEXEC" ] || die "AUTOEXEC.BIN not found: $AUTOEXEC (run make qemu-build first)"
case "$(realpath -m "$OUT")" in /dev/*|/run/media/*|/media/*|/mnt/*) die "refusing $OUT: image files only" ;; esac
[ -e "$OUT" ] && [ ! -f "$OUT" ] && die "$OUT exists and is not a regular file"

TOOLS=$ROOT/tools
mkdir -p "$(dirname "$OUT")"
TMP=$OUT.tmp
rm -f -- "$TMP"
trap 'rm -f -- "$TMP" "$TMP.safe"' EXIT

truncate -s "${SIZE_MIB}M" "$TMP"
echo "start=$START, type=c" | sfdisk --quiet "$TMP"
mkfs.vfat -F 32 -n EOS_DEVELOP --offset "$START" "$TMP" >/dev/null

# Bootable-card strings. mkfs already wrote the label; set both explicitly and
# patch the backup boot sector (sector 6) too so they agree.
for sector in 0 6; do
    base=$(( (START + sector) * 512 ))
    printf 'EOS_DEVELOP' | dd of="$TMP" bs=1 seek=$(( base + 0x47 )) conv=notrunc status=none
    printf 'BOOTDISK'    | dd of="$TMP" bs=1 seek=$(( base + 0x5C )) conv=notrunc status=none
done

python3 -I "$TOOLS/fatimg.py" put   "$TMP" "$AUTOEXEC" /AUTOEXEC.BIN
python3 -I "$TOOLS/fatimg.py" mkdir "$TMP" /DCIM
if [ -n "$DCIM_JPEG" ]; then      # one Canon-style photo for the develop hook test (never a real card)
    [ -f "$DCIM_JPEG" ] || die "no such file: $DCIM_JPEG"
    python3 -I "$TOOLS/fatimg.py" mkdir "$TMP" /DCIM/100CANON
    python3 -I "$TOOLS/fatimg.py" put "$TMP" "$DCIM_JPEG" /DCIM/100CANON/IMG_0001.JPG
fi
if [ "$SAFE" = 1 ]; then
    python3 -I "$TOOLS/fatimg.py" mkdir "$TMP" /T3IFILM
    : > "$TMP.safe"
    python3 -I "$TOOLS/fatimg.py" put "$TMP" "$TMP.safe" /T3IFILM/SAFE
    rm -f -- "$TMP.safe"
fi

if [ "${#RECIPES[@]}" -gt 0 ]; then
    python3 -I "$TOOLS/fatimg.py" mkdir "$TMP" /T3IFILM
    python3 -I "$TOOLS/fatimg.py" mkdir "$TMP" /T3IFILM/RECIPES
    for d in "${RECIPES[@]}"; do
        [ -d "$d" ] || die "no such recipe directory: $d"
        for f in "$d"/*.RCP; do
            [ -f "$f" ] || continue
            python3 -I "$TOOLS/fatimg.py" put "$TMP" "$f" "/T3IFILM/RECIPES/$(basename "$f")"
        done
    done
fi

mv -- "$TMP" "$OUT"
echo "make-sd-image: $OUT ($SIZE_MIB MiB, AUTOEXEC.BIN $(stat -c %s "$AUTOEXEC") bytes$([ "$SAFE" = 1 ] && echo ', SAFE')$([ "${#RECIPES[@]}" -gt 0 ] && echo ', recipes'))"
