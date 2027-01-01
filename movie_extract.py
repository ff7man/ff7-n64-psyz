#!/usr/bin/env python3
"""Convert FF7 (PS1, USA) FMV streams to standard raw STR plus camera data.

Each video frame in these movies starts with a 40-byte camera block ahead of
the ordinary MDEC bitstream. This tool removes the block from every frame,
fixes the STR headers to match, and stores the blocks in a side file.

usage: movie_extract.py disc.bin fs_dir out_dir NAME...
"""
import json
import os
import struct
import sys

SECTOR = 2352
SUBHEADER = 16                    # file, channel, submode, coding (twice)
HEADER = 24                       # STR video header
PAYLOAD = HEADER + 32
CHUNK = 2016
CAMERA = 40
STR_MAGIC = b"\x60\x01\x01\x80"   # u16 0x0160, u16 0x8001
MDEC_MAGIC = b"\x00\x38"          # u16 0x3800

SM_VIDEO = 0x02
SM_AUDIO = 0x04
SM_DATA = 0x08


def _read_movie(disc_path, fs_dir, name):
    """Return the raw sectors of MOVIE/<name> as one bytearray."""
    with open(os.path.join(fs_dir, "_files.json"), encoding="utf-8") as f:
        files = json.load(f)
    key = "MOVIE/" + name
    if key not in files:
        raise KeyError("%s is not listed in _files.json" % key)
    count = (files[key]["size"] + 2047) // 2048
    with open(disc_path, "rb") as disc:
        disc.seek(files[key]["lba"] * SECTOR)
        data = bytearray(disc.read(count * SECTOR))
    if len(data) != count * SECTOR:
        raise ValueError("%s: disc image is truncated" % name)
    return data


def _rewrite_frame(data, name, number, chunks, untyped):
    """Strip the camera block from one frame in place and return it.

    chunks maps chunk index to the byte offset of its sector in data.
    untyped marks the variant whose video sectors carry no type bit in the
    subheader and are spread over several channels (HWINDJET.MOV).
    """
    offsets = [chunks[i] for i in range(len(chunks))]
    payload = b"".join(data[o + PAYLOAD:o + PAYLOAD + CHUNK] for o in offsets)
    size = struct.unpack_from("<I", data, offsets[0] + HEADER + 12)[0]

    if not CAMERA + 8 <= size <= len(payload):
        raise ValueError("%s frame %d: bad frame size %d" % (name, number, size))
    if payload[CAMERA + 2:CAMERA + 4] != MDEC_MAGIC:
        raise ValueError("%s frame %d: no MDEC header after the camera block"
                         % (name, number))

    camera = payload[:CAMERA]
    stream = payload[CAMERA:] + bytes(CAMERA)

    for index, o in enumerate(offsets):
        data[o + PAYLOAD:o + PAYLOAD + CHUNK] = \
            stream[index * CHUNK:(index + 1) * CHUNK]
        # The frame size counts the camera block.
        struct.pack_into("<I", data, o + HEADER + 12, size - CAMERA)
        # The header repeats the first 8 payload bytes.
        data[o + HEADER + 20:o + HEADER + 28] = stream[:8]
        if untyped:
            for s in (o + SUBHEADER, o + SUBHEADER + 4):
                data[s + 1] = 1
                data[s + 2] |= SM_DATA
    return camera


def convert(disc_path, fs_dir, name, out_dir):
    """Write out_dir/<name>.str and .cam; return the number of video frames.

    Sectors keep their order and count. Non-video sectors (XA audio, filler)
    are copied unchanged. The EDC/ECC of rewritten sectors is not recomputed.
    """
    data = _read_movie(disc_path, fs_dir, name)
    cameras = []
    current = None                # (frame number, chunk count, size, untyped)
    chunks = {}

    for o in range(0, len(data), SECTOR):
        submode = data[o + SUBHEADER + 2]
        if submode & SM_AUDIO or data[o + HEADER:o + HEADER + 4] != STR_MAGIC:
            continue
        index, total, number, size = struct.unpack_from("<HHII", data,
                                                        o + HEADER + 4)
        info = (number, total, size, not submode & (SM_VIDEO | SM_DATA))
        if current is None:
            current = info
        if info != current or index >= total or index in chunks:
            raise ValueError("%s: inconsistent or incomplete frame %d near "
                             "sector %d" % (name, current[0], o // SECTOR))
        chunks[index] = o
        if len(chunks) == total:
            cameras.append(_rewrite_frame(data, name, number, chunks,
                                          info[3]))
            current = None
            chunks = {}

    if current is not None:
        raise ValueError("%s: last frame %d is incomplete" % (name, current[0]))
    if not cameras:
        raise ValueError("%s: no video frames found" % name)

    os.makedirs(out_dir, exist_ok=True)
    base = os.path.join(out_dir, name)
    with open(base + ".str", "wb") as f:
        f.write(data)
    with open(base + ".cam", "wb") as f:
        f.write(b"".join(cameras))
    return len(cameras)


def main(argv):
    if len(argv) < 5:
        sys.stderr.write("usage: movie_extract.py disc.bin fs_dir out_dir "
                         "NAME...\n")
        return 2
    disc_path, fs_dir, out_dir = argv[1:4]
    status = 0
    for name in argv[4:]:
        try:
            print("%s: %d frames" % (name, convert(disc_path, fs_dir, name,
                                                   out_dir)))
        except (OSError, KeyError, ValueError) as error:
            sys.stderr.write("%s: %s\n" % (name, error))
            status = 1
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv))
