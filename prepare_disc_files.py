#!/usr/bin/env python3
"""Copy the parts of your disc 1 image that the build compiles in:

ff7-decomp/disks/us/SCUS_941.63          two GTE tables are read from it
ff7-decomp/asm/us/menu/data/*.s          save menu graphics

usage: python3 prepare_disc_files.py ["path/to/disc 1.bin"]
"""
import hashlib
import os
import sys

from build_n64_assets import DECOMP_DIR, DISC1_BIN, parse_record, read_sectors, walk_iso

SAVEMENU_SHA1 = "430d54dbe01d9a0c670b1d2d2b5c642bdd1b3199"  # config/us.yaml
DATA = (("buster_tim", 0x4EDC, 0xEEDC), ("saveicons", 0xF10C, 0x12C78))


def main():
    disc = sys.argv[1] if len(sys.argv) > 1 else DISC1_BIN
    with open(disc, "rb") as img:
        _, sec, size, _ = parse_record(read_sectors(img, 16, 1), 156)
        files = {p: (s, n) for p, s, n in walk_iso(img, sec, size)}

        def read(path):
            s, n = files[path]
            return read_sectors(img, s, (n + 2047) // 2048)[:n]

        exe = read("SCUS_941.63")
        menu = read("MENU/SAVEMENU.MNU")
    if hashlib.sha1(menu).hexdigest() != SAVEMENU_SHA1:
        sys.exit("MENU/SAVEMENU.MNU differs: this needs the USA release (SCUS-94163)")

    out = os.path.join(DECOMP_DIR, "disks", "us")
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, "SCUS_941.63"), "wb") as f:
        f.write(exe)

    out = os.path.join(DECOMP_DIR, "asm", "us", "menu", "data")
    os.makedirs(out, exist_ok=True)
    for name, start, end in DATA:
        data = menu[start:end]
        with open(os.path.join(out, name + ".s"), "w") as f:
            f.write(".section .data\n.globl %s\n.align 4\n%s:\n" % (name, name))
            for i in range(0, len(data), 16):
                f.write(".byte " + ",".join("0x%02x" % b for b in data[i:i + 16]) + "\n")
    print("disc files ready")


if __name__ == "__main__":
    main()
