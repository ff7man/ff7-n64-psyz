// N64 minigame overlays (mini_ovl.c).
#ifndef MINI_OVL_H
#define MINI_OVL_H
enum { OVL_HIGHWAY, OVL_CHOCOBO, OVL_SNOBO, OVL_SNOBO2, OVL_CONDOR, OVL_JET, OVL_SUBMAR };
void NativeMiniLoad(int id);
void NativeMiniUnload(void);
#endif
