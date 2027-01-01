#!/usr/bin/env python3
"""Pack the converted game files (dfs_root) into one ff7.dat for the SD card.

Big-endian layout: "FF7D", version, count, 0; then count entries of
(FNV-1a hash of "/path", offset, size) sorted by hash; then the files,
each aligned to 512 bytes (one SD sector).
"""
import hashlib
import os
import struct
import sys

ALIGN = 512


def fnv1a(s):
    h = 0x811C9DC5
    for b in s.encode():
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h


def main(root, out):
    files = {}
    for d, _, names in os.walk(root):
        for n in names:
            path = os.path.join(d, n)
            key = "/" + os.path.relpath(path, root).replace(os.sep, "/")
            h = fnv1a(key)
            if h in files:
                sys.exit("hash collision: %s and %s" % (key, files[h][0]))
            files[h] = (key, path, os.path.getsize(path))

    pos = (16 + 12 * len(files) + ALIGN - 1) // ALIGN * ALIGN
    table = bytearray(struct.pack(">4sIII", b"FF7D", 1, len(files), 0))
    offsets = []
    seen = {}  # files with the same content (shared by the discs) are stored once
    for h in sorted(files):
        size = files[h][2]
        with open(files[h][1], "rb") as src:
            digest = (size, hashlib.md5(src.read()).digest())
        if digest not in seen:
            seen[digest] = pos
            offsets.append((pos, files[h][1]))
            pos += (size + ALIGN - 1) // ALIGN * ALIGN
        table += struct.pack(">III", h, seen[digest], size)

    with open(out, "wb") as f:
        f.write(table)
        for off, path in offsets:
            f.seek(off)
            with open(path, "rb") as src:
                f.write(src.read())
        f.truncate(pos)
    print("%s: %d files, %d bytes" % (out, len(files), pos))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
