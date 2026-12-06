#!/usr/bin/env python3
"""Minimal FAT32 file access for raw SD card images, no root and no mtools.

An MBR-partitioned or bare FAT32 image file is edited in place.  Only what the
card layout needs: 8.3 uppercase names, mkdir, put, get, ls.  Long names are
skipped when reading.  Block devices are refused: image files only.

  fatimg.py mkdir IMG /T3IFILM
  fatimg.py put   IMG SRC /AUTOEXEC.BIN
  fatimg.py get   IMG /T3IFILM/LOG.TXT          (writes to stdout)
  fatimg.py ls    IMG /T3IFILM
"""
import os
import re
import stat
import struct
import sys

NAME_RE = re.compile(r"^[A-Z0-9_~$-]{1,8}(\.[A-Z0-9_~$-]{1,3})?$")
EOC = 0x0FFFFFFF
STAMP_DATE = (2026 - 1980) << 9 | 1 << 5 | 1  # fixed 2026-01-01: reproducible images


class FatError(Exception):
    pass


class Fat32:
    def __init__(self, path):
        st = os.stat(path)
        if not stat.S_ISREG(st.st_mode):
            raise FatError("%s is not a regular file (image files only)" % path)
        self.f = open(path, "r+b")
        mbr = self._read(0, 512)
        self.base = 0
        if mbr[0x52:0x5A] != b"FAT32   " and mbr[510:512] == b"\x55\xaa":
            lba = struct.unpack_from("<I", mbr, 0x1BE + 8)[0]
            if lba == 0:
                raise FatError("no partition 1 in the MBR")
            self.base = lba * 512
        vbr = self._read(self.base, 512)
        if vbr[0x52:0x5A] != b"FAT32   ":
            raise FatError("not a FAT32 volume")
        (self.bps,) = struct.unpack_from("<H", vbr, 0x0B)
        self.spc = vbr[0x0D]
        (reserved,) = struct.unpack_from("<H", vbr, 0x0E)
        self.nfats = vbr[0x10]
        (self.fatsz,) = struct.unpack_from("<I", vbr, 0x24)
        (self.root,) = struct.unpack_from("<I", vbr, 0x2C)
        (total,) = struct.unpack_from("<I", vbr, 0x20)
        self.fat_off = self.base + reserved * self.bps
        self.data_off = self.fat_off + self.nfats * self.fatsz * self.bps
        self.csize = self.spc * self.bps
        self.nclus = (total - reserved - self.nfats * self.fatsz) // self.spc
        self.fat = bytearray(self._read(self.fat_off, self.fatsz * self.bps))
        self.dirty = False

    def _read(self, off, n):
        self.f.seek(off)
        return self.f.read(n)

    def _write(self, off, data):
        self.f.seek(off)
        self.f.write(data)

    def close(self):
        if self.dirty:
            for i in range(self.nfats):
                self._write(self.fat_off + i * self.fatsz * self.bps, self.fat)
            # FSInfo counters: mark "unknown" rather than leave them stale.
            self._write(self.base + self.bps + 488, struct.pack("<II", 0xFFFFFFFF, 0xFFFFFFFF))
        self.f.close()

    # --- FAT chain helpers ---
    def _next(self, c):
        return struct.unpack_from("<I", self.fat, c * 4)[0] & 0x0FFFFFFF

    def _set(self, c, v):
        struct.pack_into("<I", self.fat, c * 4, v)
        self.dirty = True

    def _alloc(self):
        for c in range(3, self.nclus + 2):
            if self._next(c) == 0:
                self._set(c, EOC)
                self._write(self._coff(c), b"\0" * self.csize)
                return c
        raise FatError("image is full")

    def _coff(self, c):
        return self.data_off + (c - 2) * self.csize

    def _chain(self, c):
        out = []
        while 2 <= c < 0x0FFFFFF8:
            out.append(c)
            c = self._next(c)
        return out

    # --- directories ---
    def _entries(self, dircl):
        """Yield (name83, attr, first_cluster, size, abs_offset) for live entries."""
        for c in self._chain(dircl):
            blk = self._read(self._coff(c), self.csize)
            for i in range(0, self.csize, 32):
                e = blk[i:i + 32]
                if e[0] == 0:
                    return
                if e[0] == 0xE5 or e[11] == 0x0F or e[11] & 0x08:
                    continue
                base, ext = e[0:8].decode("latin1").rstrip(), e[8:11].decode("latin1").rstrip()
                name = base + ("." + ext if ext else "")
                cl = struct.unpack_from("<H", e, 20)[0] << 16 | struct.unpack_from("<H", e, 26)[0]
                yield name, e[11], cl, struct.unpack_from("<I", e, 28)[0], self._coff(c) + i

    def _find(self, dircl, name):
        for n, attr, cl, size, off in self._entries(dircl):
            if n == name:
                return attr, cl, size, off
        return None

    def _add_entry(self, dircl, name, attr, first, size):
        if not NAME_RE.match(name):
            raise FatError("only 8.3 uppercase names are supported: %s" % name)
        base, _, ext = name.partition(".")
        raw = base.ljust(8).encode("latin1") + ext.ljust(3).encode("latin1")
        ent = bytearray(32)
        ent[0:11] = raw
        ent[11] = attr
        struct.pack_into("<HHHHHHHI", ent, 14, 0, STAMP_DATE, STAMP_DATE, first >> 16,
                         0, STAMP_DATE, first & 0xFFFF, size)
        chain = self._chain(dircl)
        for c in chain:
            blk = self._read(self._coff(c), self.csize)
            for i in range(0, self.csize, 32):
                if blk[i] in (0, 0xE5):
                    self._write(self._coff(c) + i, bytes(ent))
                    return
        nc = self._alloc()
        self._set(chain[-1], nc)
        self._write(self._coff(nc), bytes(ent))

    def _walk(self, path):
        """Return (parent_cluster, leaf_name) after walking all but the last component."""
        parts = [p for p in path.split("/") if p]
        if not parts:
            raise FatError("empty path")
        cur = self.root
        for p in parts[:-1]:
            hit = self._find(cur, p)
            if not hit or not hit[0] & 0x10:
                raise FatError("no such directory: %s" % p)
            cur = hit[1]
        return cur, parts[-1]

    # --- public operations ---
    def mkdir(self, path):
        parent, name = self._walk(path)
        hit = self._find(parent, name)
        if hit:
            if hit[0] & 0x10:
                return  # idempotent
            raise FatError("%s exists and is a file" % path)
        c = self._alloc()
        self._add_entry(parent, name, 0x10, c, 0)
        pc = 0 if parent == self.root else parent
        for i, (n, tgt) in enumerate(((b".", c), (b"..", pc))):
            ent = bytearray(32)
            ent[0:11] = n.ljust(11)
            ent[11] = 0x10
            struct.pack_into("<HHHHHHHI", ent, 14, 0, STAMP_DATE, STAMP_DATE, tgt >> 16,
                             0, STAMP_DATE, tgt & 0xFFFF, 0)
            self._write(self._coff(c) + i * 32, bytes(ent))

    def put(self, path, data):
        parent, name = self._walk(path)
        if self._find(parent, name):
            raise FatError("%s already exists" % path)
        first = prev = 0
        for i in range(0, len(data), self.csize):
            c = self._alloc()
            self._write(self._coff(c), data[i:i + self.csize])
            if prev:
                self._set(prev, c)
            else:
                first = c
            prev = c
        self._add_entry(parent, name, 0x20, first, len(data))

    def _lookup(self, path):
        parts = [p for p in path.split("/") if p]
        if not parts:
            return 0x10, self.root, 0
        parent, name = self._walk(path)
        hit = self._find(parent, name)
        if not hit:
            raise FatError("not found: %s" % path)
        return hit[0], hit[1], hit[2]

    def get(self, path):
        attr, cl, size = self._lookup(path)
        if attr & 0x10:
            raise FatError("%s is a directory" % path)
        data = b"".join(self._read(self._coff(c), self.csize) for c in self._chain(cl))
        return data[:size]

    def ls(self, path):
        attr, cl, _ = self._lookup(path)
        if not attr & 0x10:
            raise FatError("%s is not a directory" % path)
        return [(n, bool(a & 0x10), s) for n, a, _c, s, _o in self._entries(cl) if n not in (".", "..")]


def main(argv):
    if len(argv) < 4 or argv[1] not in ("mkdir", "put", "get", "ls"):
        sys.stderr.write(__doc__)
        return 2
    cmd, img = argv[1], argv[2]
    try:
        v = Fat32(img)
        try:
            if cmd == "mkdir":
                v.mkdir(argv[3])
            elif cmd == "put":
                with open(argv[3], "rb") as src:
                    v.put(argv[4], src.read())
            elif cmd == "get":
                sys.stdout.buffer.write(v.get(argv[3]))
            else:
                for n, isdir, size in v.ls(argv[3]):
                    print("%-12s %s" % (n, "<DIR>" if isdir else size))
        finally:
            v.close()
    except (FatError, OSError) as e:
        sys.stderr.write("fatimg: %s\n" % e)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
