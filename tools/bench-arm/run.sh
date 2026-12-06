#!/usr/bin/env bash
# usage: tools/bench-arm/run.sh JPEG [extra CFLAGS...]   (run on the t440: needs arm-none-eabi-gcc and Docker)
# Builds the codec for the ARM926 with the camera's flags, runs it under qemu -icount shift=0 on the JPEG, prints
# the output size, an FNV hash of the developed file and the instruction counts (thousands) of both passes.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
JPEG=$(realpath "$1"); shift
OUT=$(mktemp -d "${TMPDIR:-/tmp}/t3i-bench.XXXXXX")
CC=arm-none-eabi-gcc
FLAGS=(-Os -march=armv5te -nostdlib -ffreestanding -std=gnu99 -fomit-frame-pointer -fno-strict-aliasing "$@")
for f in tools/bench-arm/bench.c src/codec/jpegc.c src/codec/grain.c src/codec/halation.c; do
    $CC "${FLAGS[@]}" -c -o "$OUT/$(basename "${f%.c}").o" "$ROOT/$f"
done
$CC -march=armv5te -c -o "$OUT/start.o" "$ROOT/tools/bench-arm/start.S"
LIBC=$($CC -march=armv5te -print-file-name=libc.a); LIBGCC=$($CC -march=armv5te -print-libgcc-file-name)
arm-none-eabi-ld -T "$ROOT/tools/bench-arm/link.ld" -o "$OUT/bench.elf" "$OUT"/*.o "$LIBC" "$LIBGCC"
SZ=$(stat -c %s "$JPEG")
cp "$JPEG" "$OUT/in.jpg"
chmod -R a+rX "$OUT"
NAME=t3i-bench-$$
trap 'docker kill "$NAME" >/dev/null 2>&1 || true; rm -rf "$OUT"' EXIT
# the guest idles after printing DONE, so the emulator never exits by itself: run it in the background, stop it at DONE
docker run --rm --name "$NAME" -v "$OUT:/b:ro" t3i-film/qemu-eos:4.2.1 qemu-system-arm -M versatilepb -cpu arm926 -m 128 \
    -icount shift=0 -display none -serial file:/dev/stdout -monitor none -kernel /b/bench.elf \
    -device loader,file=/b/in.jpg,addr=0x01000000 -device loader,addr=0x00FFFFF0,data=$SZ,data-len=4,data-be=false \
    >"$OUT.log" 2>&1 &
trap 'docker kill "$NAME" >/dev/null 2>&1 || true; rm -rf "$OUT" "$OUT.log"' EXIT
until grep -q '^DONE' "$OUT.log" 2>/dev/null; do sleep 2; done
grep -E '^(rc=|parse)' "$OUT.log"
