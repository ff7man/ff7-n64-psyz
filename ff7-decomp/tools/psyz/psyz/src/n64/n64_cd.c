#include <dragonfs.h>
#include <n64sys.h>
#include <debug.h>
#include <fat.h>
#include <ioctl.h>
#include <system.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psyz.h>
#include <psyz/log.h>
#include <libcd.h>
#include "n64.h"

extern void SystemLzsDecompress(uint8_t* src, uint8_t* dst);
extern int decompress_lz4_full_inplace(const uint8_t* src, size_t src_size, uint8_t* dst, size_t dst_size);
extern int decompress_aplib_full_inplace(const uint8_t* src, size_t src_size, uint8_t* dst, size_t dst_size);

// flags is byte 4 of a DCA5 header: 1 = LZ4, 2 = aPLib.
int N64_Unpack(uint8_t flags, const uint8_t* src, size_t src_size, uint8_t* dst, size_t dst_size) {
    if (((flags >> 4) & 3) == 2) {
        return decompress_aplib_full_inplace(src, src_size, dst, dst_size);
    }
    return decompress_lz4_full_inplace(src, src_size, dst, dst_size);
}

static uint32_t ReadDcaVarint(const uint8_t** pp) {
    const uint8_t* p = *pp;
    uint32_t val = 0, shift = 0;
    for (;;) {
        uint8_t b = *p++;
        val |= (uint32_t)(b & 0x7Fu) << shift;
        if (!(b & 0x80u)) break;
        shift += 7;
    }
    *pp = p;
    return val;
}

// Binary TOC stored at rom:/cd_toc.bin (big-endian):
//   u32 magic ('CDTC' = 0x43445443)
//   u32 count
//   Entry[count]:
//     u32 start_sector
//     u32 sector_count
//     u32 size_bytes
//     char path[48]  (e.g. "FIELD/MD1STIN.DAT")
typedef struct {
    uint32_t start_sector;
    uint32_t sector_count;
    uint32_t size_bytes;
    char path[48];
} N64CdTocRecord;

// In memory only what lookups need; the path is read from the TOC file when a
// file is opened. An entry runs up to the next one's first sector. The largest
// disc (3346 files) then fits the 40 KB at TOC_ADDR, without using the heap.
typedef struct {
    uint32_t start_sector;
    uint32_t size_bytes;
    uint32_t hash;
} N64CdTocEntry;
#define TOC_ADDR 0x80001000u
#define TOC_MAX ((0x8000B000u - TOC_ADDR) / sizeof(N64CdTocEntry))

static N64CdTocEntry* s_toc = NULL;
static uint32_t s_toc_count = 0;
static int s_toc_fd = -1;
static int s_cd_inited = 0;
// Disc 1 data is at /cd and /movie; disc N has /dN/movie, and /dN/cd for the
// files that differ from disc 1.
static int s_disc = 1;

// Simple 1-file handle cache so multi-sector sequential reads don't reopen DFS
static int s_cached_idx = -1;
static int s_cached_dfs = -1;

// psyz/system.h renames these to the PS1 file calls; here we want libdragon's.
#undef open
#undef close
#undef read
#undef lseek
#undef ioctl

// ---- Game data source: sd:/ff7.dat if present, otherwise the ROM filesystem ----
// ff7.dat (pack_dat.py, big-endian): "FF7D", version, count, 0, then count
// entries {FNV-1a of "/path", offset, size} sorted by hash, then the files.
typedef struct { uint32_t hash, offset, size; } DatEntry;
typedef struct { uint32_t offset, size, pos; } DatFile;
static DatEntry* s_dat = NULL;
static uint32_t s_dat_count = 0;
static int s_dat_fd = -1;

static void* DatOpen(char* name, int flags) {
    uint32_t h = 0x811C9DC5u;
    if (*name != '/') h = (h ^ '/') * 0x01000193u;
    for (const char* p = name; *p; p++) h = (h ^ (uint8_t)*p) * 0x01000193u;
    uint32_t lo = 0, hi = s_dat_count;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (s_dat[mid].hash < h) lo = mid + 1; else hi = mid;
    }
    DatFile* f = (lo < s_dat_count && s_dat[lo].hash == h) ? malloc(sizeof(DatFile)) : NULL;
    if (!f) { errno = ENOENT; return NULL; }
    *f = (DatFile){ s_dat[lo].offset, s_dat[lo].size, 0 };
    return f;
}
static int DatFstat(void* file, struct stat* st) {
    memset(st, 0, sizeof(*st));
    st->st_mode = S_IFREG;
    st->st_size = ((DatFile*)file)->size;
    return 0;
}
static int DatLseek(void* file, int off, int dir) {
    DatFile* f = file;
    int pos = off + (dir == SEEK_CUR ? (int)f->pos : dir == SEEK_END ? (int)f->size : 0);
    if (pos < 0) { errno = EINVAL; return -1; }
    f->pos = (uint32_t)pos;
    return pos;
}
// Where ff7.dat lies on the card. FAT seeks walk the cluster chain, which is far
// too slow for a large file, so map it once and read the sectors directly.
extern int cart_card_rd_dram(void* dram, uint32_t lba, uint32_t count);
#define DAT_MAX_RUNS 64
#define DAT_BOUNCE 8 // sectors
static struct { uint32_t first, lba, count; } s_runs[DAT_MAX_RUNS];
static int s_run_count = 0; // 0: too fragmented or unmapped, use the FAT driver
static uint8_t s_bounce[DAT_BOUNCE * 512] __attribute__((aligned(16)));
static uint32_t s_bounce_first = 0xFFFFFFFFu, s_bounce_count = 0;

static void DatMapFile(void) {
    struct stat st;
    int32_t csize, clust;
    int64_t sect;
    if (fstat(s_dat_fd, &st) || ioctl(s_dat_fd, IOFAT_GET_CLUSTER_SIZE, &csize)) return;
    if (lseek(s_dat_fd, 1, SEEK_SET) != 1 || ioctl(s_dat_fd, IOFAT_GET_SECTOR, &sect) ||
        ioctl(s_dat_fd, IOFAT_GET_CLUSTER, &clust)) return;
    uint32_t data_base = (uint32_t)sect - (uint32_t)(clust - 2) * csize;
    uint32_t sectors = (uint32_t)((st.st_size + 511) / 512);
    int n = 0;
    for (uint32_t first = 0; first < sectors; first += csize) {
        // At the end of a cluster the file position still refers to it, so no data is read.
        uint32_t end = (first + csize) * 512u;
        if (end > st.st_size) end = st.st_size;
        if (lseek(s_dat_fd, end, SEEK_SET) != (off_t)end || ioctl(s_dat_fd, IOFAT_GET_CLUSTER, &clust)) return;
        uint32_t lba = data_base + (uint32_t)(clust - 2) * csize;
        if (n && s_runs[n - 1].lba + s_runs[n - 1].count == lba) {
            s_runs[n - 1].count += csize;
        } else {
            if (n == DAT_MAX_RUNS) return;
            s_runs[n].first = first;
            s_runs[n].lba = lba;
            s_runs[n].count = csize;
            n++;
        }
    }
    s_run_count = n;
}

// Reads up to `count` whole sectors of ff7.dat; returns how many (0 on error).
static uint32_t DatReadSectors(void* dst, uint32_t first, uint32_t count) {
    for (int i = 0; i < s_run_count; i++) {
        uint32_t at = first - s_runs[i].first;
        if (first >= s_runs[i].first && at < s_runs[i].count) {
            if (count > s_runs[i].count - at) count = s_runs[i].count - at;
            return cart_card_rd_dram(dst, s_runs[i].lba + at, count) ? 0 : count;
        }
    }
    return 0;
}

static int DatReadAt(uint8_t* dst, uint32_t pos, int len) {
    int done = 0;
    while (done < len) {
        uint32_t sec = pos / 512, off = pos % 512, left = (uint32_t)(len - done);
        if (!off && left >= 512 && !((uintptr_t)(dst + done) & 15)) {
            uint32_t got = DatReadSectors(dst + done, sec, left / 512);
            if (!got) break;
            done += got * 512;
            pos += got * 512;
            continue;
        }
        if (sec < s_bounce_first || sec >= s_bounce_first + s_bounce_count) {
            s_bounce_count = DatReadSectors(s_bounce, sec, DAT_BOUNCE);
            s_bounce_first = sec;
            if (!s_bounce_count) break;
        }
        uint32_t at = (sec - s_bounce_first) * 512 + off;
        uint32_t n = s_bounce_count * 512 - at;
        if (n > left) n = left;
        memcpy(dst + done, s_bounce + at, n);
        done += n;
        pos += n;
    }
    return done;
}

static int DatRead(void* file, uint8_t* dst, int len) {
    DatFile* f = file;
    if (f->pos >= f->size) return 0;
    if ((uint32_t)len > f->size - f->pos) len = (int)(f->size - f->pos);
    if (s_run_count) {
        int got = DatReadAt(dst, f->offset + f->pos, len);
        f->pos += got;
        return got;
    }
    if (lseek(s_dat_fd, (off_t)(f->offset + f->pos), SEEK_SET) < 0) return -1;
    int done = 0;
    while (done < len) {
        int n = read(s_dat_fd, dst + done, len - done);
        if (n <= 0) break;
        done += n;
    }
    f->pos += done;
    return done;
}
static int DatClose(void* file) { free(file); return 0; }
static filesystem_t s_dat_fs = {
    .open = DatOpen, .fstat = DatFstat, .lseek = DatLseek, .read = DatRead, .close = DatClose,
};

static void DatInit(void) {
    uint32_t hdr[4];
    if (!debug_init_sdfs("sd:/", -1)) return;
    s_dat_fd = open("sd:/ff7.dat", O_RDONLY);
    if (s_dat_fd < 0) return;
    if (read(s_dat_fd, hdr, 16) != 16 || hdr[0] != 0x46463744u || hdr[1] != 1) goto fail;
    s_dat = malloc(hdr[2] * sizeof(DatEntry));
    if (!s_dat || read(s_dat_fd, s_dat, hdr[2] * sizeof(DatEntry)) != (int)(hdr[2] * sizeof(DatEntry))) goto fail;
    s_dat_count = hdr[2];
    DatMapFile();
    attach_filesystem("dat:/", &s_dat_fs);
    INFOF("game data: sd:/ff7.dat (%u files, %d runs)", s_dat_count, s_run_count);
    return;
fail:
    WARNF("sd:/ff7.dat is unreadable, using the ROM");
    free(s_dat);
    s_dat = NULL;
    close(s_dat_fd);
    s_dat_fd = -1;
}

const char* N64_DataPath(const char* path) {
    static char full[80];
    const char* src = s_dat_count ? "dat:" : "rom:";
    if (s_disc > 1) {
        snprintf(full, sizeof(full), "%s/d%d%s", src, s_disc, path);
        // movie ids mean other movies on each disc, so no fallback for them
        if (strncmp(path, "/movie/", 7) == 0) return full;
        if (strncmp(path, "/cd/", 4) == 0) {
            int fd = open(full, O_RDONLY);
            if (fd >= 0) {
                close(fd);
                return full;
            }
        }
    }
    snprintf(full, sizeof(full), "%s%s", src, path);
    return full;
}
int N64_DataOpen(const char* path) { return open(N64_DataPath(path), O_RDONLY); }
int N64_DataSeek(int fd, int off) { return (int)lseek(fd, off, SEEK_SET); }
int N64_DataRead(void* dst, int len, int fd) { return (int)read(fd, dst, len); }
int N64_DataClose(int fd) { return close(fd); }
int N64_DataSize(int fd) {
    struct stat st;
    return fstat(fd, &st) == 0 ? (int)st.st_size : 0;
}

static const N64CdTocEntry* FindBySector(uint32_t sector) {
    if (!s_toc_count) {
        return NULL;
    }
    uint32_t lo = 0, hi = s_toc_count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (s_toc[mid].start_sector <= sector) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    if (lo == 0) {
        return NULL;
    }
    const N64CdTocEntry* e = &s_toc[lo - 1];
    uint32_t end = lo < s_toc_count ? s_toc[lo].start_sector : e->start_sector + (e->size_bytes + 2047u) / 2048u;
    if (sector < end) {
        return e;
    }
    return NULL;
}

static int OpenTocDfsFile(const N64CdTocEntry* e);

static int N64_CdReadCB(struct PsyzCdRead* read) {
    uint8_t* raw = (uint8_t*)read->buffer;
    memset(raw, 0, read->size);
    raw[15] = 2; // Mode 2

    const N64CdTocEntry* e = FindBySector(read->sector);
    if (!e) {
        WARNF("N64_CdReadCB: unmapped sector %u", read->sector);
        return (int)read->size;
    }

    if (OpenTocDfsFile(e) < 0) {
        WARNF("N64_CdReadCB: missing file at sector %u", read->sector);
        return (int)read->size;
    }

    uint32_t offset = (read->sector - e->start_sector) * 2048u;
    if (offset < e->size_bytes) {
        uint32_t avail = e->size_bytes - offset;
        uint32_t to_read = avail < 2048u ? avail : 2048u;
        N64_DataSeek(s_cached_dfs, (int)offset);
        N64_DataRead(raw + 24, (int)to_read, s_cached_dfs);
    }
    return (int)read->size;
}

static uint32_t PathHash(const char* p) {
    uint32_t h = 0x811C9DC5u;
    while (*p) h = (h ^ (uint8_t)*p++) * 0x01000193u;
    return h;
}

static void TocPath(uint32_t idx, char path[48]) {
    N64_DataSeek(s_toc_fd, (int)(8 + idx * sizeof(N64CdTocRecord) + offsetof(N64CdTocRecord, path)));
    N64_DataRead(path, 48, s_toc_fd);
    path[47] = '\0';
}

// Replaces the TOC with the one of a disc. The old one stays on failure.
static int LoadToc(int disc) {
    char full[40];
    const char* src = s_dat_count ? "dat:" : "rom:";
    // not N64_DataPath: the TOCs of all discs are in the root
    if (disc == 1) {
        snprintf(full, sizeof(full), "%s/cd_toc.bin", src);
    } else {
        snprintf(full, sizeof(full), "%s/cd_toc%d.bin", src, disc);
    }
    int fh = open(full, O_RDONLY);
    if (fh < 0) {
        ERRORF("failed to open %s", full);
        return -1;
    }
    uint32_t hdr[2];
    if (N64_DataRead(hdr, 8, fh) != 8 || hdr[0] != 0x43445443u || hdr[1] > TOC_MAX) {
        ERRORF("invalid %s header", full);
        N64_DataClose(fh);
        return -1;
    }
    N64CdTocEntry* toc = (N64CdTocEntry*)TOC_ADDR;
    static N64CdTocRecord rec[32];
    for (uint32_t i = 0; i < hdr[1];) {
        uint32_t n = hdr[1] - i < 32 ? hdr[1] - i : 32;
        N64_DataRead(rec, (int)(n * sizeof(rec[0])), fh);
        for (uint32_t k = 0; k < n; k++, i++) {
            rec[k].path[47] = '\0';
            toc[i] = (N64CdTocEntry){ rec[k].start_sector, rec[k].size_bytes, PathHash(rec[k].path) };
        }
    }
    if (s_toc_fd >= 0) N64_DataClose(s_toc_fd);
    s_toc_fd = fh;
    s_toc = toc;
    s_toc_count = hdr[1];
    return 0;
}

int N64_CdDisc(void) { return s_disc; }

// Only ff7.dat holds discs 2 and 3. Returns -1 if the disc is not there.
int N64_CdSetDisc(int disc) {
    N64_CdInit();
    if (disc == s_disc) {
        return 0;
    }
    if (LoadToc(disc) != 0) {
        return -1;
    }
    if (s_cached_dfs >= 0) {
        N64_DataClose(s_cached_dfs);
        s_cached_dfs = -1;
    }
    s_cached_idx = -1;
    s_disc = disc;
    INFOF("disc %d in the virtual drive: %u files", disc, s_toc_count);
    return 0;
}

void N64_CdInit(void) {
    if (s_cd_inited) {
        return;
    }
    s_cd_inited = 1;
    if (dfs_init(DFS_DEFAULT_LOCATION) != DFS_ESUCCESS) {
        ERRORF("dfs_init failed!");
        return;
    }
    DatInit();
    if (LoadToc(1) != 0) {
        return;
    }
    Psyz_CdSetReadCB(N64_CdReadCB);
    INFOF("N64 virtual CD initialized: %u files in TOC", s_toc_count);
}

static void NormalizeIsoPath(const char* in, char* out, size_t max_len) {
    if (*in == '\\' || *in == '/') {
        in++;
    }
    size_t j = 0;
    while (*in && j + 1 < max_len) {
        char c = *in++;
        if (c == ';') {
            break;
        }
        if (c == '\\') {
            c = '/';
        } else if (c >= 'a' && c <= 'z') {
            c = (char)(c - 'a' + 'A');
        }
        out[j++] = c;
    }
    out[j] = '\0';
}

CdlFILE* N64_CdSearchFile(CdlFILE* fp, char* name) {
    static CdlFILE s_found;
    char norm[64];

    if (!s_cd_inited) {
        N64_CdInit();
    }
    NormalizeIsoPath(name, norm, sizeof(norm));
    uint32_t hash = PathHash(norm);
    for (uint32_t i = 0; i < s_toc_count; i++) {
        if (s_toc[i].hash == hash) {
            CdIntToPos((int)s_toc[i].start_sector, &s_found.pos);
            s_found.size = (int)s_toc[i].size_bytes;
            const char* base = strrchr(norm, '/');
            base = base ? base + 1 : norm;
            strncpy(s_found.name, base, sizeof(s_found.name) - 1);
            s_found.name[sizeof(s_found.name) - 1] = '\0';
            if (fp) {
                *fp = s_found;
            }
            return &s_found;
        }
    }
    static char s_last_miss[64];
    if (strcmp(s_last_miss, norm) != 0) {
        strncpy(s_last_miss, norm, sizeof(s_last_miss) - 1);
        s_last_miss[sizeof(s_last_miss) - 1] = '\0';
        WARNF("N64_CdSearchFile: not found '%s' -> '%s'", name, norm);
    }
    return NULL;
}

static int OpenTocDfsFile(const N64CdTocEntry* e) {
    N64_AudioPump(); // loads run without VSync: refill between files
    int idx = (int)(e - s_toc);
    if (s_cached_idx != idx) {
        if (s_cached_dfs >= 0) {
            N64_DataClose(s_cached_dfs);
            s_cached_dfs = -1;
        }
        char path[48], dfs_path[64];
        TocPath(idx, path);
        snprintf(dfs_path, sizeof(dfs_path), "/cd/%s", path);
        s_cached_dfs = N64_DataOpen(dfs_path);
        if (s_cached_dfs < 0) {
            s_cached_idx = -1;
            return -1;
        }
        s_cached_idx = idx;
    }
    return s_cached_dfs;
}

int N64_CdFastLoadLzs(int sectorNo, size_t size, void* dst);

int N64_CdFastLoadFile(int sectorNo, size_t size, void* dst) {
    if (!dst || size == 0) return 0;
    if (!s_cd_inited) N64_CdInit();
    const N64CdTocEntry* e = FindBySector((uint32_t)sectorNo);
    if (!e) return 0;
    int fh = OpenTocDfsFile(e);
    if (fh < 0) return 0;

    uint32_t offset = ((uint32_t)sectorNo - e->start_sector) * 2048u;
    if (offset >= e->size_bytes) return 0;
    uint32_t avail = e->size_bytes - offset;
    uint32_t to_read = (uint32_t)size < avail ? (uint32_t)size : avail;

    // Raw files (MENU/*.MNU, MAGIC/*.BIN) packed as DCA5 LZ4 decompress directly into dst;
    // GzHeader overlays have DCA5 at +8 after the 8-byte GzHeader.
    if (offset == 0 && avail >= 16) {
        uint8_t probe[12];
        N64_DataSeek(fh, 0);
        if (N64_DataRead(probe, 12, fh) == 12) {
            if (probe[0] == 'D' && probe[1] == 'C' && probe[2] == 'A' && probe[3] == '5') {
                return N64_CdFastLoadLzs(sectorNo, size, dst);
            }
            if (avail > to_read &&
                probe[8] == 'D' && probe[9] == 'C' && probe[10] == 'A' && probe[11] == '5') {
                to_read = avail;
            }
        }
    }

    N64_DataSeek(fh, (int)offset);
    N64_DataRead(dst, (int)to_read, fh);
    return 1;
}

int N64_CdFastLoadLzs(int sectorNo, size_t size, void* dst) {
    if (!dst) return 0;
    if (!s_cd_inited) N64_CdInit();
    const N64CdTocEntry* e = FindBySector((uint32_t)sectorNo);
    if (!e) return 0;
    int fh = OpenTocDfsFile(e);
    if (fh < 0) return 0;

    uint32_t offset = ((uint32_t)sectorNo - e->start_sector) * 2048u;
    if (offset >= e->size_bytes) return 0;

    if (offset == 0 && e->size_bytes >= 12) {
        uint8_t hdr[24];
        N64_DataSeek(fh, 0);
        int rdh = N64_DataRead(hdr, sizeof(hdr), fh);
        if (rdh >= 8 && hdr[0] == 'D' && hdr[1] == 'C' && hdr[2] == 'A' && hdr[3] == '5') {
            const uint8_t* p = hdr + 5;
            uint32_t cmp_sz = ReadDcaVarint(&p);
            uint32_t orig_sz = ReadDcaVarint(&p);
            uint32_t margin = ReadDcaVarint(&p);
            uint32_t hdr_sz = (uint32_t)(p - hdr);
            if (hdr_sz & 1u) hdr_sz++;
            if (cmp_sz > 0 && orig_sz > 0 && hdr_sz + cmp_sz <= e->size_bytes) {
                uint8_t* out = (uint8_t*)dst;
                uint8_t* cmp_buf = (uint8_t*)malloc((cmp_sz + 15u) & ~15u);
                int free_cmp = 1;
                if (!cmp_buf && cmp_sz <= 344u * 1024u) {
                    extern void N64_InvalidateTexPoolAndBgCache(void);
                    N64_InvalidateTexPoolAndBgCache();
                    cmp_buf = (uint8_t*)0x8000C800u;
                    free_cmp = 0;
                }
                if (cmp_buf) {
                    uint32_t t0 = get_ticks_us();
                    N64_DataSeek(fh, (int)hdr_sz);
                    N64_DataRead(cmp_buf, (int)cmp_sz, fh);
                    uint32_t t1 = get_ticks_us();
                    uint8_t tail_save[8];
                    memcpy(tail_save, out + orig_sz, 8);
                    N64_Unpack(hdr[4], cmp_buf, cmp_sz, out, orig_sz);
                    INFOF("load sec %d algo %d: %u -> %u bytes, read %u us, unpack %u us", sectorNo,
                          (hdr[4] >> 4) & 3, cmp_sz, orig_sz, t1 - t0, (uint32_t)get_ticks_us() - t1);
                    memcpy(out + orig_sz, tail_save, 8);
                    if (free_cmp) free(cmp_buf);
                    return 1;
                }
                // Zero-heap true in-place fallback inside PS1 RAM scratch staging
                // WORLD/*.TXZ: too big for the heap, and needs ~2 KB of margin
                if (margin <= 4096u) {
                    // the assembly decoders write up to 8 bytes past the output
                    uint32_t total_sz = orig_sz + margin + 8;
                    if (cmp_sz > total_sz) total_sz = cmp_sz;
                    total_sz = (total_sz + 15u) & ~15u;
                    uint32_t tail_len = total_sz > orig_sz ? (total_sz - orig_sz + 8u) : 8u;
                    uint8_t small_tail[288];
                    uint8_t* tail_save = tail_len <= sizeof(small_tail) ? small_tail : (uint8_t*)malloc(tail_len);
                    if (tail_save) {
                        memcpy(tail_save, out + orig_sz, tail_len);
                        uint8_t* in_place = out + total_sz - cmp_sz;
                        N64_DataSeek(fh, (int)hdr_sz);
                        N64_DataRead(in_place, (int)cmp_sz, fh);
                        N64_Unpack(hdr[4], in_place, cmp_sz, out, orig_sz);
                        memcpy(out + orig_sz, tail_save, tail_len);
                        if (tail_save != small_tail) free(tail_save);
                        return 1;
                    }
                }
            }
            return 0;
        }
    }

    // Fallback: single-shot PI-DMA read + in-memory LZS decompress. The stream
    // starts with its length (little-endian), so read no more than that.
    uint32_t avail = e->size_bytes - offset;
    uint8_t len[4];
    if (avail < 4) return 0;
    N64_DataSeek(fh, (int)offset);
    if (N64_DataRead(len, 4, fh) != 4) return 0;
    uint32_t to_read = (len[0] | (len[1] << 8) | (len[2] << 16) | ((uint32_t)len[3] << 24)) + 4u;
    if (to_read < 4 || to_read > avail) return 0;
    uint8_t* raw = (uint8_t*)malloc(to_read);
    int free_raw = 1;
    // The caller's streaming decompressor does not work on N64, so a full heap
    // must not fail: stage in PS1 RAM as above.
    if (!raw && to_read <= 344u * 1024u) {
        extern void N64_InvalidateTexPoolAndBgCache(void);
        N64_InvalidateTexPoolAndBgCache();
        raw = (uint8_t*)0x8000C800u;
        free_raw = 0;
    }
    N64_DataSeek(fh, (int)offset);
    if (!raw) {
        // Too large to stage (MINI/XBIN2.BIN): the game's chunked extractor,
        // fed from its own disc buffer.
        extern u8 D_800698F0[0x4800];
        extern u8* D_80034CF0;
        extern void SysCdromSetLzsExtract(void* src, void* dst);
        extern s32 func_80034D5C(void);
        uint32_t done = 0;
        SysCdromSetLzsExtract(D_800698F0, dst);
        while (done < to_read) {
            uint32_t n = to_read - done < sizeof(D_800698F0) ? to_read - done : sizeof(D_800698F0);
            N64_DataRead(D_800698F0, (int)n, fh);
            done += n;
            D_80034CF0 = D_800698F0;
            if (!func_80034D5C()) break;
        }
        return 1;
    }
    N64_DataRead(raw, (int)to_read, fh);
    SystemLzsDecompress(raw, (uint8_t*)dst);
    if (free_raw) free(raw);
    return 1;
}
