# qemu-eos (Magic Lantern's QEMU fork, branch qemu-eos-v4.2.1) for emulating the 600D.
# QEMU 4.2 predates Arch's current gcc/glibc, so it is built on Ubuntu 20.04 (gcc 9).
# Upstream's own builder (magiclantern/docker_builder/dockerfile_4_2_1) uses Debian
# stretch, whose apt mirrors are gone.
#
# No Canon ROMs are in this image. They are mounted read-only at run time
# (tools/qemu/run.sh), from ~/t3i-roms/ by default.
FROM ubuntu:20.04

ARG DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -qy --no-install-recommends \
        build-essential pkg-config python3 python3-pil ca-certificates curl xz-utils \
        flex bison libglib2.0-dev libpixman-1-dev zlib1g-dev libfdt-dev libcapstone-dev \
    && rm -rf /var/lib/apt/lists/*

# Pinned sources. GitHub tarballs of a fixed commit; the sha256 guards against changes.
# keycodemapdb is the one git submodule configure insists on (the tarball lacks submodules).
ARG QEMU_EOS_COMMIT=4b667a1d3c08ab7a55835d15ddbd884fa754946d
ARG QEMU_EOS_SHA256=92604e7593ecc14c2339898d249b5689d6bbb4cf692f3c7db4d41f9b6cb48af7
ARG KEYCODEMAPDB_COMMIT=6b3d716e2b6472eb7189d3220552280ef3d832ce
ARG KEYCODEMAPDB_SHA256=c61611a13bb6e7eb6889e63c99ce8d91353eb3f6c58a9ccaffea5f1c511d413a

WORKDIR /opt/qemu-eos
RUN set -eux; \
    curl -fsSL -o qemu-eos.tgz https://codeload.github.com/reticulatedpines/qemu-eos/tar.gz/${QEMU_EOS_COMMIT}; \
    echo "${QEMU_EOS_SHA256}  qemu-eos.tgz" | sha256sum -c -; \
    curl -fsSL -o keycodemapdb.tgz https://codeload.github.com/qemu/keycodemapdb/tar.gz/${KEYCODEMAPDB_COMMIT}; \
    echo "${KEYCODEMAPDB_SHA256}  keycodemapdb.tgz" | sha256sum -c -; \
    mkdir src; tar xzf qemu-eos.tgz -C src --strip-components=1; \
    tar xzf keycodemapdb.tgz -C src/ui/keycodemapdb --strip-components=1; \
    rm qemu-eos.tgz keycodemapdb.tgz; \
    echo "${QEMU_EOS_COMMIT}" > src/QEMU_EOS_COMMIT

# Same configure line as upstream's README, minus GTK (we display over VNC from the
# container) and minus user-mode networking (needs the slirp submodule; unused).
RUN set -eux; mkdir build; cd build; \
    ../src/configure --target-list=arm-softmmu --enable-plugins --disable-docs \
        --enable-vnc --disable-gtk --disable-sdl --disable-slirp --enable-capstone=system; \
    make -j"$(nproc)"; \
    make plugins; \
    mkdir -p arm-softmmu/plugins; \
    cp tests/plugin/libmagiclantern.so arm-softmmu/plugins/

ENV PATH=/opt/qemu-eos/build/arm-softmmu:$PATH
# Unprivileged by default; run.sh also passes the host uid so mounted files stay mbito's.
RUN useradd -m qemu
USER qemu
WORKDIR /work
CMD ["qemu-system-arm", "--version"]
