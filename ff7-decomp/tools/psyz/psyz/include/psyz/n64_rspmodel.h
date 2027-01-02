// Battle model parts drawn by the RSP (FF7_RSP_MODELS)
#ifndef PSYZ_N64_RSPMODEL_H
#define PSYZ_N64_RSPMODEL_H

// Screen point of the CPU path (N64_BtlTransformVerts in battle2.c), which the
// check build compares with the RSP's
typedef struct {
    unsigned int sxy;
    unsigned int zf; // sz:16 | clip:8 | outcode:8
} N64BtlScreenVtx;

// Whether the RSP can draw this part's Gouraud faces. textured is set if the
// part also has textured faces, which the CPU path draws; center receives the
// mean of its vertices, for the place in the ordering table.
int N64_RspModelInfo(const int* model, int flags, int color, int* textured, int center[3]);
// Puts the part into the ordering table bucket, using the transform now in the
// GTE, and returns the next free packet. faces counts a quad as two.
void* N64_RspModelSubmit(const int* model, int flags, int flipped, unsigned long* bucket,
                         void* prim, int* faces);
// FF7_RSP_MODELS_CHECK: compare the RSP with the CPU results
void N64_RspModelCheck(const int* model, int flags, int flipped, const N64BtlScreenVtx* cpu);
// Parts may only go to the RSP between Allow(1) and Allow(0)
void N64_RspModelAllow(int allow);

#endif
