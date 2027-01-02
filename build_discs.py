#!/usr/bin/env python3
"""Step 2 of the three-disc build, run on the build host (libdragon tools).

disc_work/ (from extract_discs.py) + dfs_root/movie -> dat_root/, which
pack_dat.py turns into ff7.dat:
  cd/, movie/, cd_toc.bin            disc 1
  dN/cd/, dN/movie/, cd_tocN.bin     disc N (cd/ only holds what differs)
"""
import json
import os
import shutil
import struct
import subprocess
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor

import build_n64_assets as A

HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.join(HERE, "disc_work")
OUT = os.path.join(HERE, "dat_root")
N64_INST = os.environ.get("N64_INST", os.path.join(HERE, "n64_inst"))
BIN = os.path.join(N64_INST, "bin")


def root(d):
    return OUT if d == 1 else os.path.join(OUT, "d%d" % d)


def convert_file(job):
    d, path, keep_magic = job
    sub = "" if d == 1 else "d%d" % d
    with open(os.path.join(WORK, "raw", sub, "cd", path), "rb") as f:
        raw = f.read()
    # Overlays and data the converter knows nothing about stay as on the disc.
    if path.startswith(("WORLD/", "MINI/", "SNOVA/", "MOVIE/")) or (path.startswith("MAGIC/") and path not in keep_magic):
        conv = raw
    else:
        conv = A.convert_asset(path, raw, os.path.join(BIN, "mkasset"))
    dst = os.path.join(root(d), "cd", path)
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    with open(dst, "wb") as f:
        f.write(conv)


def encode_mpeg1(key):
    """MPEG-1 video for a movie too heavy to decode as H.264 at 15 fps.

    -strict -1 lets ffmpeg write 15 fps, which MPEG-1 has no code for; the player
    takes the frame rate from the game.
    """
    src = os.path.join(WORK, "mv", key)
    out = os.path.join(WORK, "enc")
    m1v = os.path.join(out, key + ".m1v")
    if not os.path.exists(m1v):
        subprocess.run([os.path.join(BIN, "videoconv64"), "--no-progress", "--no-audio", "-c", "mpeg1", "-q", "40",
                        "-r", "15", "-w", "320", "--profile", "none", "--ffmpeg-opts", "-strict -1",
                        "-o", out, src + ".mkv"],
                       check=True, env=dict(os.environ, N64_INST=N64_INST), capture_output=True)
    return m1v


def encode_movie(key):
    """Encoder settings of the "h264-small" profile of the pepasoft FF7 N64 builder."""
    src = os.path.join(WORK, "mv", key)
    out = os.path.join(WORK, "enc")
    if not os.path.exists(os.path.join(out, key + ".done")):
        env = dict(os.environ, N64_INST=N64_INST)
        subprocess.run([os.path.join(BIN, "videoconv64"), "--no-progress", "--no-audio", "-c", "h264", "-q", "60",
                        "-r", "15", "-w", "320", "--profile", "none", "-o", out, src + ".mkv"],
                       check=True, env=env, capture_output=True)
        if os.path.exists(src + ".wav"):
            subprocess.run([os.path.join(BIN, "audioconv64"), "--wav-compress", "ulc,quality=75",
                            "--wav-resample", "32000", "-o", out, src + ".wav"],
                           check=True, env=env, capture_output=True)
        open(os.path.join(out, key + ".done"), "w").close()


def main():
    with open(os.path.join(WORK, "discs.json")) as f:
        info = json.load(f)
    keep_magic = set(A.load_magic_metadata()[1])
    shutil.rmtree(OUT, ignore_errors=True)

    jobs = [(int(d), p, keep_magic) for d, files in info["files"].items() for p, _, _, own in files if own]
    with ProcessPoolExecutor() as ex:
        list(ex.map(convert_file, jobs, chunksize=8))
    print("converted", len(jobs), "files", flush=True)

    keys = sorted({k for ids in info["movies"].values() for k in ids.values()})
    os.makedirs(os.path.join(WORK, "enc"), exist_ok=True)
    # Disc 1 movies that the ROM already has stay byte-for-byte what they were.
    old = os.path.join(HERE, "dfs_root", "movie")
    reuse = {k: int(i) for i, k in info["movies"]["1"].items() if os.path.exists(os.path.join(old, "m%03d.h264" % int(i)))}
    with ThreadPoolExecutor(os.cpu_count()) as ex:
        list(ex.map(encode_movie, [k for k in keys if k not in reuse]))
    print("movies:", len(keys) - len(reuse), "encoded,", len(reuse), "reused", flush=True)

    # The opening movie (disc 1, id 53) also gets an MPEG-1 stream, which the
    # player prefers to the H.264 one.
    mpeg1 = {k: encode_mpeg1(k) for k in [info["movies"]["1"]["53"]]}

    for d, ids in info["movies"].items():
        d = int(d)
        mdir = os.path.join(root(d), "movie")
        os.makedirs(mdir, exist_ok=True)
        for i, key in ids.items():
            name = os.path.join(mdir, "m%03d" % int(i))
            if key in mpeg1:
                shutil.copyfile(mpeg1[key], name + ".m1v")
            if key in reuse:
                for ext in (".h264", ".wav64", ".cam", "t.h264", "t.cam"):
                    src = os.path.join(old, "m%03d%s" % (reuse[key], ext))
                    if os.path.exists(src):
                        shutil.copyfile(src, name + ext)
            else:
                shutil.copyfile(os.path.join(WORK, "enc", key + ".h264"), name + ".h264")
                wav = os.path.join(WORK, "enc", key + ".wav64")
                if os.path.exists(wav):
                    shutil.copyfile(wav, name + ".wav64")
                shutil.copyfile(os.path.join(WORK, "mv", key + ".cam"), name + ".cam")

    for d, files in info["files"].items():
        d = int(d)
        sizes = {}
        entries = []
        for path, sec, size, own in files:
            p = os.path.join(root(d if own else 1), "cd", path)
            sizes[sec] = (path, os.path.getsize(p))
            entries.append(struct.pack(">III48s", sec, max(1, (size + 2047) // 2048), sizes[sec][1], path.encode()))
        with open(os.path.join(OUT, "cd_toc.bin" if d == 1 else "cd_toc%d.bin" % d), "wb") as f:
            f.write(struct.pack(">II", 0x43445443, len(entries)) + b"".join(entries))
        if d == 1:
            # YAMADA.BIN (the same on all discs) holds the packed sizes of the gzip overlays
            yp = os.path.join(OUT, "cd", "INIT/YAMADA.BIN")
            with open(yp, "rb") as f:
                yb = bytearray(f.read())
            for off in range(0, min(len(yb), 80), 8):
                loc, length = struct.unpack_from(">II", yb, off)
                if loc in sizes and sizes[loc][0] in A.GZ_HEADER_OVERLAYS and sizes[loc][1] != length:
                    struct.pack_into(">I", yb, off + 4, sizes[loc][1])
            with open(yp, "wb") as f:
                f.write(yb)
    print("done")


if __name__ == "__main__":
    main()
