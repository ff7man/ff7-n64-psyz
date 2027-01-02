// Runs the RSP on a part at once, without drawing, and compares its screen
// points and triangles with what the CPU path computed and would draw.

#define RSPM_LOG_TRIS 1024
static uint8_t s_rspm_log[BTLM_MAX_VERTS * 8 + RSPM_LOG_TRIS * 72] __attribute__((aligned(16)));
static uint32_t s_rspm_parts_checked, s_rspm_verts, s_rspm_bad_verts, s_rspm_tris,
    s_rspm_bad_tris, s_rspm_bad_counts, s_rspm_bad_depth;

typedef struct {
    int16_t x[3], y[3];
    uint32_t c[3];
} RspModelTri;

static int RspModelArea(const RspModelTri* t) {
    return (t->x[1] - t->x[0]) * (t->y[2] - t->y[0]) - (t->x[2] - t->x[0]) * (t->y[1] - t->y[0]);
}

void N64_RspModelCheck(const int* model, int flags, int flipped, const N64BtlScreenVtx* cpu) {
    const int bx = 4, by = 0;
    const uint32_t numVerts = (uint32_t)model[0] >> 3;
    const N64RspPart* part = RspModelPart(model);
    if (!part) return;
    const uint32_t gt = part->counts[2] >> 16, gq = part->counts[2] & 0xFFFF;
    if (gt + gq * 2 >= RSPM_LOG_TRIS) return;

    N64_RspModelInit();
    uint32_t w[RSPM_ARGS];
    RspModelArgs(w, model, flags, flipped);
    w[11] = ((uint32_t)(uint16_t)bx << 16) | (uint16_t)by;
    w[14] |= BTLM_NODRAW;
    w[15] = PhysicalAddr(s_rspm_log);
    uint8_t* log = UncachedAddr(s_rspm_log);
    data_cache_hit_writeback_invalidate(s_rspm_log, sizeof(s_rspm_log));
    memset(log, 0, numVerts * 8 + (gt + gq * 2 + 1) * 72);
    RspModelWrite(w);
    rspq_wait();

    const int16_t* lv = (const int16_t*)log;
    for (uint32_t v = 0; v < numVerts; v++) {
        const int sx = (int16_t)(cpu[v].sxy >> 16), sy = (int16_t)cpu[v].sxy;
        const int x = (int16_t)((sx + bx) << 2), y = (int16_t)((sy + by) << 2);
        s_rspm_verts++;
        if (lv[v * 4] != x || lv[v * 4 + 1] != y || (uint16_t)lv[v * 4 + 3] != (uint16_t)cpu[v].zf) {
            if (!s_rspm_bad_verts++) {
                WARNF("rsp vertex %d: %d %d %04X, cpu %d %d %04X", (int)v, lv[v * 4], lv[v * 4 + 1],
                      (uint16_t)lv[v * 4 + 3], x, y, (uint16_t)cpu[v].zf);
            }
        }
        const uint32_t sz = cpu[v].zf >> 16;
        if (!(cpu[v].zf & 0x100) && sz) {
            const uint32_t div = (uint32_t)(((uint64_t)g_psyz_gte.h << 16) / sz);
            const int depth = div < 0x1800 ? 0x7FFF - (int)div * 4 : 0x2000 - (int)((div - 0x1800) >> 4);
            const int diff = depth - lv[v * 4 + 2];
            if (diff < -12 || diff > 12) s_rspm_bad_depth++;
        }
    }

    // the triangles of func_800D29D4 and EmitRspQuad
    const uint8_t* entry = (const uint8_t*)(model + 1) + (uint32_t)model[0];
    entry += 4 + part->counts[0] * 16;
    entry += 4 + part->counts[1] * 20 + 4;
    const uint8_t* got = log + numVerts * 8;
    uint32_t nexp = 0;
    for (int quad = 0; quad < 2; quad++) {
        const uint32_t count = quad ? gq : gt;
        const int size = quad ? 24 : 20;
        if (quad) entry += 4; // the quads have their own count word
        for (uint32_t i = 0; i < count; i++, entry += size) {
            const uint16_t* idx = (const uint16_t*)entry;
            const uint32_t* col = (const uint32_t*)(entry + 8);
            const N64BtlScreenVtx* v[4];
            const int nv = quad ? 4 : 3;
            uint32_t near = 0, out = 0xF;
            for (int k = 0; k < nv; k++) {
                v[k] = &cpu[idx[k] >> 3];
                if (k < 3) near |= v[k]->zf & 0x100;
                out &= v[k]->zf;
            }
            if (near || (out & 0xF)) continue;
            RspModelTri all;
            for (int k = 0; k < 3; k++) {
                all.x[k] = (int16_t)(v[k]->sxy >> 16);
                all.y[k] = (int16_t)v[k]->sxy;
            }
            const int opz = RspModelArea(&all);
            if (!(flags & 0x20) && ((!quad && opz == 0) || (opz != 0 && (opz ^ flipped) < 0))) continue;
            static const uint8_t half[2][3] = {{0, 1, 2}, {3, 1, 2}};
            for (int h = 0; h < 1 + quad; h++) {
                RspModelTri t;
                int x0 = 99999, x1 = -99999, y0 = 99999, y1 = -99999;
                for (int k = 0; k < 3; k++) {
                    const int c = half[h][k];
                    const int sx = (int16_t)(v[c]->sxy >> 16), sy = (int16_t)v[c]->sxy;
                    t.x[k] = (int16_t)((sx + bx) << 2);
                    t.y[k] = (int16_t)((sy + by) << 2);
                    t.c[k] = col[c] | 0xFF;
                    if (sx < x0) x0 = sx;
                    if (sx > x1) x1 = sx;
                    if (sy < y0) y0 = sy;
                    if (sy > y1) y1 = sy;
                }
                if (RspModelArea(&t) == 0 || x1 - x0 > 1023 || y1 - y0 > 511) continue;
                const uint8_t* g = got + nexp * 72;
                int bad = 0;
                for (int k = 0; k < 3; k++) {
                    const int16_t* xy = (const int16_t*)(g + k * 24);
                    bad |= xy[0] != t.x[k] || xy[1] != t.y[k] || *(const uint32_t*)(g + k * 24 + 8) != t.c[k];
                }
                static int shown;
                if (bad && shown < 6) {
                    shown++;
                    for (int k = 0; k < 3; k++) {
                        const int16_t* xy = (const int16_t*)(g + k * 24);
                        WARNF("rsp tri q%d i%d/%d h%d n%d v%d: %d %d %08X, cpu %d %d %08X", quad, (int)i,
                              (int)count, h, (int)nexp, k, xy[0], xy[1],
                              (unsigned)*(const uint32_t*)(g + k * 24 + 8), t.x[k], t.y[k], (unsigned)t.c[k]);
                    }
                }
                nexp++;
                s_rspm_tris++;
                s_rspm_bad_tris += bad;
            }
        }
    }
    // one more logged triangle than expected would show here
    if (*(const uint32_t*)(got + nexp * 72 + 8)) s_rspm_bad_counts++;
    if (!(++s_rspm_parts_checked % 500)) {
        WARNF("rsp check: parts %d verts %d bad %d depth %d tris %d bad %d counts %d",
              (int)s_rspm_parts_checked, (int)s_rspm_verts, (int)s_rspm_bad_verts, (int)s_rspm_bad_depth,
              (int)s_rspm_tris, (int)s_rspm_bad_tris, (int)s_rspm_bad_counts);
    }
}
