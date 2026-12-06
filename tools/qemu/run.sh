#!/usr/bin/env bash
# Run the 600D in qemu-eos (Docker image from tools/qemu/build-image.sh).
#
# Needs a ROM dump from the sacrificial body: ROM0.BIN + ROM1.BIN in ROM_DIR/600D/.
# We never download Canon ROMs; they stay outside the repo and are mounted read-only.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
IMAGE=${T3I_QEMU_IMAGE:-t3i-film/qemu-eos:4.2.1}
ROM_DIR=${T3I_ROM_DIR:-$HOME/t3i-roms}
WORK=$ROOT/build/qemu-run
SD=""
BOOT=0
DISPLAY_MODE=vnc
VNC_PORT=5900
DARGS=""
TIMEOUT=0
SHOT=""
SHOT_AFTER=0
MONCMDS=""
MONAT=()

usage() {
    cat <<EOF
usage: tools/qemu/run.sh [options]

Emulate the Canon 600D in qemu-eos v4.2.1 (Docker image $IMAGE).

  --rom-dir DIR    directory holding 600D/ROM0.BIN and 600D/ROM1.BIN
                   (default: \$T3I_ROM_DIR or ~/t3i-roms; must be outside the repo)
  --sd IMG         SD card image file (qcow2 or raw) to attach. Default: a scratch
                   copy of qemu-eos's blank card in build/qemu-run/.
                   Image files only: block devices and /run/media are refused.
  --boot           set the emulated bootflag, so AUTOEXEC.BIN on the card runs
  --display MODE   vnc (default, 127.0.0.1:$VNC_PORT) or none (headless)
  --timeout SECS   stop the emulator after SECS seconds (exit 0). Default: run until killed.
  --screendump F   at --shot-after SECS (default: half the timeout, else 20) save the emulated
                   screen to F (.ppm; also F with .png if ImageMagick is installed)
  --mon CMD        also run this QEMU monitor command at the same moment (repeatable);
                   files it writes go to build/qemu-run/, e.g. --mon "pmemsave 0x2007100 518400 vram.bin"
  --mon-at SECS CMD  run a monitor command SECS seconds after start (repeatable, any order),
                   e.g. --mon-at 40 "sendkey menu" --mon-at 45 "pmemsave 0x2007100 518400 menu.bin"
  -d FLAGS         qemu -d log flags, e.g. -d io,int
  --version        print the qemu version and check the 600D machine exists
                   (no ROM needed)
  -h, --help       this help

Examples:
  tools/qemu/run.sh --version
  tools/qemu/run.sh                               # Canon firmware only
  tools/qemu/run.sh --boot --sd build/sd.img      # with our AUTOEXEC.BIN (M1)
EOF
}

die() { echo "run.sh: $*" >&2; exit 2; }

docker_run() {
    docker run --rm --user "$(id -u):$(id -g)" "$@"
}

while [ $# -gt 0 ]; do
    case "$1" in
        --rom-dir) ROM_DIR=${2:?}; shift 2 ;;
        --sd)      SD=${2:?}; shift 2 ;;
        --boot)    BOOT=1; shift ;;
        --display) DISPLAY_MODE=${2:?}; shift 2 ;;
        -d)        DARGS=${2:?}; shift 2 ;;
        --timeout) TIMEOUT=${2:?}; shift 2 ;;
        --screendump) SHOT=${2:?}; shift 2 ;;
        --mon)     MONCMDS+="${2:?}"$'\n'; shift 2 ;;
        --mon-at)  MONAT+=("${2:?}|${3:?}"); shift 3 ;;
        --shot-after) SHOT_AFTER=${2:?}; shift 2 ;;
        --version)
            docker image inspect "$IMAGE" >/dev/null 2>&1 || die "image $IMAGE missing; run: make qemu-image"
            docker_run "$IMAGE" sh -c 'qemu-system-arm --version && echo "qemu-eos commit: $(cat /opt/qemu-eos/src/QEMU_EOS_COMMIT)" && qemu-system-arm -M help | grep -w 600D'
            exit $? ;;
        -h|--help) usage; exit 0 ;;
        *) usage >&2; die "unknown option: $1" ;;
    esac
done

case "$DISPLAY_MODE" in vnc|none) ;; *) die "--display must be vnc or none" ;; esac
docker image inspect "$IMAGE" >/dev/null 2>&1 || die "image $IMAGE missing; run: make qemu-image"

# --- ROMs: must exist, must not live in the repo (Canon copyright) ---
[ -d "$ROM_DIR" ] || die "ROM dir $ROM_DIR not found. Put the 600D dump in $ROM_DIR/600D/ROM0.BIN and ROM1.BIN (see README, Developing)."
ROM_DIR=$(realpath "$ROM_DIR")
case "$ROM_DIR/" in "$ROOT"/*) die "ROM dir $ROM_DIR is inside the repo; keep Canon ROMs outside it (~/t3i-roms)" ;; esac
for f in ROM0.BIN ROM1.BIN; do
    [ -s "$ROM_DIR/600D/$f" ] || die "missing $ROM_DIR/600D/$f (ROM dump from the sacrificial body)"
done

# --- card images: plain files only; never a real card ---
mkdir -p "$WORK"
blank_card() {  # unpack qemu-eos's blank card image to $WORK/$1 once
    [ -f "$WORK/$1" ] || docker_run -v "$WORK:/out" "$IMAGE" sh -c \
        "xz -dc /opt/qemu-eos/src/magiclantern/disk_images/sd.qcow2.xz > /out/$1"
}
if [ -z "$SD" ]; then
    blank_card sd.qcow2
    SD=$WORK/sd.qcow2
fi
[ -e "$SD" ] || die "SD image $SD not found"
SD=$(realpath "$SD")
[ -f "$SD" ] || die "$SD is not a regular file (block devices are refused)"
case "$SD" in /dev/*|/run/media/*|/media/*|/mnt/*) die "refusing $SD: image files only, never a real card" ;; esac
# qemu-eos also insists on a CF drive; the 600D ignores it.
blank_card cf.qcow2

SD_DIR=$(dirname "$SD")
QEMU_ARGS=(-M "600D,firmware=boot=$BOOT"
           -drive "if=sd,file=/sd/$(basename "$SD")"
           -drive "if=ide,file=/work/cf.qcow2"
           -serial stdio)
NET=()
if [ "$DISPLAY_MODE" = vnc ]; then
    QEMU_ARGS+=(-display none -vnc 0.0.0.0:0)
    NET=(-p "127.0.0.1:$VNC_PORT:5900")
    echo "VNC: connect a viewer to 127.0.0.1:$VNC_PORT"
else
    QEMU_ARGS+=(-display none)
fi
[ -n "$DARGS" ] && QEMU_ARGS+=(-d "$DARGS")

NAME=t3i-qemu-$$
HELPERS=()
[ -z "$SHOT" ] || MONCMDS="screendump /work/shot.ppm"$'\n'"$MONCMDS"
send_mon() {  # send_mon NAME "cmd\ncmd": talk to the monitor socket inside the container
    docker exec "$1" python3 -c "import socket,sys,time;s=socket.socket(socket.AF_UNIX);s.connect('/work/mon.sock');s.sendall((sys.argv[1]+'\\n').encode());time.sleep(0.5)" "$2" >/dev/null 2>&1 || true
}
if [ -n "$MONCMDS" ] || [ ${#MONAT[@]} -gt 0 ]; then
    rm -f -- "$WORK/mon.sock" "$WORK/shot.ppm"
    QEMU_ARGS+=(-monitor "unix:/work/mon.sock,server,nowait")
fi
if [ -n "$MONCMDS" ]; then
    [ "$SHOT_AFTER" -gt 0 ] || SHOT_AFTER=$(( TIMEOUT > 0 ? TIMEOUT / 2 : 20 ))
    ( sleep "$SHOT_AFTER"; send_mon "$NAME" "$MONCMDS" ) &
    HELPERS+=($!)
fi
for m in "${MONAT[@]}"; do
    ( sleep "${m%%|*}"; send_mon "$NAME" "${m#*|}" ) &
    HELPERS+=($!)
done
if [ "$TIMEOUT" -gt 0 ]; then
    ( sleep "$TIMEOUT"; docker stop -t 2 "$NAME" >/dev/null 2>&1 || true ) &
    HELPERS+=($!)
fi
cleanup() {
    [ ${#HELPERS[@]} -eq 0 ] || kill "${HELPERS[@]}" 2>/dev/null || true
    if [ -n "$SHOT" ] && [ -s "$WORK/shot.ppm" ]; then
        mkdir -p "$(dirname "$SHOT")"
        cp -- "$WORK/shot.ppm" "${SHOT%.*}.ppm"
        if command -v convert >/dev/null; then convert "$WORK/shot.ppm" "${SHOT%.*}.png" 2>/dev/null || true; fi
        echo "run.sh: screendump saved to ${SHOT%.*}.ppm (+ .png if convert exists)" >&2
    elif [ -n "$SHOT" ]; then
        echo "run.sh: no screendump was taken" >&2
    fi
}
trap cleanup EXIT

TTY=(); [ -t 0 ] && TTY=(-it)
set +e
docker run --rm --name "$NAME" "${TTY[@]}" --user "$(id -u):$(id -g)" "${NET[@]}" \
    -e QEMU_EOS_WORKDIR=/roms \
    -v "$ROM_DIR:/roms:ro" -v "$SD_DIR:/sd" -v "$WORK:/work" -w /work \
    "$IMAGE" qemu-system-arm "${QEMU_ARGS[@]}"
rc=$?
# docker stop (our --timeout) ends the container with 137/143: that is a normal end.
if [ "$TIMEOUT" -gt 0 ] && { [ $rc -eq 137 ] || [ $rc -eq 143 ]; }; then rc=0; fi
exit $rc
