// Shared between the SPU mixer overlay (rsp_psxspu.S) and its CPU side.
#ifndef PSXSPU_RSP_H
#define PSXSPU_RSP_H

#define SPU_ROUND 128       // stereo frames mixed in DMEM at a time

#define SPU_CMD_BEGIN 0
#define SPU_CMD_FLUSH 1
#define SPU_CMD_VOICE 2     // four sizes: 64, 96, 128 and 192 bytes

#define SPU_VOICE_PARTIAL 1 // the saved block is not used up
#define SPU_VOICE_RESET 2   // key-on: clear the ADPCM history

#endif
