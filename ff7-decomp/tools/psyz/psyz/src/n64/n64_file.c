#include <psyz.h>
#include <psyz/log.h>
#include <kernel.h>
#include <romio.h>
#include <string.h>

// Simple in-RAM virtual memory card storage for N64 (4 files max, 16 KB each)
#define MAX_MEMCARD_FILES 4
#define MAX_MEMCARD_FILE_SIZE (16 * 1024)

typedef struct {
    int used;
    char name[64];
    unsigned char data[MAX_MEMCARD_FILE_SIZE];
    int size;
} MemcardFile;

typedef struct {
    int open;
    int file_idx;
    int pos;
    int flags;
} MemcardHandle;

// Located in unused low RDRAM 0x80084000..0x80094120 (below Savemap @ 0x8009C6E4)
static MemcardFile* const s_mc_files = (MemcardFile*)0x80084000u;
static int s_mc_inited = 0;
static MemcardHandle s_mc_handles[16];
static int s_dir_idx = 0;

static inline void EnsureMcInit(void) {
    if (!s_mc_inited) {
        memset(s_mc_files, 0, MAX_MEMCARD_FILES * sizeof(MemcardFile));
        s_mc_inited = 1;
    }
}

static void NormalizeName(const char* src, char* dst, size_t maxlen) {
    char tmp[128];
    Psyz_AdjustPath(tmp, src, sizeof(tmp));
    strncpy(dst, tmp, maxlen - 1);
    dst[maxlen - 1] = '\0';
}

struct DIRENTRY* my_firstfile(char* dirPath, struct DIRENTRY* firstEntry) {
    (void)dirPath;
    EnsureMcInit();
    s_dir_idx = 0;
    while (s_dir_idx < MAX_MEMCARD_FILES) {
        if (s_mc_files[s_dir_idx].used) {
            const char* name = s_mc_files[s_dir_idx].name;
            const char* slash = strrchr(name, '/');
            if (slash) name = slash + 1;
            strncpy(firstEntry->name, name, sizeof(firstEntry->name) - 1);
            firstEntry->name[sizeof(firstEntry->name) - 1] = '\0';
            firstEntry->attr = 0x50;
            firstEntry->size = s_mc_files[s_dir_idx].size;
            firstEntry->next = NULL;
            s_dir_idx++;
            return firstEntry;
        }
        s_dir_idx++;
    }
    return NULL;
}

struct DIRENTRY* my_nextfile(struct DIRENTRY* outEntry) {
    while (s_dir_idx < MAX_MEMCARD_FILES) {
        if (s_mc_files[s_dir_idx].used) {
            const char* name = s_mc_files[s_dir_idx].name;
            const char* slash = strrchr(name, '/');
            if (slash) name = slash + 1;
            strncpy(outEntry->name, name, sizeof(outEntry->name) - 1);
            outEntry->name[sizeof(outEntry->name) - 1] = '\0';
            outEntry->attr = 0x50;
            outEntry->size = s_mc_files[s_dir_idx].size;
            outEntry->next = NULL;
            s_dir_idx++;
            return outEntry;
        }
        s_dir_idx++;
    }
    return NULL;
}

long my_format(char* fs) {
    (void)fs;
    memset(s_mc_files, 0, MAX_MEMCARD_FILES * sizeof(MemcardFile));
    s_mc_inited = 1;
    return 1;
}

long my_erase(char* path) {
    EnsureMcInit();
    char norm[64];
    NormalizeName(path, norm, sizeof(norm));
    for (int i = 0; i < MAX_MEMCARD_FILES; i++) {
        if (s_mc_files[i].used && strcmp(s_mc_files[i].name, norm) == 0) {
            s_mc_files[i].used = 0;
            return 1;
        }
    }
    return 0;
}

long my_rename(char* oldName, char* newName) {
    EnsureMcInit();
    char o[64], n[64];
    NormalizeName(oldName, o, sizeof(o));
    NormalizeName(newName, n, sizeof(n));
    for (int i = 0; i < MAX_MEMCARD_FILES; i++) {
        if (s_mc_files[i].used && strcmp(s_mc_files[i].name, o) == 0) {
            strncpy(s_mc_files[i].name, n, sizeof(s_mc_files[i].name) - 1);
            return 1;
        }
    }
    return 0;
}

int psyz_open(const char* devname, int flag) {
    EnsureMcInit();
    char norm[64];
    NormalizeName(devname, norm, sizeof(norm));
    int fidx = -1;
    for (int i = 0; i < MAX_MEMCARD_FILES; i++) {
        if (s_mc_files[i].used && strcmp(s_mc_files[i].name, norm) == 0) {
            fidx = i;
            break;
        }
    }
    if (fidx < 0 && (flag & (FCREAT | FWRITE))) {
        for (int i = 0; i < MAX_MEMCARD_FILES; i++) {
            if (!s_mc_files[i].used) {
                fidx = i;
                s_mc_files[i].used = 1;
                strncpy(s_mc_files[i].name, norm, sizeof(s_mc_files[i].name) - 1);
                s_mc_files[i].size = 0;
                break;
            }
        }
    }
    if (fidx < 0) {
        return -1;
    }
    if (flag & (FCREAT | FTRUNC)) {
        s_mc_files[fidx].size = 0;
    }
    for (int h = 0; h < 16; h++) {
        if (!s_mc_handles[h].open) {
            s_mc_handles[h].open = 1;
            s_mc_handles[h].file_idx = fidx;
            s_mc_handles[h].pos = 0;
            s_mc_handles[h].flags = flag;
            return h + 3;
        }
    }
    return -1;
}

int psyz_close(int fd) {
    int h = fd - 3;
    if (h >= 0 && h < 16 && s_mc_handles[h].open) {
        s_mc_handles[h].open = 0;
        return 0;
    }
    return -1;
}

unsigned long psyz_lseek(int fd, unsigned int offset, int flag) {
    int h = fd - 3;
    if (h < 0 || h >= 16 || !s_mc_handles[h].open) {
        return (unsigned long)-1;
    }
    MemcardFile* f = &s_mc_files[s_mc_handles[h].file_idx];
    int npos = s_mc_handles[h].pos;
    if (flag == 0) npos = (int)offset;
    else if (flag == 1) npos += (int)offset;
    else if (flag == 2) npos = f->size + (int)offset;
    if (npos < 0) npos = 0;
    if (npos > MAX_MEMCARD_FILE_SIZE) npos = MAX_MEMCARD_FILE_SIZE;
    s_mc_handles[h].pos = npos;
    return (unsigned long)npos;
}

long psyz_read(long fd, void* buf, long n) {
    int h = (int)fd - 3;
    if (h < 0 || h >= 16 || !s_mc_handles[h].open || !buf || n < 0) {
        return -1;
    }
    MemcardFile* f = &s_mc_files[s_mc_handles[h].file_idx];
    int avail = f->size - s_mc_handles[h].pos;
    if (avail < 0) avail = 0;
    int to_read = n < avail ? (int)n : avail;
    if (to_read > 0) {
        memcpy(buf, f->data + s_mc_handles[h].pos, (size_t)to_read);
        s_mc_handles[h].pos += to_read;
    }
    return to_read;
}

int psyz_write(int fd, char* buf, int n) {
    int h = fd - 3;
    if (h < 0 || h >= 16 || !s_mc_handles[h].open || !buf || n < 0) {
        return -1;
    }
    MemcardFile* f = &s_mc_files[s_mc_handles[h].file_idx];
    int space = MAX_MEMCARD_FILE_SIZE - s_mc_handles[h].pos;
    int to_write = n < space ? n : space;
    if (to_write > 0) {
        memcpy(f->data + s_mc_handles[h].pos, buf, (size_t)to_write);
        s_mc_handles[h].pos += to_write;
        if (s_mc_handles[h].pos > f->size) {
            f->size = s_mc_handles[h].pos;
        }
    }
    return to_write;
}

long psyz_ioctl(int fd, int com, int arg) {
    (void)fd;
    (void)com;
    (void)arg;
    return -1;
}
