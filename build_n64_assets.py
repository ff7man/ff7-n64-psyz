#!/usr/bin/env python3
"""Extract FF7 Disc 1 files into N64 DragonFS layout with BE conversions and build-time LZS/GZIP/RAW -> DCA5 pre-conversion."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
import re
import shutil
import struct
import subprocess
import tempfile
import zlib

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
DECOMP_DIR = os.path.join(SCRIPT_DIR, "ff7-decomp")
# Your own disc 1 image. Only main() (the cartridge-only data set) reads these two.
DISC1_BIN = os.path.join(os.environ.get("FF7_DISC_DIR", os.path.join(SCRIPT_DIR, "discs")),
                         "Final Fantasy VII (USA) (Disc 1).bin")
# tools/cart/cart1_manifest.json of the third-party FF7 N64 builder (not included here)
MANIFEST_JSON = os.path.join(os.environ.get("FF7_BUILDER_DIR", os.path.join(SCRIPT_DIR, "..", "ff7_builder_source")),
                             "tools", "cart", "cart1_manifest.json")
DFS_ROOT = os.path.join(SCRIPT_DIR, "dfs_root")

# LZ4: unpacks over twice as fast as aPLib ("-c 2 -w 256"), which the game also reads.
PACK_ARGS = os.environ.get("FF7_PACK", "-c 1").split()

RAW_SECTOR = 2352
USER_OFFSET = 24
USER_SIZE = 2048

GZ_HEADER_OVERLAYS = {
    "FIELD/FIELD.BIN",
    "BATTLE/BATTLE.X",
    "BATTLE/BATRES.X",
    "BATTLE/TITLE.BIN",
    "BATTLE/BROM.X",
    "FIELD/ENDING.X",
    "FIELD/DSCHANGE.X",
}

LZS_EXTS = (".LZS", ".DAT", ".MIM", ".BSX", ".BCX", ".TDB")


def read_sectors(img, first, count):
    out = bytearray()
    for s in range(first, first + count):
        img.seek(s * RAW_SECTOR + USER_OFFSET)
        out.extend(img.read(USER_SIZE))
    return bytes(out)


def parse_record(data, pos):
    sector, = struct.unpack_from("<I", data, pos + 2)
    size, = struct.unpack_from("<I", data, pos + 10)
    flags = data[pos + 25]
    nlen = data[pos + 32]
    name = data[pos + 33 : pos + 33 + nlen]
    return name, sector, size, bool(flags & 2)


def list_dir(img, sector, size):
    count = (size + USER_SIZE - 1) // USER_SIZE
    data = read_sectors(img, sector, count)
    pos = 0
    while pos < len(data):
        length = data[pos]
        if length == 0:
            pos = (pos // USER_SIZE + 1) * USER_SIZE
            continue
        raw_name, esec, esize, is_dir = parse_record(data, pos)
        pos += length
        if raw_name in (b"\x00", b"\x01"):
            continue
        name = re.sub(r";\d+$", "", raw_name.decode("ascii", errors="replace").upper())
        yield name, esec, esize, is_dir


def walk_iso(img, sector, size, prefix=""):
    for name, esec, esize, is_dir in list_dir(img, sector, size):
        path = prefix + name
        if is_dir:
            yield from walk_iso(img, esec, esize, path + "/")
        else:
            yield path, esec, esize


def swap32_slice(buf, start, end):
    for i in range(start, end, 4):
        buf[i : i + 4] = struct.pack(">I", struct.unpack_from("<I", buf, i)[0])


def swap16_slice(buf, start, end):
    for i in range(start, end, 2):
        buf[i : i + 2] = struct.pack(">H", struct.unpack_from("<H", buf, i)[0])


def gzip_pack(data):
    comp = zlib.compressobj(level=9, wbits=16 + 15)
    return comp.compress(data) + comp.flush()


def lzs_decompress(raw):
    """Exact PS1 FF7 SystemLzsDecompress implementation."""
    if len(raw) < 4:
        return None
    lzs_len, = struct.unpack_from("<I", raw, 0)
    if lzs_len == 0 or 4 + lzs_len > len(raw) or len(raw) > 4 + lzs_len + 2048:
        return None
    end = 4 + lzs_len
    pos = 4
    out = bytearray()
    flags = 0
    flag_count = 0
    while True:
        if flag_count == 0:
            if pos >= end:
                break
            flags = raw[pos]
            pos += 1
            flag_count = 8
        if flags & 1:
            if pos >= end:
                break
            out.append(raw[pos])
            pos += 1
        else:
            if pos + 1 >= end:
                break
            b0 = raw[pos]
            b1 = raw[pos + 1]
            pos += 2
            off = b0 | ((b1 & 0xF0) << 4)
            length = (b1 & 0x0F) + 3
            cur_len = len(out)
            back = (cur_len - (off - (4096 - 18))) & 4095
            src_idx = cur_len - back
            for _ in range(length):
                if src_idx < 0:
                    out.append(0)
                elif src_idx >= len(out):
                    return None
                else:
                    out.append(out[src_idx])
                src_idx += 1
        flags >>= 1
        flag_count -= 1
    return bytes(out)


def mkasset_pack(data, mkasset_bin):
    """Compress raw bytes into libdragon DCA5 container (PACK_ARGS)."""
    if not mkasset_bin or not os.path.exists(mkasset_bin):
        return None
    with tempfile.TemporaryDirectory() as td:
        in_p = os.path.join(td, "in.bin")
        with open(in_p, "wb") as f:
            f.write(data)
        r = subprocess.run([mkasset_bin, *PACK_ARGS, "-o", td, in_p], capture_output=True)
        out_p = os.path.join(td, "in.bin")
        if r.returncode != 0 or not os.path.exists(out_p):
            return None
        with open(out_p, "rb") as f:
            dca = f.read()
        return dca if dca.startswith(b"DCA5") else None


def prepack_fast_n64(path, raw, mkasset_bin):
    """Pre-decompress PS1 LZS or GzHeader overlays and pack LZS/GzHeader/MNU/MAGIC as fast N64 DCA5."""
    if not mkasset_bin:
        return raw
    if raw.startswith(b"DCA5") or (len(raw) > 12 and raw[8:12] == b"DCA5"):
        return raw
    if path in GZ_HEADER_OVERLAYS and len(raw) > 18 and raw[8:10] == b"\x1f\x8b":
        ulen, bss_len = struct.unpack_from("<II", raw, 0)
        dec = zlib.decompress(raw[8:], 16 + 15)
        if len(dec) == ulen:
            dca = mkasset_pack(dec, mkasset_bin)
            if dca:
                return raw[:8] + dca
    is_lzs_path = path.endswith(".LZS") or (
        path.startswith("FIELD/") and path.endswith((".DAT", ".MIM", ".BSX", ".BCX", ".TDB"))
    )
    if is_lzs_path:
        dec = lzs_decompress(raw)
        if dec is not None and len(dec) > 0:
            dca = mkasset_pack(dec, mkasset_bin)
            if dca:
                return dca
    if (path.startswith("MENU/") and path.endswith(".MNU")) or (
        path.startswith("MAGIC/") and path.endswith(".BIN")
    ):
        if len(raw) >= 64:
            dca = mkasset_pack(raw, mkasset_bin)
            if dca and len(dca) < len(raw):
                return dca
    return raw


def swap_save_party_member(b, off):
    """Swap SavePartyMember (size 0x84) from LE to BE, including limit_learn at +0x22."""
    if off + 0x84 <= len(b):
        swap16_slice(b, off + 0x22, off + 0x34)
        swap32_slice(b, off + 0x34, off + 0x38)
        swap16_slice(b, off + 0x38, off + 0x3C)
        swap32_slice(b, off + 0x3C, off + 0x84)


def convert_kernel_section(sec_type, data):
    b = bytearray(data)
    if sec_type == 0:
        for off in range(0, len(b) - 7, 8):
            swap16_slice(b, off + 2, off + 8)
    elif sec_type in (1, 4):
        for off in range(0, len(b) - 0x1B, 0x1C):
            swap16_slice(b, off + 4, off + 12)
            swap32_slice(b, off + 0x14, off + 0x18)
            swap16_slice(b, off + 0x18, off + 0x1C)
    elif sec_type == 2:
        for i in range(9):
            off = i * 0x38
            if off + 0x38 <= len(b):
                swap16_slice(b, off + 0x18, off + 0x28)
                swap32_slice(b, off + 0x28, off + 0x38)
    elif sec_type == 3:
        for i in range(9):
            swap_save_party_member(b, i * 0x84)
        if len(b) >= 0xB3C:
            swap16_slice(b, 0x4A8, 0x728)
            swap32_slice(b, 0x728, 0xB08)
            swap32_slice(b, 0xB28, 0xB3C)
    elif sec_type == 5:
        for off in range(0, len(b) - 0x2B, 0x2C):
            swap16_slice(b, off + 0x0C, off + 0x14)
            swap16_slice(b, off + 0x28, off + 0x2C)
    elif sec_type == 6:
        for off in range(0, len(b) - 0x23, 0x24):
            swap16_slice(b, off + 0x12, off + 0x18)
            swap16_slice(b, off + 0x20, off + 0x24)
    elif sec_type == 7:
        for off in range(0, len(b) - 0x0F, 0x10):
            swap16_slice(b, off + 0x06, off + 0x08)
            swap32_slice(b, off + 0x08, off + 0x0C)
            swap16_slice(b, off + 0x0C, off + 0x10)
    elif sec_type == 8:
        for off in range(0, len(b) - 0x13, 0x14):
            swap16_slice(b, off + 0x00, off + 0x08)
    elif sec_type == 9:
        if len(b) >= 2:
            first_off = struct.unpack_from("<H", b, 0)[0]
            if 2 <= first_off <= len(b):
                swap16_slice(b, 0, first_off)
    return bytes(b)


def convert_kernel_bin(raw):
    pos = 0
    out = bytearray()
    while pos + 6 <= len(raw):
        zsize, usize, stype = struct.unpack_from("<HHH", raw, pos)
        if zsize == 0:
            out.extend(raw[pos : pos + 6])
            break
        gz = raw[pos + 6 : pos + 6 + zsize]
        pos += 6 + zsize
        dec = zlib.decompress(gz, 16 + 15)
        conv = convert_kernel_section(stype, dec)
        new_gz = gzip_pack(conv)
        out.extend(struct.pack("<HHH", len(new_gz), len(conv), stype))
        out.extend(new_gz)
    return bytes(out)


def convert_menu_mnu(path, raw):
    """Pre-swap initialized AT_PS1 data tables in MENU/*.MNU overlays loaded at 0x801D0000."""
    b = bytearray(raw)
    if path == "MENU/CHNGMENU.MNU":
        swap16_slice(b, 0x001C8, 0x001D8)
    elif path == "MENU/EQIPMENU.MNU":
        swap16_slice(b, 0x083D0, 0x083F8)
        swap16_slice(b, 0x08834, 0x08866)
        swap16_slice(b, 0x08868, 0x088C0)
        swap32_slice(b, 0x088EC, 0x088F8)
    elif path == "MENU/FORMMENU.MNU":
        swap32_slice(b, 0x01CF8, 0x01CFC)
        swap32_slice(b, 0x02038, 0x02074)
        swap16_slice(b, 0x02074, 0x020BC)
    elif path == "MENU/ITEMMENU.MNU":
        swap16_slice(b, 0x035B4, 0x03834)
        swap16_slice(b, 0x03D5C, 0x03D7C)
    elif path == "MENU/MGICMENU.MNU":
        swap16_slice(b, 0x02A4C, 0x02A7C)
    elif path == "MENU/STATMENU.MNU":
        swap16_slice(b, 0x01D7C, 0x01DCC)
    elif path == "MENU/LIMTMENU.MNU":
        for i in range(128):
            off = 0x01324 + i * 0x1C
            swap16_slice(b, off + 4, off + 12)
            swap32_slice(b, off + 0x14, off + 0x18)
            swap16_slice(b, off + 0x18, off + 0x1C)
        swap32_slice(b, 0x02124, 0x02128)
        swap16_slice(b, 0x02324, 0x02344)
    elif path == "MENU/NAMEMENU.MNU":
        swap32_slice(b, 0x01E78, 0x01E7C)
        # 0x01E7C .. 0x08DE4 are embedded PS1 .TIM character portraits (decoded via OpenTIM/ReadTIM in LE)
        swap32_slice(b, 0x08DE4, 0x08E0C)
        swap32_slice(b, 0x09028, 0x0904C)
        for i in range(12):
            swap_save_party_member(b, 0x0904C + i * 0x84)
        swap32_slice(b, 0x0967C, 0x09738)
    elif path == "MENU/SHOPMENU.MNU":
        for i in range(80):
            off = 0x04714 + i * 0x54
            swap16_slice(b, off + 2, off + 4)
            for k in range(10):
                ioff = off + 4 + k * 8
                swap16_slice(b, ioff, ioff + 4)
                swap32_slice(b, ioff + 4, ioff + 8)
        swap32_slice(b, 0x06588, 0x0658C)
        swap32_slice(b, 0x06854, 0x07058)
        swap16_slice(b, 0x0705C, 0x070DC)
    return bytes(b)


_MAGIC_META_CACHE = None


def load_magic_metadata():
    """Load AT_PS1 symbol table and active N64 magic overlay map once."""
    global _MAGIC_META_CACHE
    if _MAGIC_META_CACHE is not None:
        return _MAGIC_META_CACHE

    sym_addr = {}
    stubs_p = os.path.join(DECOMP_DIR, "src/pc/stubs_magic.c")
    with open(stubs_p, "r") as f:
        for line in f:
            m = re.match(r"AT_PS1\((\w+),\s*(0x[0-9A-Fa-f]+)\);", line.strip())
            if m:
                sym_addr[m.group(1)] = int(m.group(2), 16)

    file_to_cname = {}
    mfiles_p = os.path.join(DECOMP_DIR, "src/pc/magic_files_n64.c")
    with open(mfiles_p, "r") as f:
        for line in f:
            m = re.search(r'\{\s*\d+,\s*\d+,\s*"([^"]+)",\s*MAGIC_(\w+)_fns', line)
            if m:
                file_to_cname["MAGIC/" + m.group(1)] = m.group(2)

    _MAGIC_META_CACHE = (sym_addr, file_to_cname)
    return _MAGIC_META_CACHE


def find_tim_ranges(raw):
    """Locate all embedded PS1 .TIM textures so they remain untouched in LE for OpenTIM/ReadTIM."""
    ranges = []
    pos = 0
    n = len(raw)
    while pos + 20 <= n:
        ver, flg = struct.unpack_from("<II", raw, pos)
        if ver == 0x10 and flg in (0, 1, 2, 3, 8, 9, 10, 11):
            p = pos + 8
            ok = True
            if flg & 8:
                if p + 12 > n:
                    ok = False
                else:
                    clen, cx, cy, cw, ch = struct.unpack_from("<IHHHH", raw, p)
                    if clen < 12 or p + clen > n or cw == 0 or ch == 0 or cw > 1024 or ch > 512:
                        ok = False
                    else:
                        p += clen
            if ok and p + 12 <= n:
                ilen, ix, iy, iw, ih = struct.unpack_from("<IHHHH", raw, p)
                if (
                    ilen >= 12
                    and p + ilen <= n
                    and 0 < iw <= 1024
                    and 0 < ih <= 512
                    and ilen == 12 + iw * ih * 2
                ):
                    end = p + ilen
                    ranges.append((pos, end))
                    pos = (end + 3) & ~3
                    continue
        pos += 4
    return ranges


def swap_sprite_anim_in_buf(b, claimed, off):
    """Pre-swap a SpriteAnim structure in-place at file offset `off` if unclaimed."""
    n = len(b)
    if off < 0 or off + 8 > n or any(claimed[off : off + 8]):
        return
    unk0, frame_count = struct.unpack_from("<ii", b, off)
    if frame_count <= 0 or frame_count > 512:
        return
    # Validate full SpriteAnim span before mutating
    pos = off + 8
    frames_meta = []
    for _ in range(frame_count):
        if pos + 4 > n:
            return
        _, quad_count = struct.unpack_from("<hh", b, pos)
        if quad_count < 0 or quad_count > 512:
            return
        q_end = pos + 4 + quad_count * 16
        if q_end > n:
            return
        frames_meta.append((pos, quad_count))
        pos = q_end
    if any(claimed[off:pos]):
        return
    swap32_slice(b, off, off + 8)
    for fpos, qcnt in frames_meta:
        swap16_slice(b, fpos, fpos + 4)
        for q in range(qcnt):
            qpos = fpos + 4 + q * 16
            swap32_slice(b, qpos, qpos + 4)
            swap16_slice(b, qpos + 4, qpos + 16)
    claimed[off:pos] = b"\x01" * (pos - off)


def parse_c_array_len(arr_str):
    """Parse single or 2D C array subscript string like '[4]' or '[2][4]' -> total element count, or None if '[]'."""
    if not arr_str or "[]" in arr_str:
        return None
    dims = re.findall(r"\[\s*(0x[0-9A-Fa-f]+|\d+)\s*\]", arr_str)
    if not dims:
        return None
    prod = 1
    for d in dims:
        prod *= int(d, 0)
    return prod


def convert_magic_bin(path, raw):
    """Pre-swap initialized AT_PS1 data in MAGIC/*.BIN overlays loaded at 0x801B0000."""
    sym_addr, file_to_cname = load_magic_metadata()
    cname = file_to_cname.get(path)
    if not cname:
        return raw

    b = bytearray(raw)
    n = len(b)
    claimed = bytearray(n)

    def claim(s, e):
        s = max(0, s)
        e = min(n, e)
        if s < e:
            claimed[s:e] = b"\x01" * (e - s)

    def is_free(s, e):
        return 0 <= s and e <= n and not any(claimed[s:e])

    # 1. Claim embedded .TIM textures (must remain LE for OpenTIM / ReadTIM)
    for ts, te in find_tim_ranges(raw):
        claim(ts, te)

    # 2. Parse src/pc/magic/<cname>.c & src/magic/<cname>.c
    renames = {}
    fn_offs = []
    pc_wrapper = os.path.join(DECOMP_DIR, f"src/pc/magic/{cname}.c")
    with open(pc_wrapper, "r") as wf:
        for line in wf:
            m = re.match(r"#define\s+(\w+)\s+(\w+)", line.strip())
            if m:
                renames[m.group(1)] = m.group(2)
            mf = re.search(r"\{\s*(0x801[0-9A-Fa-f]+)\s*,", line)
            if mf:
                fa = int(mf.group(1), 16)
                if 0x801B0000 <= fa < 0x801B0000 + n:
                    fn_offs.append(fa - 0x801B0000)

    def resolve_sym(v):
        mapped = renames.get(v, v)
        a = sym_addr.get(mapped, sym_addr.get(v))
        if a is None and v.startswith("D_80"):
            try:
                a = int(v[2:], 16)
            except ValueError:
                return None
        return a

    c_src = open(os.path.join(DECOMP_DIR, f"src/magic/{cname}.c"), "r").read()
    src_nc = re.sub(r"//.*", "", c_src)
    src_nc = re.sub(r"/\*.*?\*/", "", src_nc, flags=re.S)

    mesh_offs = set()
    for m in re.finditer(r"(?:\.|->)model\s*=\s*(?:\([^)]+\)\s*)*&?\s*([A-Za-z_]\w*)", src_nc):
        a = resolve_sym(m.group(1))
        if a and 0x801B0000 <= a < 0x801B0000 + n:
            mesh_offs.add(a - 0x801B0000)

    md_offs = set()
    sd_offs = set()
    bsd_offs = set()
    anim_offs = set()
    eff_offs = set()
    decls = []
    ext_types = {}

    for m in re.finditer(r"\bextern\s+([^;()]+);", src_nc):
        decl = " ".join(m.group(1).split())
        m2 = re.match(r"^(.*?)(\**\s*)([A-Za-z_]\w*)\s*(\[.*\])?$", decl)
        if not m2:
            continue
        bt = (m2.group(1).strip() + ("*" * m2.group(2).count("*"))).strip()
        vn = m2.group(3)
        arr = (m2.group(4) or "").strip()
        ext_types[vn] = (bt, arr)
        a = resolve_sym(vn)
        if not a or not (0x801B0000 <= a < 0x801B0000 + n):
            continue
        off = a - 0x801B0000
        decls.append((off, bt, vn, arr))
        if bt == "ModelRenderDesc" and not arr:
            md_offs.add(off)
        elif bt in ("HadoModelRenderState", "SlowRenderTail") and not arr and off >= 4:
            md_offs.add(off - 4)
        elif bt == "SpriteRenderDesc" and not arr:
            sd_offs.add(off)
        elif bt == "SpriteRenderState" and not arr and off >= 4:
            sd_offs.add(off - 4)
        elif bt == "BattleSpriteDesc":
            cnt = parse_c_array_len(arr) if arr else 1
            if cnt:
                for k in range(cnt):
                    bsd_offs.add(off + k * 16)
            elif arr == "[]":
                bsd_offs.add(off)
        elif bt == "SpriteAnim" and not arr:
            anim_offs.add(off)
        elif bt == "EffectModel" and not arr:
            eff_offs.add(off)
        elif bt == "s32" and arr == "[]":
            mesh_offs.add(off)

    # Resolve pointer-offset descriptor expressions passed to func_800D29D4 / func_800D4D90 / BattleEffectSpriteAdd
    for fn_block in re.split(r"\n(?=[A-Za-z_][\w\s\*]+\([^;]*\{\s*$)", src_nc, flags=re.M):
        loc_sizeof = {}
        for m in re.finditer(
            r"\b(s8|u8|char|s16|u16|short|s32|u32|int|ModelRenderDesc|SpriteRenderDesc|BattleSpriteDesc|HadoModelRenderState|SlowRenderTail|SpriteRenderState|CVECTOR)\s*\*\s*([A-Za-z_]\w*)\s*;",
            fn_block,
        ):
            sz_map = {
                "s8": 1, "u8": 1, "char": 1, "s16": 2, "u16": 2, "short": 2,
                "s32": 4, "u32": 4, "int": 4, "CVECTOR": 4,
                "SpriteRenderState": 8, "HadoModelRenderState": 12, "SlowRenderTail": 12,
                "SpriteRenderDesc": 12, "ModelRenderDesc": 16, "BattleSpriteDesc": 16,
            }
            loc_sizeof[m.group(2)] = sz_map[m.group(1)]
        loc_stack = set(
            re.findall(
                r"\b(?:ModelRenderDesc|SpriteRenderDesc|BattleSpriteDesc)\s+([A-Za-z_]\w*)\s*(?:=|;)",
                fn_block,
            )
        )
        loc_addr = {}
        for _ in range(3):
            for m in re.finditer(r"\b([A-Za-z_]\w*)\s*=\s*([^;]+);", fn_block):
                lhs, rhs = m.group(1), m.group(2).strip()
                m1 = re.match(r"^(?:\([^)]+\)\s*)*&?\s*([A-Za-z_]\w*)(?:\.(\w+))?$", rhs)
                if m1 and m1.group(1) not in loc_stack:
                    sym, fld = m1.group(1), m1.group(2)
                    a = loc_addr.get(sym) or resolve_sym(sym)
                    if a:
                        et = ext_types.get(sym, ("", ""))[0]
                        off2 = 0
                        if fld == "frameIndex":
                            off2 = 4 if et == "SpriteRenderState" else 8
                        elif fld == "color":
                            if et == "SpriteRenderState":
                                off2 = 0
                            elif et in ("HadoModelRenderState", "SlowRenderTail"):
                                off2 = 6
                            elif et == "ModelRenderDesc":
                                off2 = 10
                            else:
                                off2 = 4
                        elif fld == "flags":
                            off2 = 0 if et in ("HadoModelRenderState", "SlowRenderTail") else 4
                        loc_addr[lhs] = a + off2
                m2 = re.match(
                    r"^(?:\([^)]+\)\s*)*\(\s*(?:\(\s*u8\s*\*\s*\)\s*)?&?\s*([A-Za-z_]\w*)\s*-\s*(0x[0-9A-Fa-f]+|\d+)\s*\)$",
                    rhs,
                )
                if m2:
                    bv, sub = m2.group(1), int(m2.group(2), 0)
                    a = loc_addr.get(bv) or resolve_sym(bv)
                    if a:
                        et_b = ext_types.get(bv, ("", ""))
                        ext_elem_sz = (
                            {"u8": 1, "s8": 1, "char": 1, "u16": 2, "s16": 2, "u32": 4, "s32": 4}.get(et_b[0], 1)
                            if et_b[1]
                            else 1
                        )
                        scale = 1 if "(u8*)" in rhs or "u8 *" in rhs else loc_sizeof.get(bv, ext_elem_sz)
                        loc_addr[lhs] = a - sub * scale
                m3 = re.match(r"^([A-Za-z_]\w*)\s*-\s*(0x[0-9A-Fa-f]+|\d+)$", rhs)
                if m3:
                    bv, sub = m3.group(1), int(m3.group(2), 0)
                    a = loc_addr.get(bv) or resolve_sym(bv)
                    if a:
                        scale = loc_sizeof.get(bv, 1)
                        loc_addr[lhs] = a - sub * scale
        for fn_call, target_set in (
            ("func_800D29D4", md_offs),
            ("func_800D4D90", sd_offs),
            ("BattleEffectSpriteAdd", bsd_offs),
        ):
            for m in re.finditer(rf"{fn_call}\s*\(([^,;]+)", fn_block):
                arg = " ".join(m.group(1).split())
                if "0x1F800000" in arg:
                    continue
                a = None
                if arg in loc_addr:
                    a = loc_addr[arg]
                else:
                    ms = re.match(r"^(?:\([^)]+\)\s*)*&?\s*([A-Za-z_]\w*)$", arg)
                    if ms and ms.group(1) not in loc_stack:
                        a = loc_addr.get(ms.group(1)) or resolve_sym(ms.group(1))
                    msub = re.match(
                        r"^(?:\([^)]+\)\s*)*\(\s*(?:\(\s*u8\s*\*\s*\)\s*)?&?\s*([A-Za-z_]\w*)\s*-\s*(0x[0-9A-Fa-f]+|\d+)\s*\)$",
                        arg,
                    )
                    if msub:
                        bv, sub = msub.group(1), int(msub.group(2), 0)
                        ba = loc_addr.get(bv) or resolve_sym(bv)
                        if ba:
                            et_b = ext_types.get(bv, ("", ""))
                            ext_elem_sz = (
                                {"u8": 1, "s8": 1, "char": 1, "u16": 2, "s16": 2, "u32": 4, "s32": 4}.get(
                                    et_b[0], 1
                                )
                                if et_b[1]
                                else 1
                            )
                            scale = 1 if "(u8*)" in arg else loc_sizeof.get(bv, ext_elem_sz)
                            a = ba - sub * scale
                if a and 0x801B0000 <= a < 0x801B0000 + n:
                    target_set.add(a - 0x801B0000)

    # Collect mesh_offs & anim_offs referenced inside ModelRenderDesc / SpriteRenderDesc / SpriteAnim*[]
    for off in md_offs:
        if off + 16 <= n:
            mp, = struct.unpack_from("<I", raw, off)
            if 0x801B0000 <= mp < 0x801B0000 + n:
                mesh_offs.add(mp - 0x801B0000)
    for off in sd_offs:
        if off + 12 <= n:
            fp, = struct.unpack_from("<I", raw, off)
            if 0x801B0000 <= fp < 0x801B0000 + n:
                anim_offs.add(fp - 0x801B0000)

    all_bounds = sorted(
        set(
            [d[0] for d in decls]
            + fn_offs
            + list(md_offs)
            + list(sd_offs)
            + list(bsd_offs)
            + list(mesh_offs)
            + list(eff_offs)
            + [n]
        )
    )

    def next_bound(off):
        return next((x for x in all_bounds if x > off), n)

    # 3. Claim EffectModel & BattleMeshPart ranges (swapped once at runtime)
    for off in eff_offs:
        claim(off, next_bound(off))
    for off in mesh_offs:
        claim(off, next_bound(off))

    # 4. Pre-swap & claim ModelRenderDesc (16B), SpriteRenderDesc (12B), and BattleSpriteDesc (16B)
    for off in sorted(md_offs):
        if is_free(off, off + 16):
            swap32_slice(b, off, off + 8)
            swap16_slice(b, off + 8, off + 16)
            claim(off, off + 16)
    for off in sorted(sd_offs):
        if is_free(off, off + 12):
            swap32_slice(b, off, off + 4)
            # +4..+8 is CVECTOR color (4 x u8)
            swap16_slice(b, off + 8, off + 12)
            claim(off, off + 12)
    for off in sorted(bsd_offs):
        # Expand unsized BattleSpriteDesc[] (e.g. hvshot 3 x 16B = 48B) up to next_bound
        lim = next_bound(off)
        cnt = 1
        for d_off, d_bt, _, d_arr in decls:
            if d_off == off and d_bt == "BattleSpriteDesc" and d_arr == "[]":
                cnt = max(1, (lim - off) // 16)
        for k in range(cnt):
            bo = off + k * 16
            if is_free(bo, bo + 16):
                swap16_slice(b, bo, bo + 4)
                swap16_slice(b, bo + 12, bo + 16)
                claim(bo, bo + 16)

    # 5. Collect SpriteAnim pointers from SpriteAnim* arrays and pre-swap all SpriteAnims
    for off, bt, vn, arr in sorted(decls):
        if bt == "SpriteAnim*":
            lim = next_bound(off)
            cnt = parse_c_array_len(arr) if arr else 1
            max_cnt = (lim - off) // 4 if cnt is None else min(cnt, (lim - off) // 4)
            for k in range(max_cnt):
                po = off + k * 4
                if not is_free(po, po + 4):
                    break
                ptr, = struct.unpack_from("<I", raw, po)
                if ptr != 0 and not (0x801B0000 <= ptr < 0x80200000):
                    if cnt is None:
                        break
                if 0x801B0000 <= ptr < 0x801B0000 + n:
                    anim_offs.add(ptr - 0x801B0000)
                swap32_slice(b, po, po + 4)
                claim(po, po + 4)

    for off in sorted(anim_offs):
        swap_sprite_anim_in_buf(b, claimed, off)

    # 6. Pre-swap remaining unclaimed extern declarations
    for off, bt, vn, arr in sorted(decls):
        if off >= n or claimed[off]:
            continue
        lim = next_bound(off)
        while lim > off and claimed[lim - 1]:
            # Tighten to first claimed byte after off
            first_c = next((i for i in range(off, lim) if claimed[i]), lim)
            lim = first_c
            break
        span = lim - off
        if span <= 0:
            continue

        if bt in (
            "u8", "s8", "char", "CVECTOR", "HeistBlock",
            "ModelRenderDesc", "HadoModelRenderState", "SlowRenderTail",
            "SpriteRenderDesc", "SpriteRenderState", "BattleSpriteDesc",
            "SpriteAnim", "EffectModel", "u_long",
        ):
            continue

        if bt.endswith("*"):
            cnt = parse_c_array_len(arr) if arr else 1
            max_cnt = span // 4 if cnt is None else min(cnt, span // 4)
            for k in range(max_cnt):
                po = off + k * 4
                if not is_free(po, po + 4):
                    break
                ptr, = struct.unpack_from("<I", raw, po)
                if ptr != 0 and not ((0x800A0000 <= ptr < 0x80200000) or (0x1F800000 <= ptr < 0x1F800400)):
                    if cnt is None:
                        break
                if bt == "s32*" and 0x801B0000 <= ptr < 0x801B0000 + n:
                    # Ensure pointed-to BattleMeshPart isn't corrupted
                    pass
                swap32_slice(b, po, po + 4)
                claim(po, po + 4)
        elif bt == "MATRIX":
            cnt = parse_c_array_len(arr) if arr else 1
            max_cnt = span // 32 if cnt is None else min(cnt, span // 32)
            for k in range(max_cnt):
                mo = off + k * 32
                if is_free(mo, mo + 32):
                    swap16_slice(b, mo, mo + 18)
                    swap32_slice(b, mo + 20, mo + 32)
                    claim(mo, mo + 32)
        elif bt in ("SVECTOR", "DVECTOR", "RECT", "Block", "HakouSlotBlock"):
            cnt = parse_c_array_len(arr) if arr else 1
            max_cnt = span // 8 if cnt is None else min(cnt, span // 8)
            for k in range(max_cnt):
                so = off + k * 8
                if not is_free(so, so + 8):
                    break
                if cnt is None:
                    w0, w1 = struct.unpack_from("<II", raw, so)
                    if (0x801B0000 <= w0 < 0x801B0000 + n) or (0x801B0000 <= w1 < 0x801B0000 + n):
                        break
                swap16_slice(b, so, so + 8)
                claim(so, so + 8)
        elif bt == "HeistRecord":
            take = min(span, 0x82 * 8) & ~7
            if is_free(off, off + take):
                swap16_slice(b, off, off + take)
                claim(off, off + take)
        elif bt in ("VECTOR", "CatastroDirection"):
            cnt = parse_c_array_len(arr) if arr else 1
            max_cnt = span // 16 if cnt is None else min(cnt, span // 16)
            for k in range(max_cnt):
                vo = off + k * 16
                if is_free(vo, vo + 16):
                    swap32_slice(b, vo, vo + 16)
                    claim(vo, vo + 16)
        elif bt in ("u16", "s16", "short"):
            cnt = parse_c_array_len(arr) if arr else 1
            max_cnt = span // 2 if cnt is None else min(cnt, span // 2)
            for k in range(max_cnt):
                ho = off + k * 2
                if not is_free(ho, ho + 2):
                    break
                if cnt is None and (ho & 3) == 0 and ho + 4 <= n:
                    w, = struct.unpack_from("<I", raw, ho)
                    if 0x801B0000 <= w < 0x801B0000 + n:
                        break
                swap16_slice(b, ho, ho + 2)
                claim(ho, ho + 2)
        elif bt in ("u32", "s32", "int"):
            if not arr:
                if is_free(off, off + 4):
                    swap32_slice(b, off, off + 4)
                    claim(off, off + 4)
            else:
                cnt = parse_c_array_len(arr)
                if cnt is not None:
                    take = min(cnt, span // 4) * 4
                    if take > 0 and is_free(off, off + take):
                        swap32_slice(b, off, off + take)
                        claim(off, off + take)

    return bytes(b)


def convert_asset(path, raw, mkasset_bin=None):
    b = bytearray(raw)
    if path == "INIT/YAMADA.BIN":
        swap32_slice(b, 0, len(b))
        return bytes(b)
    if path in ("SOUND/INSTR.ALL", "SOUND/INSTR2.ALL"):
        swap32_slice(b, 0, 16)
        return bytes(b)
    if path in ("SOUND/INSTR.DAT", "SOUND/INSTR2.DAT"):
        for off in range(0, len(b), 0x40):
            swap32_slice(b, off, off + 8)
            swap32_slice(b, off + 0x10, off + 0x40)
        return bytes(b)
    if path == "SOUND/EFFECT.ALL":
        swap16_slice(b, 0, min(0x1000, len(b)))
        return bytes(b)
    if path == "INIT/KERNEL.BIN":
        return convert_kernel_bin(raw)
    if path.startswith("MENU/") and path.endswith(".MNU"):
        conv_mnu = convert_menu_mnu(path, raw)
        return prepack_fast_n64(path, conv_mnu, mkasset_bin)
    if path.startswith("MAGIC/") and path.endswith(".BIN"):
        conv_mag = convert_magic_bin(path, raw)
        return prepack_fast_n64(path, conv_mag, mkasset_bin)
    return prepack_fast_n64(path, bytes(b), mkasset_bin)


def convert_existing_dfs(dfs_root, mkasset_bin):
    """Idempotently convert an existing dfs_root directory's LZS, GzHeader, MNU, & MAGIC files into DCA5 and update cd_toc.bin + YAMADA.BIN."""
    toc_path = os.path.join(dfs_root, "cd_toc.bin")
    with open(toc_path, "rb") as f:
        toc_raw = f.read()
    magic, count = struct.unpack_from(">II", toc_raw, 0)
    assert magic == 0x43445443, "Bad cd_toc.bin magic"

    entries = []
    for i in range(count):
        sec, n_sec, sz, pbytes = struct.unpack_from(">III48s", toc_raw, 8 + i * 60)
        rel_path = pbytes.split(b"\x00", 1)[0].decode("ascii")
        entries.append([sec, n_sec, sz, pbytes, rel_path])

    def worker(ent):
        sec, n_sec, sz, pbytes, rel_path = ent
        fpath = os.path.join(dfs_root, "cd", rel_path)
        if not os.path.exists(fpath):
            return ent, False
        with open(fpath, "rb") as f:
            raw = f.read()
        conv = prepack_fast_n64(rel_path, raw, mkasset_bin)
        changed = conv != raw
        if changed:
            with open(fpath, "wb") as f:
                f.write(conv)
        ent[2] = len(conv)
        return ent, changed

    converted_count = 0
    with ThreadPoolExecutor(max_workers=min(16, (os.cpu_count() or 4) * 2)) as ex:
        for _, changed in ex.map(worker, entries):
            if changed:
                converted_count += 1

    # Update YAMADA.BIN byte lengths ONLY for GZ_HEADER_OVERLAYS (raw DCA5 MNU/MAGIC keep original uncompressed lengths in YAMADA.BIN)
    sec_to_size = {e[0]: (e[2], e[4]) for e in entries}
    yamada_path = os.path.join(dfs_root, "cd", "INIT/YAMADA.BIN")
    if os.path.exists(yamada_path):
        yb = bytearray(open(yamada_path, "rb").read())
        for off in range(0, min(len(yb), 80), 8):
            yloc, ylen = struct.unpack_from(">II", yb, off)
            if yloc in sec_to_size:
                new_sz, rpath = sec_to_size[yloc]
                if rpath in GZ_HEADER_OVERLAYS and new_sz != ylen:
                    struct.pack_into(">I", yb, off + 4, new_sz)
        with open(yamada_path, "wb") as f:
            f.write(yb)

    with open(toc_path, "wb") as f:
        f.write(struct.pack(">II", 0x43445443, len(entries)))
        for sec, n_sec, sz, pbytes, _ in entries:
            f.write(struct.pack(">III48s", sec, n_sec, sz, pbytes))

    total_bytes = sum(e[2] for e in entries)
    print(f"Converted {converted_count}/{len(entries)} files to DCA5 ({total_bytes / (1024*1024):.2f} MiB total)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--convert-existing-dfs", default=None, help="Convert existing dfs_root in-place")
    ap.add_argument("--mkasset", default=shutil.which("mkasset"), help="Path to libdragon mkasset binary")
    args = ap.parse_args()

    if args.convert_existing_dfs:
        convert_existing_dfs(args.convert_existing_dfs, args.mkasset)
        return

    with open(MANIFEST_JSON, "r") as f:
        manifest = json.load(f)
    m1_fields = set(manifest["m1"]["fields"])
    _, file_to_cname = load_magic_metadata()
    keep_magic = set(file_to_cname.keys())

    with open(DISC1_BIN, "rb") as img:
        pvd = read_sectors(img, 16, 1)
        _, root_sec, root_sz, _ = parse_record(pvd, 156)
        all_files = list(walk_iso(img, root_sec, root_sz))

        selected = []
        for path, sec, sz in all_files:
            if path.startswith("MOVIE/") and path not in (
                "MOVIE/OPENING.BIN",
                "MOVIE/STAFF.BIN",
                "MOVIE/STAFF2.BIN",
            ):
                continue
            if path.startswith("MINI/") or path.startswith("WORLD/"):
                continue
            if path.startswith("MAGIC/") and path not in keep_magic:
                continue
            if path.startswith("STAGE2/"):
                continue
            if path.startswith("STAGE1/STAGE"):
                num = int(path[12:14])
                if num >= 20:
                    continue
            if path.startswith(("ENEMY2/", "ENEMY3/", "ENEMY4/", "ENEMY5/")):
                continue
            if path.startswith("ENEMY6/ENEMY"):
                continue
            if path.startswith("FIELD/"):
                base = path[6:]
                stem, ext = os.path.splitext(base)
                if ext in (".DAT", ".MIM", ".BSX") and stem not in m1_fields:
                    continue
            selected.append((path, sec, sz))

        if os.path.exists(DFS_ROOT):
            shutil.rmtree(DFS_ROOT)
        os.makedirs(os.path.join(DFS_ROOT, "cd"), exist_ok=True)

        toc_entries = []
        total_bytes = 0
        for path, sec, sz in sorted(selected, key=lambda x: x[1]):
            n_sec = (sz + USER_SIZE - 1) // USER_SIZE
            raw = read_sectors(img, sec, n_sec)[:sz]
            conv = convert_asset(path, raw, args.mkasset)
            out_path = os.path.join(DFS_ROOT, "cd", path)
            os.makedirs(os.path.dirname(out_path), exist_ok=True)
            with open(out_path, "wb") as out:
                out.write(conv)
            total_bytes += len(conv)
            path_bytes = path.encode("ascii")[:47]
            toc_entries.append(
                struct.pack(">III48s", sec, max(1, n_sec), len(conv), path_bytes)
            )

        toc_path = os.path.join(DFS_ROOT, "cd_toc.bin")
        with open(toc_path, "wb") as f:
            f.write(struct.pack(">II", 0x43445443, len(toc_entries)))
            for ent in toc_entries:
                f.write(ent)

        if args.mkasset:
            convert_existing_dfs(DFS_ROOT, args.mkasset)

        print(
            f"Packed {len(toc_entries)} files ({total_bytes / (1024*1024):.2f} MiB) into {DFS_ROOT}"
        )


if __name__ == "__main__":
    main()
