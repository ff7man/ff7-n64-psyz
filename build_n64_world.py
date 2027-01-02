"""Build-time conversion of the WORLD/ files to the N64's byte order.

The world map code reads its tables, meshes and models as native words, so
every multi-byte value is swapped here and the game reads them unchanged.
What the code reads byte by byte stays as on the disc: pixels, colours, texture
coordinates, dialog text and the AKAO music.

  WORLD.BIN    the overlay's initialised data (the code in it is never run)
  WM*.TXZ      map data, textures, scripts and the models of the set
  WM*.BSZ      character and vehicle models
  WM*.MAP/BOT  terrain, 4x4 LZS meshes per 0xB800 byte block
  WM.PRE       textures the field preloads before the world map

TXZ and BSZ become DCA5. WM.PRE, MAP and BOT stay LZS, because the game
decompresses them itself from a buffer.
"""
import struct
import zlib

import build_n64_assets as A

BIN_BASE = 0x800A0000
MAP_BLOCK = 0xB800
TXZ_LOAD = 0x8013A7CC  # where WmLoadTxzDataAndInit puts a TXZ
# g_WmPreSize (field_main.c): the field reads this much of WM.PRE
WM_PRE_SIZE = 280222


def lzs_unpack(raw, off=0):
    n, = struct.unpack_from("<I", raw, off)
    return bytearray(A.lzs_decompress(bytes(raw[off:off + 4 + n])))


def lzs_pack(data):
    """FF7 LZS with an optimal parse.

    The length is big-endian (WmLzsDecompress reads it as a word). That
    function never reads the last byte that the length covers, so the stream
    ends in one byte of padding.
    """
    pre = 18  # the decoder's window starts as zeros
    buf = bytes(pre) + bytes(data)
    n = len(data)
    chains = {}
    length = [0] * n
    source = [0] * n
    for i in range(len(buf) - 2):
        key = buf[i:i + 3]
        chain = chains.setdefault(key, [])
        if i >= pre:
            limit = min(18, len(buf) - i)
            best, at = 2, 0
            tries = 0
            for j in reversed(chain):
                if i - j > 4095 or tries == 128:
                    break
                tries += 1
                if buf[j + best] != buf[i + best]:
                    continue
                k = 3
                while k < limit and buf[j + k] == buf[i + k]:
                    k += 1
                if k > best:
                    best, at = k, j
                    if k == limit:
                        break
            if best >= 3:
                length[i - pre], source[i - pre] = best, at - pre
        chain.append(i)

    # bits needed for the rest of the data from each position
    cost = [0] * (n + 1)
    step = [1] * n
    for i in range(n - 1, -1, -1):
        c = cost[i + 1] + 9
        for k in range(3, length[i] + 1):
            if cost[i + k] + 17 < c:
                c, step[i] = cost[i + k] + 17, k
        cost[i] = c

    out = bytearray(4)
    i = bit = flags = 0
    while i < n:
        if bit == 0:
            flags = len(out)
            out.append(0)
        k = step[i]
        if k == 1:
            out[flags] |= 1 << bit
            out.append(data[i])
        else:
            pos = (source[i] + 0xFEE) & 0xFFF
            out.append(pos & 0xFF)
            out.append(((pos >> 4) & 0xF0) | (k - 3))
        i += k
        bit = (bit + 1) & 7
    out.append(0)
    struct.pack_into(">I", out, 0, len(out) - 4)
    return bytes(out)


def s16(b, off, count):
    A.swap16_slice(b, off, off + 2 * count)


def s32(b, off, count):
    A.swap32_slice(b, off, off + 4 * count)


def u32le(b, off):
    return struct.unpack_from("<I", b, off)[0]


def u16le(b, off):
    return struct.unpack_from("<H", b, off)[0]


# ---- WORLD.BIN -------------------------------------------------------------

def convert_world_bin(raw, mkasset_bin):
    b = bytearray(zlib.decompress(raw[8:], 16 + 15))

    def at(addr):
        return addr - BIN_BASE

    def half(start, end):
        s16(b, at(start), (end - start) // 2)

    def word(start, end):
        s32(b, at(start), (end - start) // 4)

    half(0x800BD948, 0x800BE5E8)  # Yuffie, chocobo and encounter tables, arctangents
    for i in range(0x600 // 12):  # FIELD.TBL: x, y, triangle, map, direction
        s16(b, at(0x800BF5F0) + i * 12, 4)
    word(0x800C65EC, 0x800C65F0)
    word(0x800C6614, 0x800C6648)  # terrain masks, camera distances
    for m in (0x800C6808, 0x800C6828, 0x800C6848):  # MATRIX
        half(m, m + 18)
        word(m + 20, m + 32)
    word(0x800C6868, 0x800C68E8)
    for i in range(3):  # WorldSoundArea
        s16(b, at(0x800C68E8) + i * 20, 4)
    for a in range(0x800C6A10, 0x800C70DC, 12):  # WorldSpriteFrame.clut
        half(a + 8, a + 10)
    half(0x800C70DC, 0x800C7114)  # light directions
    word(0x800C73E4, 0x800C752C)  # file positions and sizes
    half(0x800C7538, 0x800C7938)  # sine table
    half(0x800C7938, 0x800C80B8)  # vertex normals
    word(0x800C80BC, 0x800C80C0)

    # GPU primitives (NativePs1PrimCopy): the tag, positions, CLUT and texture
    # page are words; colours and texture coordinates are bytes
    def prims(addr, count, size, shorts):
        for i in range(count):
            p = addr + i * size
            word(p, p + 4)
            for off in shorts:
                half(p + off, p + off + 2)

    prims(0x800C6648, 2, 20, (8, 10, 14, 16, 18))  # SPRT
    prims(0x800C6770, 2, 36, (8, 10, 16, 18, 24, 26, 32, 34))  # POLY_G4
    ft4 = (8, 10, 14, 16, 18, 22, 24, 26, 30, 32, 34, 38)
    prims(0x800C67B8, 2, 40, ft4)
    prims(0x800C7314, 2, 40, ft4)
    prims(0x800C7364, 2, 20, (8, 10, 14, 16, 18))  # SPRT
    prims(0x800C738C, 2, 28, (8, 10, 16, 18, 24, 26))  # POLY_G3

    dca = A.mkasset_pack(bytes(b), mkasset_bin)
    return raw[:8] + (dca if dca else A.gzip_pack(bytes(b)))


# ---- textures ---------------------------------------------------------------

def swap_tim_list(b, off):
    """u32 length, RECT, pixels; ends with a zero length."""
    while off + 12 <= len(b):
        n = u32le(b, off)
        if not n:
            break
        s32(b, off, 1)
        s16(b, off + 4, 4)
        off += n & ~3


def swap_texture_block(b, off):
    """WorldTextureBlock: count at 4, then {u16 w, h, x, y; s32 dataOffset}."""
    for i in range(b[off + 4]):
        e = off + 8 + i * 12
        s16(b, e, 4)
        s32(b, e + 8, 1)


# ---- models -----------------------------------------------------------------

def swap_part_data(b, part, data, done):
    if data in done:
        return
    done.add(data)
    vertices, textures = b[part + 2], b[part + 12]
    counts = b[part + 4:part + 12]
    polygons = data + u16le(b, part + 14)
    texture_table = data + u16le(b, part + 18)
    s32(b, data, 1)
    s16(b, data + 4, vertices * 4)
    s32(b, texture_table, textures)
    # Only the vertex and texture coordinate indices are words; colours are bytes
    layout = ((6, (0, 5)), (5, (0, 4)), (3, (0, 2)), (3, (0, 2)),
              (2, (0,)), (2, (0,)), (4, (0,)), (5, (0,)))
    p = polygons
    for count, (words, indices) in zip(counts, layout):
        for _ in range(count):
            for w in indices:
                s32(b, p + w * 4, 1)
            p += words * 4


def swap_animation_data(b, anim, data, done):
    if data in done:
        return
    done.add(data)
    frames = u16le(b, anim)
    translations, statics = b[anim + 3], b[anim + 4]
    frame_off, static_off = u16le(b, anim + 6), u16le(b, anim + 8)
    s32(b, data, 1)
    s16(b, data + frame_off, frames * translations)
    s16(b, data + static_off, statics)


def swap_models(b, entries, count, delta):
    """FieldModelEntry records. Their pointers are PS1 addresses, which stay
    valid on the N64; delta turns one into an offset in b."""
    done = set()
    for i in range(count):
        e = entries + i * 36
        bones, parts, anims = b[e + 2], b[e + 3], b[e + 4]
        parts_off, anim_off = u16le(b, e + 0x18), u16le(b, e + 0x1A)
        model = u32le(b, e + 0x1C) - delta
        s32(b, e + 8, 3)
        s16(b, e + 0x16, 3)
        s32(b, e + 0x1C, 2)
        if ("model", model) in done:
            continue
        done.add(("model", model))
        for j in range(bones):
            s16(b, model + j * 4, 1)
        for j in range(parts):
            p = model + parts_off + j * 32
            data = u32le(b, p + 24)
            if data:
                swap_part_data(b, p, data - delta, done)
            s16(b, p + 14, 5)
            s32(b, p + 24, 2)
        for j in range(anims):
            a = model + anim_off + j * 16
            data = u32le(b, a + 12)
            if data:
                swap_animation_data(b, a, data - delta, done)
            s16(b, a, 1)
            s16(b, a + 6, 3)
            s32(b, a + 12, 1)


def convert_bsz(raw, textures):
    """u32 x, x, texture block offset, model count, entry pointer, x; entries."""
    b = lzs_unpack(raw)
    count, entries_ptr, block = u32le(b, 12), u32le(b, 16), u32le(b, 8)
    load = entries_ptr - 0x18  # the entries follow the header
    if textures:  # the packed vehicle models (WM3) have none
        swap_texture_block(b, 4 + (block & ~3))
    s32(b, 0, 6)
    swap_models(b, 0x18, count, load)
    return bytes(b)


# ---- TXZ --------------------------------------------------------------------

def convert_txz(raw):
    b = lzs_unpack(raw)
    base = 4  # the offsets of WmDataHeader are from here
    head = struct.unpack_from("<12I", b, base)
    resume, textures, unk8, unk_c, scripts, music = head[0], head[1], head[2], head[3], head[4], head[5]
    s32(b, 0, 13)

    # The models: copied, or loaded in place, to 0x8013A800
    models = base + resume
    count = b[models]
    entries_ptr = u32le(b, models + 4)
    delta = 0x8013A800 - models
    s32(b, models + 4, 2)
    swap_models(b, entries_ptr - delta, count, delta)

    swap_texture_block(b, base + textures)

    s32(b, base + unk8, 512)  # CLUT and texture page of each terrain texture
    swap_tim_list(b, base + unk8 + 0x800)

    # animated textures: u32 count, {u32 offset; u16 frameSize; u8 frames, duration}
    table = base + unk_c
    n = u32le(b, table)
    frames_done = set()
    for i in range(n):
        e = table + 4 + i * 8
        off, size, frames = u32le(b, e), u16le(b, e + 4), b[e + 6]
        for f in range(frames):
            image = table + (off & ~3) + (size & ~3) * f
            if image not in frames_done:
                frames_done.add(image)
                s32(b, image, 1)
                s16(b, image + 4, 4)
        s32(b, e, 1)
        s16(b, e + 4, 1)
    s32(b, table, 1)

    s16(b, base + scripts, (music - scripts) // 2)
    return bytes(b)


# ---- terrain and WM.PRE -------------------------------------------------------

def swap_mesh(m):
    tris, verts = struct.unpack_from("<HH", m, 0)
    assert len(m) >= 4 + tris * 12 + verts * 16, "short mesh"
    s16(m, 0, 2)
    for i in range(tris):
        s16(m, 4 + i * 12 + 10, 1)
    s16(m, 4 + tris * 12, verts * 8)
    return bytes(m)


def convert_map(raw):
    if len(raw) < MAP_BLOCK:
        return raw  # WM1 has no terrain of its own
    out = bytearray()
    done = {}
    for block in range(0, len(raw), MAP_BLOCK):
        offsets = struct.unpack_from("<16I", raw, block)
        new = bytearray(64)
        for i, off in enumerate(offsets):
            n, = struct.unpack_from("<I", raw, block + off)
            stream = bytes(raw[block + off:block + off + 4 + n])
            if stream not in done:
                done[stream] = lzs_pack(swap_mesh(lzs_unpack(stream)))
            struct.pack_into(">I", new, i * 4, len(new))
            new += done[stream]
            new += bytes(-len(new) % 4)
        assert len(new) <= MAP_BLOCK, "map block %#x grew to %#x bytes" % (block, len(new))
        out += new + bytes(MAP_BLOCK - len(new))
    return bytes(out)


def convert_wm_pre(raw):
    b = lzs_unpack(raw)
    swap_tim_list(b, 0)
    out = lzs_pack(bytes(b) + bytes(4))  # the list's end is not in the file
    assert len(out) <= WM_PRE_SIZE, "WM.PRE grew to %d bytes" % len(out)
    return out


def convert(path, raw, mkasset_bin):
    name = path.split("/", 1)[1]
    if name == "WORLD.BIN":
        return convert_world_bin(raw, mkasset_bin)
    if name == "WM.PRE":
        return convert_wm_pre(raw)
    if name.endswith((".MAP", ".BOT")):
        return convert_map(raw)
    if name.endswith((".TXZ", ".BSZ")):
        data = convert_txz(raw) if name.endswith(".TXZ") else convert_bsz(raw, name != "WM3.BSZ")
        dca = A.mkasset_pack(data, mkasset_bin)
        if not dca:
            raise RuntimeError("mkasset is needed to convert " + path)
        return dca
    return raw  # .EV and FIELD.TBL: the world map reads the copies in the files above
