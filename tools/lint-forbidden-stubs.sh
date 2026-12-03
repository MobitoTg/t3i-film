#!/usr/bin/env bash
# Fail if anything that could write camera flash/ROM, touch the bootflag,
# start a firmware update, or call a Canon eventproc by name shows up in
# our stubs, objects, ELFs or binaries (architecture §10, "Flash or ROM write").
#
# usage: lint-forbidden-stubs.sh FILE...
#   *.S          NSTUB(...) names on non-comment lines
#   *.o / ELF    every symbol name (defined or undefined) from nm
#   *.bin        printable strings (eventproc names are passed as strings)
#
# Note: "flash" alone is NOT forbidden - the photo flash is a feature we keep.
set -euo pipefail

NM=${NM:-arm-none-eabi-nm}

# Case-insensitive ERE, matched against each extracted name.
FORBIDDEN='boot_?(flag|disk)'                                     # bootflag / bootable-disk writers
FORBIDDEN+='|(erase|program|write|burn)_?(sector_?(of_?)?)?(rom|flash)' # EraseSectorOfRom, ProgramFlash, write_rom
FORBIDDEN+='|(rom|flash)_?(erase|program|write|burn)'             # RomWrite, flash_program
FORBIDDEN+='|erase_?sector'
FORBIDDEN+='|firm_?up|fw_?up(date|grade)|(update|upgrade)_?(firm|fw)'  # firmware update path
FORBIDDEN+='|^call$|eventproc|call_?by_?name'                     # eventprocs by name (§10: never)

[ $# -gt 0 ] || { echo "usage: $0 FILE..." >&2; exit 2; }

names_of() {
    local f=$1
    case "$f" in
        *.S|*.s)
            # NSTUB(addr, name) on lines that are not // comments
            grep -vE '^[[:space:]]*//' "$f" | grep -oE 'NSTUB\([^,]*,[[:space:]]*[A-Za-z_][A-Za-z0-9_]*' \
                | sed -E 's/.*,[[:space:]]*//' || true ;;
        *.bin|*.BIN)
            strings -n 4 "$f" || true ;;
        *)
            "$NM" -a "$f" | awk '{print $NF}' ;;
    esac
}

bad=0
for f in "$@"; do
    [ -f "$f" ] || { echo "lint: missing $f" >&2; exit 2; }
    case "$f" in
        *.S|*.s|*.bin|*.BIN) ;;
        # names_of runs in a subshell, so check readability here or a bad file would pass silently
        *) "$NM" -a "$f" >/dev/null 2>&1 || { echo "lint: cannot read symbols of $f" >&2; exit 2; } ;;
    esac
    hits=$(names_of "$f" | grep -iE "$FORBIDDEN" | sort -u || true)
    if [ -n "$hits" ]; then
        while IFS= read -r h; do echo "FORBIDDEN in $f: $h"; done <<< "$hits"
        bad=1
    fi
done

if [ "$bad" -ne 0 ]; then
    echo "lint-forbidden-stubs: FAIL (flash/ROM/bootflag/firmware-update/eventproc reference found)" >&2
    exit 1
fi
echo "lint-forbidden-stubs: OK ($# files clean)"
