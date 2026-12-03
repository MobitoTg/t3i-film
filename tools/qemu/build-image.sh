#!/usr/bin/env bash
# Build the qemu-eos Docker image (first build about 7 min on the T440p; reruns hit the cache).
set -euo pipefail
cd "$(dirname "$0")"
IMAGE=${T3I_QEMU_IMAGE:-t3i-film/qemu-eos:4.2.1}
start=$(date +%s)
docker build -t "$IMAGE" .
echo "built $IMAGE in $(( $(date +%s) - start )) s"
docker run --rm "$IMAGE" qemu-system-arm --version
