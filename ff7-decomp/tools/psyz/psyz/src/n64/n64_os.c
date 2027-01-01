#include <stdint.h>
#include <timer.h>
#include "../psyz/os.h"

uint32_t Psyz_OsNowUs(void) {
    return (uint32_t)TICKS_TO_US(timer_ticks());
}

uintptr_t Psyz_OsThreadSelf(void) { return 1; }

void* Psyz_OsLockCreate(void) { return (void*)1; }
void Psyz_OsLock(void* lock) { (void)lock; }
void Psyz_OsUnlock(void* lock) { (void)lock; }

void* Psyz_OsBellCreate(void) { return (void*)1; }
void Psyz_OsBellRing(void* bell) { (void)bell; }
void Psyz_OsBellWait(void* bell, uint32_t timeout_us) {
    (void)bell;
    (void)timeout_us;
}

int Psyz_OsThreadStart(void (*fn)(void), const char* name) {
    (void)fn;
    (void)name;
    // Polled single-threaded mode via Psyz_KernelPoll()
    return -1;
}
