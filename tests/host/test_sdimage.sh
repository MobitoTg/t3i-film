#!/usr/bin/env bash
# Checks tools/make-sd-image.sh: boot strings land at the VBR offsets, files are
# readable back, --safe adds T3IFILM/SAFE, and non-image targets are refused.
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d)
trap 'rm -rf -- "$T"' EXIT
fails=0
ok()   { echo "  ok   $1"; }
fail() { echo "  FAIL $1"; fails=$((fails + 1)); }
check() { if "${@:2}"; then ok "$1"; else fail "$1"; fi; }

head -c 5000 /dev/urandom > "$T/AUTOEXEC.BIN"
IMG=$T/sd.img
"$ROOT/tools/make-sd-image.sh" --autoexec "$T/AUTOEXEC.BIN" --size-mib 64 "$IMG" >/dev/null || fail "build image"

vbr=$(( 2048 * 512 ))
at() { dd if="$IMG" bs=1 skip=$(( vbr + $1 )) count=${#2} status=none; }
check "EOS_DEVELOP at VBR+0x47" test "$(at 0x47 EOS_DEVELOP)" = EOS_DEVELOP
check "BOOTDISK at VBR+0x5C"    test "$(at 0x5C BOOTDISK)" = BOOTDISK
check "partition type 0x0C"     test "$(dd if="$IMG" bs=1 skip=$((0x1BE + 4)) count=1 status=none | od -An -tx1 | tr -d ' ')" = 0c
check "fat32 fs type string"    test "$(at 0x52 'FAT32   ')" = 'FAT32   '
dd if="$IMG" of="$T/part.img" bs=512 skip=2048 status=none
check "fsck.fat clean" bash -c "! command -v fsck.fat >/dev/null || fsck.fat -n '$T/part.img' >/dev/null"

fat() { python3 -I "$ROOT/tools/fatimg.py" "$@"; }
check "AUTOEXEC.BIN round-trips" cmp <(fat get "$IMG" /AUTOEXEC.BIN) "$T/AUTOEXEC.BIN"
check "DCIM exists and is empty" test "$(fat ls "$IMG" /DCIM)" = ""
check "no SAFE by default" test -z "$(fat ls "$IMG" / | grep -c T3IFILM | grep -v '^0$')"

"$ROOT/tools/make-sd-image.sh" --safe --autoexec "$T/AUTOEXEC.BIN" --size-mib 64 "$T/safe.img" >/dev/null || fail "build safe image"
check "--safe creates T3IFILM/SAFE (0 bytes)" test "$(fat ls "$T/safe.img" /T3IFILM)" = "SAFE         0"

"$ROOT/tools/make-sd-image.sh" --recipes "$ROOT/samples/RECIPES" --recipes "$ROOT/tests/fixtures/RECIPES" --autoexec "$T/AUTOEXEC.BIN" --size-mib 64 "$T/rcp.img" >/dev/null || fail "build recipe image"
check "--recipes copies every .RCP into T3IFILM/RECIPES" test "$(fat ls "$T/rcp.img" /T3IFILM/RECIPES | awk '{print $1}' | sort | tr '\n' ' ')" = "TSTBAD.RCP TSTBW.RCP TSTCOOL.RCP TSTWARM.RCP "
check "a sample round-trips" cmp <(fat get "$T/rcp.img" /T3IFILM/RECIPES/TSTBW.RCP) "$ROOT/samples/RECIPES/TSTBW.RCP"
check "--recipes refuses a missing directory" bash -c "! '$ROOT/tools/make-sd-image.sh' --recipes /nonexistent --autoexec '$T/AUTOEXEC.BIN' --size-mib 64 '$T/x.img' 2>/dev/null"

check "rebuilding over an existing image works" "$ROOT/tools/make-sd-image.sh" --autoexec "$T/AUTOEXEC.BIN" --size-mib 64 "$IMG"
check "refuses /dev target"   bash -c "! '$ROOT/tools/make-sd-image.sh' --autoexec '$T/AUTOEXEC.BIN' /dev/null 2>/dev/null"
check "refuses /run/media"    bash -c "! '$ROOT/tools/make-sd-image.sh' --autoexec '$T/AUTOEXEC.BIN' /run/media/x/sd.img 2>/dev/null"

echo "  sdimage: $fails failed"
exit $((fails != 0))
