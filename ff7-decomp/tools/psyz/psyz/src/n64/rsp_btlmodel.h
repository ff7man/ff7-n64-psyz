// Shared between rsp_btlmodel.S and n64_rspmodel.inc
#ifndef RSP_BTLMODEL_H
#define RSP_BTLMODEL_H

#define BTLM_MAX_VERTS 256 // vertices of one part (the DMEM vertex cache)
#define BTLM_CLIP_H 166    // height of the battle view, as in func_800D29D4

#define BTLM_NO_CULL 1
#define BTLM_FLIPPED 2
#define BTLM_ZBUF 4
#define BTLM_NODRAW 8 // check build: log the triangles only

#endif
