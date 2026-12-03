#!/usr/bin/env bash
# Self-test for tools/lint-forbidden-stubs.sh, plus an end-to-end check that
# `make` itself fails when a forbidden stub is added to the platform stubs.
set -uo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
LINT="$ROOT/tools/lint-forbidden-stubs.sh"
CC=${CROSS:-arm-none-eabi-}gcc
export NM=${NM:-arm-none-eabi-nm}

T=$(mktemp -d "${TMPDIR:-/tmp}/t3i-lint.XXXXXX")
trap 'rm -rf -- "$T"' EXIT

pass=0 fail=0
ok()  { echo "  ok   $1"; pass=$((pass+1)); }
bad() { echo "  FAIL $1"; fail=$((fail+1)); }
expect_clean() { if "$LINT" "$2" >"$T/out" 2>&1; then ok "$1"; else bad "$1"; cat "$T/out"; fi; }
expect_flag()  { if "$LINT" "$2" >"$T/out" 2>&1; then bad "$1 (not flagged)"; else ok "$1"; fi; }

stub() { printf '#include <stub.h>\n%s\n' "$1" > "$T/s.S"; }

echo "lint self-test:"
stub 'NSTUB(0xFF071578,  task_create)';           expect_clean "allowed stub passes" "$T/s.S"
stub '///NSTUB(0xFF06DFC0,  bootdisk_enable)';    expect_clean "commented-out stub ignored" "$T/s.S"
stub 'NSTUB(0xFF06F260,  call)';                  expect_flag  "eventproc call() stub" "$T/s.S"
stub 'NSTUB(0xFF06DFC0,  bootdisk_enable)';       expect_flag  "bootdisk_enable stub" "$T/s.S"
stub 'NSTUB(0xFF000000,  EnableBootDisk)';        expect_flag  "EnableBootDisk stub" "$T/s.S"
stub 'NSTUB(0xFF000000,  EraseSectorOfRom)';      expect_flag  "EraseSectorOfRom stub" "$T/s.S"
stub 'NSTUB(0xFF000000,  ProgramFlash)';          expect_flag  "ProgramFlash stub" "$T/s.S"
stub 'NSTUB(0xFF000000,  flash_write)';           expect_flag  "flash_write stub" "$T/s.S"
stub 'NSTUB(0xFF000000,  StartFirmUpdate)';       expect_flag  "firmware-update stub" "$T/s.S"

# Symbols in objects: our code referencing a flash writer must be caught...
printf 'extern void ProgramFlash(int);\nvoid f(void){ProgramFlash(1);}\n' > "$T/bad.c"
"$CC" -c -o "$T/bad.o" "$T/bad.c" && expect_flag "object referencing ProgramFlash" "$T/bad.o"
# ...but the photo flash is a kept feature and must not be.
printf 'int flash_ae_enable; void flash_pop_up(void){}\n' > "$T/photo.c"
"$CC" -c -o "$T/photo.o" "$T/photo.c" && expect_clean "photo-flash symbols allowed" "$T/photo.o"

# Eventproc names travel as strings, so binaries are scanned too.
printf '\0\0EnableBootDisk\0\0' > "$T/x.bin";     expect_flag  "eventproc name string in .bin" "$T/x.bin"
printf 'not an elf' > "$T/junk.o"
if "$LINT" "$T/junk.o" >/dev/null 2>&1; then bad "unreadable object must error"; else ok "unreadable object errors"; fi

echo "end-to-end: make must fail with a forbidden stub"
cp -r "$ROOT/platform/600D.102" "$T/plat"
echo 'NSTUB(0xFF06DFC0,  bootdisk_enable)' >> "$T/plat/stubs.S"
if make -s -C "$ROOT" BUILD="$T/build" PLATFORM_DIR="$T/plat" >"$T/make.out" 2>&1; then
    bad "make succeeded with bootdisk_enable in stubs.S"
elif grep -q 'FORBIDDEN in .*bootdisk_enable' "$T/make.out"; then
    ok "make fails on forbidden stub"
else
    bad "make failed, but not because of the lint"; tail -20 "$T/make.out"
fi

echo "lint tests: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
