// N64: the minigames are overlays (ff7_n64.ld). They all link at the start of
// the shared region, which the battle and world primitive buffers use the
// rest of the time; build.sh puts each one in the ROM filesystem.
#include <libdragon.h>
#include <string.h>
#include "mini_ovl.h"

void N64_MovieStop(int keep_cam); // n64_gpu.c

extern char __ovlregion_start[], __ovlregion_end[];
#define OVL_SYMS(n) extern char __ovl_##n##_start[], __ovl_##n##_data_end[], __ovl_##n##_end[];
OVL_SYMS(highway)
OVL_SYMS(chocobo)
OVL_SYMS(snobo)
OVL_SYMS(snobo2)
OVL_SYMS(condor)
OVL_SYMS(jet)
OVL_SYMS(submar)
#define OVL(n) {"ovl/" #n ".ovl", __ovl_##n##_start, __ovl_##n##_data_end, __ovl_##n##_end}

static const struct {
    const char* path;
    char *start, *dataEnd, *end;
} s_Ovl[] = {OVL(highway), OVL(chocobo), OVL(snobo), OVL(snobo2), OVL(condor), OVL(jet), OVL(submar)};

// The region is not part of the loaded image: clear it as bss is cleared.
static __attribute__((constructor)) void ClearRegion(void) {
    memset(__ovlregion_start, 0, __ovlregion_end - __ovlregion_start);
    // the RDP draws into parts of it: leave no dirty cache lines behind
    data_cache_hit_writeback_invalidate(__ovlregion_start, __ovlregion_end - __ovlregion_start);
}

void NativeMiniLoad(int id) {
    size_t size = s_Ovl[id].dataEnd - s_Ovl[id].start;
    int fd;

    if (!size) {
        return; // not built (CMakeLists.txt)
    }
    fd = dfs_open(s_Ovl[id].path);

    N64_MovieStop(0); // a movie's decoder keeps its memory in the region
    rspq_wait(); // the RDP may still be reading primitives or textures from it
    assertf(fd >= 0, "no %s in the ROM", s_Ovl[id].path);
    assertf(dfs_size(fd) == size, "%s does not match the program", s_Ovl[id].path);
    data_cache_hit_writeback_invalidate(s_Ovl[id].start, size);
    dfs_read(s_Ovl[id].start, 1, size, fd);
    dfs_close(fd);
    memset(s_Ovl[id].dataEnd, 0, s_Ovl[id].end - s_Ovl[id].dataEnd);
    data_cache_hit_writeback(s_Ovl[id].start, size);
    inst_cache_hit_invalidate(s_Ovl[id].start, size);
}

// The buffers that share the region expect to find it as they left a cold boot.
void NativeMiniUnload(void) {
    rspq_wait();
    ClearRegion();
}
