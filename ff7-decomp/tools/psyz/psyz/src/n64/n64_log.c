#include <psyz.h>
#include <psyz/log.h>
#include <debug.h>
#include <stdarg.h>
#include <stdio.h>

static int s_debug_inited = 0;

void psyz_log(unsigned int level, const char* file, unsigned int line,
              const char* func, const char* fmt, ...) {
    static const char levels[] = "DIWE";
    char buf[512];
    va_list args;

    if (!s_debug_inited) {
        s_debug_inited = 1;
        debug_init_isviewer();
    }
    if (level >= sizeof(levels) - 1) {
        return;
    }
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    debugf("[%c][%s:%d][%s] %s\n", levels[level], file, (int)line, func, buf);
}
