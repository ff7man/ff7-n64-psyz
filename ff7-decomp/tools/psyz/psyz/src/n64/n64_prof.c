// Sampling profiler, built with -DFF7_PROFILE=ON. A timer interrupt records the
// interrupted PC; the samples and per-frame counters go to the debug log, for
// tools/profile_report.py.
#include <libdragon.h>
#include <stdint.h>
#include <string.h>

#define SAMPLES 192 // the game has only a few KB of RAM to spare

static volatile uint32_t s_pc[SAMPLES];
static volatile int s_n;
static uint32_t s_frames, s_wait, s_prim, s_decode, s_prims, s_misses;
static long long s_t0;

static void Sample(int ovfl) {
    (void)ovfl;
    if (s_n < SAMPLES) s_pc[s_n++] = C0_EPC();
}

void N64_ProfFrame(uint32_t wait_us, uint32_t prim_us, uint32_t decode_us,
                   uint32_t prims, uint32_t misses) {
    static int started;
    if (!started) {
        started = 1;
        timer_init();
        new_timer(TICKS_FROM_US(997), TF_CONTINUOUS, Sample);
        s_t0 = timer_ticks();
        return;
    }
    s_frames++;
    s_wait += wait_us;
    s_prim += prim_us;
    s_decode += decode_us;
    s_prims += prims;
    s_misses += misses;
    if (s_n < SAMPLES / 2) return;

    static char line[SAMPLES * 9 + 1];
    static const char hex[] = "0123456789abcdef";
    int n = s_n, len = 0;
    for (int i = 0; i < n; i++) {
        uint32_t pc = s_pc[i];
        for (int b = 28; b >= 0; b -= 4) line[len++] = hex[(pc >> b) & 15];
        line[len++] = ' ';
    }
    line[len] = 0;
    debugf("PROFF %lu %lu %lu %lu %lu %lu %lu\n", (unsigned long)s_frames,
           (unsigned long)TIMER_MICROS_LL(timer_ticks() - s_t0), (unsigned long)s_wait,
           (unsigned long)s_prim, (unsigned long)s_decode, (unsigned long)s_prims,
           (unsigned long)s_misses);
    debugf("PROFS %s\n", line);
    s_frames = s_wait = s_prim = s_decode = s_prims = s_misses = 0;
    // Do not count the time spent printing.
    s_n = 0;
    s_t0 = timer_ticks();
}
