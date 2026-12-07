#!/usr/bin/env bash
# M5 darkroom emulator proofs (docs/m5-queue.md section 11.2). Runs on the t440 (Docker + qemu-eos image + ROMs + ARM toolchain).
#
#   tools/qemu/darkroom-test.sh full             item 1: 10 photos, a pre-placed QUEUE.DAT, all developed
#   tools/qemu/darkroom-test.sh kill PCT         item 2: stop QEMU at PCT percent of the develop phase measured by `full`,
#                                                then boot the same image again and let it finish
#   tools/qemu/darkroom-test.sh killn N          item 2: stop QEMU the moment the Nth developed file appears (before the queue's done rewrite)
#   tools/qemu/darkroom-test.sh stale            item 2: stale .PRT files at boot are swept
#   tools/qemu/darkroom-test.sh bad              item 3: bad checksum -> QUEUE.BAD + first enable
#   tools/qemu/darkroom-test.sh tmp              item 3: QUEUE.TMP without QUEUE.DAT is recovered
#   tools/qemu/darkroom-test.sh folders          item 4: IMG_9998-9999 in 100CANON, IMG_0001-0002 in 101CANON
#
# Needs build/qemu/AUTOEXEC.BIN (make qemu-build, NOT the selftest build) and build/host/t3i-jpeg (make jpeg-tool).
# Synthetic photos only (ImageMagick plasma + cjpeg -sample 2x1). Everything lands in build/m5s3/ (images, extracted files, logs).
# QEMU is stopped through its monitor ("quit": the SD card sees a power cut, whatever was in flight) or `docker stop` of
# its own container, never by pattern-killing.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
cd "$ROOT"
OUT=${OUT:-$ROOT/build/m5s3}
FAT="python3 -I $ROOT/tools/fatimg.py"
TOOL=$ROOT/build/host/t3i-jpeg
NPHOTO=10
mkdir -p "$OUT/photos" "$OUT/ref"

die() { echo "darkroom-test: $*" >&2; exit 2; }
[ -f build/qemu/AUTOEXEC.BIN ] || die "build/qemu/AUTOEXEC.BIN missing (make qemu-build)"
[ -x "$TOOL" ] || die "$TOOL missing (make jpeg-tool)"

# --- photos: ten synthetic baseline 4:2:2 JPEGs, different sizes, generated once ---
gen_photos() {
    local i w h
    for i in $(seq 1 $NPHOTO); do
        [ -s "$OUT/photos/P$i.jpg" ] && continue
        w=$((1792 + 32 * i)); h=$((1200 + 16 * i))
        convert -size "${w}x${h}" -seed "$i" plasma:fractal -depth 8 ppm:- 2>/dev/null | cjpeg -sample 2x1 -quality 88 -baseline -outfile "$OUT/photos/P$i.jpg"
    done
}

# mk_image NAME QUEUEFILE|none FOLDER:NUM:PHOTO ...  (also QUEUE.TMP when QUEUEFILE is given as tmp:FILE)
mk_image() {
    local img=$OUT/$1.img q=$2 t f n p made=" "
    shift 2
    tools/make-sd-image.sh --size-mib 1024 --autoexec build/qemu/AUTOEXEC.BIN "$img" >/dev/null   # the card guard keeps 512 MB free: the image must be bigger
    for t in "$@"; do
        IFS=: read -r f n p <<<"$t"
        case "$made" in *" $f "*) ;; *) $FAT mkdir "$img" "/DCIM/$f"; made="$made$f " ;; esac
        $FAT put "$img" "$OUT/photos/P$p.jpg" "/DCIM/$f/IMG_$(printf %04d "$n").JPG"
    done
    if [ "$q" != none ]; then
        $FAT mkdir "$img" /T3IFILM
        case "$q" in
            tmp:*) $FAT put "$img" "${q#tmp:}" /T3IFILM/QUEUE.TMP ;;
            *)     $FAT put "$img" "$q" /T3IFILM/QUEUE.DAT ;;
        esac
    fi
    echo "$img"
}

# --- running QEMU ---
RUNPID=
start_qemu() {  # start_qemu IMG TIMEOUT LOGNAME [run.sh options...]: background, sets RUNPID
    local img=$1 secs=$2 log=$3
    shift 3
    tools/qemu/run.sh --boot --display none --sd "$img" --timeout "$secs" "$@" >"$OUT/$log.serial" 2>&1 &
    RUNPID=$!
}
stop_qemu() {   # the run script's own container, named after the script's PID
    docker stop -t 2 "t3i-qemu-$RUNPID" >/dev/null 2>&1 || true
    wait "$RUNPID" 2>/dev/null || true
    RUNPID=
}

# queue_done IMG: the queue on the (live or stopped) image says nothing pending and DONE = $2
queue_done() {
    local q
    q=$($FAT get "$1" /T3IFILM/QUEUE.DAT 2>/dev/null) || return 1
    echo "$q" | grep -q "^DONE $2\$" && ! echo "$q" | grep -q "^P "
}

# wait_done IMG DONE MAXSECS: seconds (to 0.1) until the queue is complete, or fail. Also writes $OUT/first.t: seconds until
# the first developed file showed up (the start of the develop phase, for the kill points).
wait_done() {
    local t0 t first=
    t0=$(date +%s.%N)
    : >"$OUT/first.t"
    while ! queue_done "$1" "$2"; do
        t=$(awk -v a="$t0" -v b="$(date +%s.%N)" 'BEGIN{printf "%.1f", b - a}')
        awk -v t="$t" -v m="$3" 'BEGIN{exit !(t < m)}' || return 1
        if [ -z "$first" ] && $FAT ls "$1" /T3IFILM/DEV/100CANON 2>/dev/null | grep -q '\.JPG'; then first=$t; echo "$t" >"$OUT/first.t"; fi
        sleep 0.3
    done
    awk -v a="$t0" -v b="$(date +%s.%N)" 'BEGIN{printf "%.1f\n", b - a}'
}

# --- verification of a stopped image ---
# verify IMG FOLDER:NUM:PHOTO...  : originals unchanged, developed files byte-identical to the host tool, djpeg -strict, no leftovers, fsck
verify() {
    local img=$1 t f n p ok=0 bad=0 nn
    shift
    for t in "$@"; do
        IFS=: read -r f n p <<<"$t"
        nn=$(printf %04d "$n")
        if [ "$($FAT get "$img" "/DCIM/$f/IMG_$nn.JPG" | md5sum | cut -d' ' -f1)" != "$(md5sum <"$OUT/photos/P$p.jpg" | cut -d' ' -f1)" ]; then
            echo "FAIL original changed: $f/IMG_$nn"; bad=$((bad + 1)); continue
        fi
        if ! $FAT get "$img" "/T3IFILM/DEV/$f/T3I_$nn.JPG" >"$OUT/ref/dev_${f}_$nn.jpg" 2>/dev/null; then
            echo "MISSING developed: $f/T3I_$nn.JPG"; bad=$((bad + 1)); continue
        fi
        "$TOOL" grain "$OUT/photos/P$p.jpg" "$OUT/ref/host_${f}_$nn.jpg" --strength 2.0 --size 1.5 --halation 0.6 --hal-threshold 200 --hal-radius 24 --seed "$((10#$nn))" 2>/dev/null
        if cmp -s "$OUT/ref/dev_${f}_$nn.jpg" "$OUT/ref/host_${f}_$nn.jpg" && djpeg -strict "$OUT/ref/dev_${f}_$nn.jpg" >/dev/null 2>"$OUT/ref/djpeg.err"; then
            ok=$((ok + 1))
        else
            echo "FAIL developed differs from the host tool or is not clean: $f/T3I_$nn.JPG ($(md5sum <"$OUT/ref/dev_${f}_$nn.jpg" | cut -c1-12) vs $(md5sum <"$OUT/ref/host_${f}_$nn.jpg" | cut -c1-12))"
            bad=$((bad + 1))
        fi
    done
    echo "developed byte-identical to the host tool, originals unchanged, djpeg -strict clean: $ok of $# (bad: $bad)"
    local leftovers
    leftovers=$($FAT ls "$img" /T3IFILM | grep -E '\.(PRT|TMP)' || true)
    for d in $($FAT ls "$img" /T3IFILM/DEV 2>/dev/null | awk '/<DIR>/{print $1}'); do
        leftovers="$leftovers$($FAT ls "$img" "/T3IFILM/DEV/$d" | grep -E '\.(PRT|TMP)' || true)"
    done
    echo "leftover .PRT/.TMP: ${leftovers:-none}"
    echo "DCIM entries in the numbered folders that are not IMG_: $($FAT ls "$img" /DCIM | awk '/<DIR>/ && /^[0-9][0-9][0-9]/{print $1}' | while read -r d; do $FAT ls "$img" "/DCIM/$d" | grep -v '^IMG_' || true; done | wc -l)"
    dd if="$img" of="$OUT/part.img" bs=512 skip=2048 status=none
    fsck.fat -n "$OUT/part.img" >"$OUT/fsck.txt" 2>&1 && echo "fsck.fat -n: clean" || { echo "fsck.fat -n reports:"; sed 's/^/    /' "$OUT/fsck.txt"; }
    rm -f "$OUT/part.img"
    [ "$bad" -eq 0 ]
}

showlog() {     # the darkroom's lines of LOG.TXT, saved next to the image
    $FAT get "$1" /T3IFILM/LOG.TXT >"$OUT/$2.LOG.TXT" 2>/dev/null || echo "(no LOG.TXT)" >"$OUT/$2.LOG.TXT"
    echo "LOG.TXT: $(wc -l <"$OUT/$2.LOG.TXT") lines, queue rewrites $(grep -c 'queue rewrite' "$OUT/$2.LOG.TXT"), developed $(grep -c ' developed IMG_' "$OUT/$2.LOG.TXT"), -> $OUT/$2.LOG.TXT"
}

PHOTOS=(); for i in $(seq 1 $NPHOTO); do PHOTOS+=("100CANON:$i:$i"); done

case ${1:-} in
full)
    gen_photos
    python3 -I tools/mkqueue.py --mark 100CANON 0 "$OUT/q0.dat"
    img=$(mk_image full "$OUT/q0.dat" "${PHOTOS[@]}")
    t0=$SECONDS
    start_qemu "$img" 900 full
    secs=$(wait_done "$img" "$NPHOTO" 800) || { stop_qemu; die "full run did not finish in 800 s; see $OUT/full.serial"; }
    sleep 3; stop_qemu
    echo "$((SECONDS - t0))" >"$OUT/full.wall"
    echo "item 1: all $NPHOTO developed, $secs s after launch (QEMU wall time $(cat "$OUT/full.wall") s incl. docker start)"
    echo "$secs" >"$OUT/full.secs"
    cp "$OUT/first.t" "$OUT/full.first"
    echo "develop phase: first developed file after $(cat "$OUT/first.t") s, all done after $secs s"
    verify "$img" "${PHOTOS[@]}"
    showlog "$img" full
    ;;
kill|killn)
    arg=${2:?percent, or count for killn}
    gen_photos
    python3 -I tools/mkqueue.py --mark 100CANON 0 "$OUT/q0.dat"
    if [ "$1" = kill ]; then
        label=kill$arg
        total=$(cat "$OUT/full.secs" 2>/dev/null) || die "run 'full' first"
        first=$(cat "$OUT/full.first")
        # PCT percent of the develop phase (first developed file .. last), counted from QEMU's launch like the full run
        kill_at=$(awk -v f="$first" -v t="$total" -v p="$arg" 'BEGIN{printf "%.1f", f + (t - f) * p / 100}')
        img=$(mk_image "$label" "$OUT/q0.dat" "${PHOTOS[@]}")
        start_qemu "$img" 240 "$label-1" --mon-at "$kill_at" quit
        wait "$RUNPID" 2>/dev/null || true; RUNPID=
        echo "item 2: QEMU quit at $kill_at s after launch ($arg% of the develop phase $first..$total s)"
    else
        # quit the moment the Nth developed file shows up on the card: that is before the queue's "done" rewrite, the
        # window between the rename and the queue write
        label=killn$arg
        img=$(mk_image "$label" "$OUT/q0.dat" "${PHOTOS[@]}")
        start_qemu "$img" 240 "$label-1" --mon-at 9999 "info status"      # (opens the monitor socket)
        t0=$SECONDS
        until [ "$($FAT ls "$img" /T3IFILM/DEV/100CANON 2>/dev/null | grep -c '\.JPG')" -ge "$arg" ]; do
            [ $((SECONDS - t0)) -lt 200 ] || { stop_qemu; die "no developed file after 200 s; see $OUT/$label-1.serial"; }
            sleep 0.1
        done
        docker exec "t3i-qemu-$RUNPID" python3 -c "import socket,time;s=socket.socket(socket.AF_UNIX);s.connect('/work/mon.sock');s.sendall(b'quit\n');time.sleep(0.5)" >/dev/null 2>&1 || true
        wait "$RUNPID" 2>/dev/null || true; RUNPID=
        echo "item 2: QEMU quit when developed file number $arg appeared"
    fi
    echo "state after the cut: $($FAT ls "$img" /T3IFILM/DEV/100CANON 2>/dev/null | grep -c '\.JPG') developed, partial files: $($FAT ls "$img" /T3IFILM/DEV/100CANON 2>/dev/null | grep -c '\.PRT'), QUEUE.TMP: $($FAT ls "$img" /T3IFILM | grep -c 'QUEUE.TMP')"
    $FAT get "$img" /T3IFILM/QUEUE.DAT 2>/dev/null | sed 's/^/    /' | head -6 || true
    cp "$img" "$OUT/$label.cut.img"
    dd if="$img" of="$OUT/part.img" bs=512 skip=2048 status=none
    fsck.fat -n "$OUT/part.img" >"$OUT/fsck-cut-$label.txt" 2>&1 || true
    rm -f "$OUT/part.img"
    echo "fsck after the cut: $(grep -ciE 'lost|orphan|free cluster' "$OUT/fsck-cut-$label.txt") note lines; other messages: $(grep -viE 'lost|orphan|free cluster|^fsck|^/dev|clusters|^[0-9 ]+files' "$OUT/fsck-cut-$label.txt" | head -5 | tr '\n' '|')"
    start_qemu "$img" 900 "$label-2"
    secs=$(wait_done "$img" "$NPHOTO" 800) || { stop_qemu; die "the second boot did not finish; see $OUT/$label-2.serial"; }
    sleep 3; stop_qemu
    echo "after the reboot: finished in $secs s"
    verify "$img" "${PHOTOS[@]}"
    showlog "$img" "$label"
    echo "boot lines after the cut: $(grep -E 'boot: (swept|queue|QUEUE)|already developed' "$OUT/$label.LOG.TXT" | sed 's/^dark t=[0-9]* //' | tr '\n' ';')"
    ;;
stale)
    gen_photos
    python3 -I tools/mkqueue.py --mark 100CANON 0 "$OUT/q0.dat"
    img=$(mk_image stale "$OUT/q0.dat" "100CANON:1:1" "100CANON:2:2" "100CANON:3:3")
    printf 'half a developed file' >"$OUT/junk.prt"
    $FAT mkdir "$img" /T3IFILM/DEV; $FAT mkdir "$img" /T3IFILM/DEV/100CANON
    $FAT put "$img" "$OUT/junk.prt" /T3IFILM/DEV/100CANON/T3I_0002.PRT
    $FAT put "$img" "$OUT/junk.prt" /T3IFILM/DEV/T3I_0001.PRT
    start_qemu "$img" 600 stale
    secs=$(wait_done "$img" 3 500) || { stop_qemu; die "stale run did not finish; see $OUT/stale.serial"; }
    sleep 3; stop_qemu
    echo "item 2b: two stale .PRT files at boot (one in DEV/100CANON, one in the flat M4 DEV): developed 3 photos in $secs s"
    verify "$img" "100CANON:1:1" "100CANON:2:2" "100CANON:3:3"
    showlog "$img" stale
    grep -E 'swept' "$OUT/stale.LOG.TXT" | sed 's/^/    /'
    ;;
bad)
    gen_photos
    python3 -I tools/mkqueue.py --mark 100CANON 0 --bad-sum "$OUT/qbad.dat"
    img=$(mk_image bad "$OUT/qbad.dat" "100CANON:1:1" "100CANON:2:2" "100CANON:3:3")
    start_qemu "$img" 240 bad
    t0=$SECONDS
    while ! $FAT get "$img" /T3IFILM/QUEUE.DAT 2>/dev/null | grep -q '^MARK 100CANON 0003'; do
        [ $((SECONDS - t0)) -lt 200 ] || { stop_qemu; die "no first-enable queue after 200 s; see $OUT/bad.serial"; }
        sleep 1
    done
    sleep 20; stop_qemu
    echo "item 3a: QUEUE.BAD present: $($FAT ls "$img" /T3IFILM | grep -c QUEUE.BAD); new queue:"
    $FAT get "$img" /T3IFILM/QUEUE.DAT | sed 's/^/    /'
    echo "QUEUE.BAD is the damaged original: $($FAT get "$img" /T3IFILM/QUEUE.BAD | head -c 200 | tr '\n' '|')"
    echo "developed files (first enable: old photos are not backfilled, expect 0): $($FAT ls "$img" /T3IFILM/DEV 2>/dev/null | grep -c . || true)"
    showlog "$img" bad
    grep -E 'boot:|first enable' "$OUT/bad.LOG.TXT" | sed 's/^/    /'
    ;;
tmp)
    gen_photos
    python3 -I tools/mkqueue.py --mark 100CANON 0 "$OUT/qtmp.dat"
    img=$(mk_image tmp "tmp:$OUT/qtmp.dat" "100CANON:1:1" "100CANON:2:2" "100CANON:3:3")
    echo "item 3b: before: QUEUE.DAT present: $($FAT ls "$img" /T3IFILM | grep -c 'QUEUE.DAT'), QUEUE.TMP present: $($FAT ls "$img" /T3IFILM | grep -c 'QUEUE.TMP')"
    start_qemu "$img" 600 tmp
    secs=$(wait_done "$img" 3 500) || { stop_qemu; die "recovered queue did not finish; see $OUT/tmp.serial"; }
    sleep 3; stop_qemu
    echo "recovered and developed 3 photos in $secs s; after: QUEUE.TMP present: $($FAT ls "$img" /T3IFILM | grep -c 'QUEUE.TMP')"
    verify "$img" "100CANON:1:1" "100CANON:2:2" "100CANON:3:3"
    showlog "$img" tmp
    grep -E 'boot:' "$OUT/tmp.LOG.TXT" | sed 's/^/    /'
    ;;
folders)
    gen_photos
    python3 -I tools/mkqueue.py --mark 100CANON 9997 "$OUT/qfold.dat"
    T=("100CANON:9998:1" "100CANON:9999:2" "101CANON:1:3" "101CANON:2:4")
    img=$(mk_image folders "$OUT/qfold.dat" "${T[@]}")
    start_qemu "$img" 600 folders
    secs=$(wait_done "$img" 4 500) || { stop_qemu; die "folders run did not finish; see $OUT/folders.serial"; }
    sleep 3; stop_qemu
    echo "item 4: four photos across two folders developed in $secs s"
    echo "DEV/100CANON: $($FAT ls "$img" /T3IFILM/DEV/100CANON | awk '{print $1}' | tr '\n' ' ')"
    echo "DEV/101CANON: $($FAT ls "$img" /T3IFILM/DEV/101CANON | awk '{print $1}' | tr '\n' ' ')"
    verify "$img" "${T[@]}"
    $FAT get "$img" /T3IFILM/QUEUE.DAT | sed 's/^/    /'
    showlog "$img" folders
    ;;
*)
    sed -n '2,12p' "$0"; exit 2 ;;
esac
