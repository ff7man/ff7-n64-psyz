#!/usr/bin/env python3
"""Step 1 of the three-disc build, run where the disc images and ffmpeg 9 are.

disc_work/raw/cd/<path>      disc 1 files (no FMV streams)
disc_work/raw/dN/cd/<path>   disc N files that differ from disc 1
disc_work/mv/<key>.{mkv,wav,cam}  one per distinct FMV
disc_work/discs.json         file lists (TOC order) and movie id -> key
"""
import hashlib
import json
import os
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
# movie_extract.py comes from the third-party FF7 N64 builder (not included here)
BUILDER = os.environ.get("FF7_BUILDER_DIR", os.path.join(HERE, "..", "ff7_builder_source"))
sys.path.insert(0, os.path.join(BUILDER, "tools", "convert"))
from build_n64_assets import parse_record, read_sectors, walk_iso  # noqa: E402
import movie_extract  # noqa: E402

DISCS = os.path.join(os.environ.get("FF7_DISC_DIR", os.path.join(HERE, "discs")),
                     "Final Fantasy VII (USA) (Disc %d).bin")
WORK = os.path.join(HERE, "disc_work")


def is_stream(path):
    return path.startswith("MOVIE/") and (path.endswith((".MOV", ".STR", ".HTM")) or path == "MOVIE/NULL1MIN.DAT")


def cam_to_be(cam):
    """40 bytes per frame: s16 matrix, s32 translation at +20, s16 rest."""
    b = bytearray(cam)
    for f in range(0, len(b), 40):
        for o in list(range(0, 20, 2)) + list(range(32, 40, 2)):
            b[f + o:f + o + 2] = cam[f + o:f + o + 2][::-1]
        for o in range(20, 32, 4):
            b[f + o:f + o + 4] = cam[f + o:f + o + 4][::-1]
    return bytes(b)


def encode_source(job):
    key, disc, fsdir, name = job
    base = os.path.join(WORK, "mv", key)
    if os.path.exists(base + ".done"):
        return
    movie_extract.convert(disc, fsdir, name, fsdir)
    src = os.path.join(fsdir, name + ".str")
    with open(os.path.join(fsdir, name + ".cam"), "rb") as f:
        cam = f.read()
    with open(base + ".cam", "wb") as f:
        f.write(cam_to_be(cam))
    ff = ["ffmpeg", "-v", "error", "-y", "-f", "psxstr", "-i", src]
    subprocess.run(ff + ["-an", "-c:v", "ffv1", base + ".mkv"], check=True)
    probe = subprocess.run(["ffprobe", "-v", "error", "-f", "psxstr", "-show_entries", "stream=codec_type",
                            "-of", "csv=p=0", src], capture_output=True, text=True).stdout
    if "audio" in probe:
        subprocess.run(ff + ["-vn", "-c:a", "pcm_s16le", base + ".wav"], check=True)
    os.remove(src)
    open(base + ".done", "w").close()


def main():
    os.makedirs(os.path.join(WORK, "mv"), exist_ok=True)
    out = {"files": {}, "movies": {}}
    disc1 = {}
    jobs = {}
    for d in (1, 2, 3):
        disc = DISCS % d
        with open(disc, "rb") as img:
            _, rs, rz, _ = parse_record(read_sectors(img, 16, 1), 156)
            files = sorted(walk_iso(img, rs, rz), key=lambda x: x[1])
            fsdir = os.path.join(WORK, "fs%d" % d)
            os.makedirs(fsdir, exist_ok=True)
            with open(os.path.join(fsdir, "_files.json"), "w") as f:
                json.dump({p: {"lba": s, "size": z} for p, s, z in files}, f)
            listed = []
            table = b""
            for path, sec, size in files:
                if is_stream(path):
                    continue
                data = read_sectors(img, sec, (size + 2047) // 2048)[:size]
                if path == "MINT/MOVIE_ID.BIN":
                    table = data
                digest = hashlib.md5(data).hexdigest()
                if d == 1:
                    disc1[path] = digest
                own = d == 1 or disc1.get(path) != digest
                listed.append([path, sec, size, own])
                if own:
                    dst = os.path.join(WORK, "raw", "" if d == 1 else "d%d" % d, "cd", path)
                    os.makedirs(os.path.dirname(dst), exist_ok=True)
                    with open(dst, "wb") as f:
                        f.write(data)
            out["files"][d] = listed

            by_lba = {s: (p, z) for p, s, z in files}
            ids = {}
            for i in range(len(table) // 20):
                lba = struct.unpack_from("<I", table, i * 20)[0]
                path, size = by_lba.get(lba, ("", 0))
                if not path.endswith((".MOV", ".STR")):
                    continue
                img.seek(lba * 2352)
                h = hashlib.md5()
                for _ in range((size + 2047) // 2048):
                    h.update(img.read(2352)[16:])  # skip sync and address
                key = h.hexdigest()[:16]
                ids[i] = key
                jobs.setdefault(key, (key, disc, fsdir, path[6:]))
            out["movies"][d] = ids
        print("disc", d, len(out["files"][d]), "files,", len(ids), "movies", flush=True)

    with open(os.path.join(WORK, "discs.json"), "w") as f:
        json.dump(out, f)
    print("decoding", len(jobs), "distinct movies", flush=True)
    with ThreadPoolExecutor(4) as ex:
        list(ex.map(encode_source, jobs.values()))
    print("done")


if __name__ == "__main__":
    main()
