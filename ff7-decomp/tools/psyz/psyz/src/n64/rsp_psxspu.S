#include <rsp_queue.inc>
#include "psxspu_rsp.h"

###############################################################################
# PS1 SPU voice mixer: ADPCM decode, 2-tap resampling, envelope and volume,
# bit-exact with spu_voice_run_16000() / spu_pull_chunk_16000().
#
# The CPU owns the control state (envelope, pitch counter, block order, loop
# flags). This overlay owns the sample state of each voice, 64 bytes in RDRAM:
#   +0  the last decoded block      (28 x s16)
#   +56 ADPCM history h1, h2        (2 x s16)
#   +60 interpolation taps g1, g2   (2 x s16)
#
# A round is at most SPU_ROUND frames: Begin, one Voice per voice, Flush.
# The accumulators live in .bss across those commands, so the CPU queues a
# whole round in one high priority sequence.
###############################################################################

    .data

    RSPQ_BeginOverlayHeader
        RSPQ_DefineCommand CmdBegin, 8
        RSPQ_DefineCommand CmdFlush, 20
        RSPQ_DefineCommand CmdVoice, 64
        RSPQ_DefineCommand CmdVoice, 96
        RSPQ_DefineCommand CmdVoice, 128
        RSPQ_DefineCommand CmdVoice, 192
    RSPQ_EndOverlayHeader

    RSPQ_EmptySavedState

    .align 1
FILTERS:
    .short Filter0 - _start, Filter1 - _start, Filter2 - _start
    .short Filter3 - _start, Filter4 - _start, Filter4 - _start
    .short Filter4 - _start, Filter4 - _start

    .bss

    .align 4
ACC_LL:     .ds.b SPU_ROUND * 2     # 32-bit accumulators, split in halves
ACC_LH:     .ds.b SPU_ROUND * 2
ACC_RL:     .ds.b SPU_ROUND * 2
ACC_RH:     .ds.b SPU_ROUND * 2
OUTBUF:     .ds.b SPU_ROUND * 4
G1:         .ds.b 16
G2:         .ds.b 16
FW:         .ds.b 16
BLOCK:      .ds.b 16
STATE:      .ds.b 64
RING:       .ds.b 256               # decoded samples, 128 entries
STATE_ADDR: .ds.l 1

    .text

###############################################################################
# Begin: clear the accumulators, then load the CD contribution if there is one.
#   a1: RDRAM address of SPU_ROUND interleaved stereo s16 CD samples, or 0
###############################################################################
    .func CmdBegin
CmdBegin:
    li s1, %lo(ACC_LL)
    li t3, %lo(ACC_LL) + SPU_ROUND * 8
1:  sqv vzero, 0, 0,s1
    addiu s1, 16
    bne s1, t3, 1b
    nop
    beqz a1, RSPQ_Loop
    nop
    move s0, a1
    li s4, %lo(OUTBUF)
    jal DMAIn
     li t0, DMA_SIZE(SPU_ROUND * 4, 1)
    li s1, 0
    li s2, %lo(OUTBUF)
    li t3, SPU_ROUND * 2
2:  lh t0, 0(s2)
    lh t1, 2(s2)
    sh t0, %lo(ACC_LL)(s1)
    sh t1, %lo(ACC_RL)(s1)
    sra t0, 15
    sra t1, 15
    sh t0, %lo(ACC_LH)(s1)
    sh t1, %lo(ACC_RH)(s1)
    addiu s1, 2
    bne s1, t3, 2b
    addiu s2, 4
    j RSPQ_Loop
    nop
    .endfunc

###############################################################################
# Flush: out = clamp16((acc * main_vol) >> 14), interleaved to RDRAM.
#   a0: frames in bits 0..15
#   a1: main volume left << 16 | right
#   a2: RDRAM destination (8-byte aligned)
#   a3: RDRAM address of the completion word, or 0
#   w4: value to store there
###############################################################################
    .func CmdFlush
CmdFlush:
    lw k0, CMD_ADDR(16, 20)
    andi a0, 0xFFFF
    srl t0, a1, 16
    mtc2 t0, $v07.e0
    mtc2 a1, $v07.e1
    li s1, %lo(ACC_LL)
    li s2, %lo(OUTBUF)
    sll t3, a0, 1
    addu t3, s1                         # end of the left accumulator
1:  lqv $v01, 0, 0,s1
    lqv $v02, 0, SPU_ROUND * 2,s1
    addiu t4, s1, SPU_ROUND * 4
    lqv $v03, 0, 0,t4
    lqv $v04, 0, SPU_ROUND * 2,t4
    # keep the low 32 bits of the product, as the C multiply does, then
    # (that * 4) >> 16 with signed saturation
    vmudn $v05, $v01, $v07.e0
    vmadh $v05, $v02, $v07.e0
    vsar $v08, COP2_ACC_MD
    vsar $v09, COP2_ACC_LO
    vmudn $v05, $v09, K4
    vmadh $v05, $v08, K4
    vmudn $v06, $v03, $v07.e1
    vmadh $v06, $v04, $v07.e1
    vsar $v08, COP2_ACC_MD
    vsar $v09, COP2_ACC_LO
    vmudn $v06, $v09, K4
    vmadh $v06, $v08, K4
    ssv $v05.e0,  0,s2
    ssv $v06.e0,  2,s2
    ssv $v05.e1,  4,s2
    ssv $v06.e1,  6,s2
    ssv $v05.e2,  8,s2
    ssv $v06.e2, 10,s2
    ssv $v05.e3, 12,s2
    ssv $v06.e3, 14,s2
    ssv $v05.e4, 16,s2
    ssv $v06.e4, 18,s2
    ssv $v05.e5, 20,s2
    ssv $v06.e5, 22,s2
    ssv $v05.e6, 24,s2
    ssv $v06.e6, 26,s2
    ssv $v05.e7, 28,s2
    ssv $v06.e7, 30,s2
    addiu s1, 16
    blt s1, t3, 1b
    addiu s2, 32

    move s0, a2
    li s4, %lo(OUTBUF)
    sll t0, a0, 2
    jal DMAOut
     addiu t0, -1

    beqz a3, RSPQ_Loop
    nop
    sw k0, %lo(BLOCK)
    sw k0, %lo(BLOCK) + 4
    move s0, a3
    li s4, %lo(BLOCK)
    jal DMAOut
     li t0, DMA_SIZE(8, 1)
    j RSPQ_Loop
    nop
    .endfunc

###############################################################################
# Voice
#   w0: flags << 16 | frames << 8 | new blocks
#       flags: SPU_VOICE_*, bits 3..7 = samples used of the saved block
#   w1: pitch counter (16.16)    w2: step
#   w3: volume left << 16 | right
#   w4: RDRAM voice state        w5: RDRAM SPU RAM
#   w6..: u16 envelope per 8 frames (padded to a word), u16 block address / 8
#
# The stream is: the two taps, what is left of the saved block, then the new
# blocks. A frame that has consumed n samples reads entries n and n + 1.
###############################################################################

#define env_ptr     s2
#define blk_ptr     s3
#define blk_left    s5
#define dend        s6          // decoded stream entries, ring index = dend & 127
#define h1          s7
#define h2          fp
#define nreal       k0          // samples the voice has before it ends
#define flags       k1
#define pos         a1
#define sinc        a2
#define frames      a3
#define ram_base    sp
#define cpos        t8
#define lanes       t9          // lane byte offset

    .func CmdVoice
CmdVoice:
    subu t3, rspq_dmem_buf_ptr, rspq_cmd_size
    addiu t3, %lo(RSPQ_DMEM_BUFFER)     # start of this command
    srl flags, a0, 16
    andi flags, 0xFF
    srl frames, a0, 8
    andi frames, 0xFF
    andi blk_left, a0, 0xFF

    lw t0, 12(t3)
    srl t1, t0, 16
    mtc2 t1, $v07.e0
    mtc2 t0, $v07.e1
    lw s0, 16(t3)
    sw s0, %lo(STATE_ADDR)
    lw ram_base, 20(t3)

    addiu env_ptr, t3, 24
    addiu t0, frames, 15                # envelope halfwords rounded up to even
    srl t0, 4
    sll t0, 2
    addu blk_ptr, env_ptr, t0

    li s4, %lo(STATE)
    jal DMAIn
     li t0, DMA_SIZE(64, 1)

    lh h1, %lo(STATE) + 56
    lh h2, %lo(STATE) + 58
    andi t0, flags, SPU_VOICE_RESET
    beqz t0, 1f
    li dend, 2
    li h1, 0
    li h2, 0
1:  andi t0, flags, SPU_VOICE_PARTIAL
    beqz t0, 3f
    srl t1, flags, 3                    # samples already used
    subu dend, t1
    li t2, 0
2:  lh t0, %lo(STATE)(t2)
    sll t1, dend, 1
    andi t1, 0xFF
    sh t0, %lo(RING)(t1)
    addiu t2, 2
    slti t0, t2, 56
    bnez t0, 2b
    addiu dend, 1
3:  sll t0, blk_left, 5                 # nreal = buffered + blocks * 28
    sll t1, blk_left, 2
    subu nreal, t0, t1
    addu nreal, dend
    addiu nreal, -2
    lw t0, %lo(STATE) + 60              # the taps go in front of the stream
    sw t0, %lo(RING)

    li s1, %lo(ACC_LL)
    subu pos, sinc                      # pos is pre-incremented

GroupLoop:
    lhu t0, 0(env_ptr)
    addiu env_ptr, 2
    beqz t0, SilentGroup
    sll t0, 1
    mtc2 t0, $v06.e0                    # envelope * 2, for vmudm

    li t0, %lo(G1)
    sqv vzero, 0,  0,t0
    sqv vzero, 0, 16,t0
    sqv vzero, 0, 32,t0
    li lanes, 0
LaneLoop:
    addu pos, sinc
    srl cpos, pos, 16
    andi a0, pos, 0xFF00
    slt t0, nreal, cpos
    beqz t0, 1f
    nop
    addiu cpos, nreal, 1                # ran off the end of the voice
    li a0, 0
1:  addiu t0, cpos, 2
    slt t0, dend, t0
    beqz t0, 2f
    nop
    jal DecodeBlock
     nop
    j 1b
     nop
2:  sll t0, cpos, 1
    andi t1, t0, 0xFF
    lh t2, %lo(RING)(t1)
    addiu t0, 2
    andi t0, 0xFF
    lh t3, %lo(RING)(t0)
    sh a0, %lo(FW)(lanes)
    sh t2, %lo(G1)(lanes)
    sh t3, %lo(G2)(lanes)
    addiu frames, -1
    addiu lanes, 2
    beqz frames, 3f
    li t0, 16
    bne lanes, t0, LaneLoop
    nop
3:  li t0, %lo(G1)
    lqv $v01, 0,  0,t0
    lqv $v02, 0, 16,t0
    lqv $v03, 0, 32,t0
    lqv $v11, 0, 0,s1
    lqv $v12, 0, SPU_ROUND * 2,s1
    addiu t1, s1, SPU_ROUND * 4
    vnor $v04, $v03, $v03               # 0xFFFF - fw
    # s = (g2 * fw + g1 * (0x10000 - fw)) >> 16
    vmudm $v05, $v02, $v03
    vmadm $v05, $v01, $v04
    vmadm $v05, $v01, K1
    vmudm $v08, $v05, $v06.e0           # (s * env) >> 15
    # vmacf on a cleared accumulator is (a * b) >> 15
    vmudh $v14, vzero, vzero
    vmacf $v09, $v08, $v07.e0
    vmudh $v14, vzero, vzero
    vmacf $v10, $v08, $v07.e1
    # 32-bit accumulate
    vmudm $v13, $v09, K2                # sign extension
    vaddc $v11, $v11, $v09
    vadd  $v12, $v12, $v13
    sqv $v11, 0, 0,s1
    sqv $v12, 0, SPU_ROUND * 2,s1
    lqv $v11, 0, 0,t1
    lqv $v12, 0, SPU_ROUND * 2,t1
    vmudm $v13, $v10, K2
    vaddc $v11, $v11, $v10
    vadd  $v12, $v12, $v13
    sqv $v11, 0, 0,t1
    sqv $v12, 0, SPU_ROUND * 2,t1
    bnez frames, GroupLoop
    addiu s1, 16
    j VoiceDone
    nop

SilentGroup:
    # only move the position, decoding what it passes over
    li lanes, 8
1:  addu pos, sinc
    addiu frames, -1
    beqz frames, 2f
    addiu lanes, -1
    bnez lanes, 1b
    nop
2:  srl cpos, pos, 16
    slt t0, nreal, cpos
    beqz t0, 3f
    nop
    addiu cpos, nreal, 1
3:  addiu t0, cpos, 2
    slt t0, dend, t0
    beqz t0, 4f
    nop
    jal DecodeBlock
     nop
    j 3b
     nop
4:  bnez frames, GroupLoop
    addiu s1, 16

VoiceDone:
    sll t0, cpos, 1
    andi t1, t0, 0xFF
    lh t2, %lo(RING)(t1)
    addiu t0, 2
    andi t0, 0xFF
    lh t3, %lo(RING)(t0)
    sh t2, %lo(STATE) + 60
    sh t3, %lo(STATE) + 62
    sh h1, %lo(STATE) + 56
    sh h2, %lo(STATE) + 58
    lw s0, %lo(STATE_ADDR)
    li s4, %lo(STATE)
    jal DMAOut
     li t0, DMA_SIZE(64, 1)
    j RSPQ_Loop
    nop
    .endfunc

###############################################################################
# Append the next block to the ring and keep a copy of it in the state. Past
# the last block, append a zero. Clobbers v0, v1, t0-t7, s0, s4, at.
###############################################################################
    .func DecodeBlock
DecodeBlock:
    bnez blk_left, 1f
    sll t0, dend, 1
    andi t0, 0xFF
    sh zero, %lo(RING)(t0)
    jr ra
     addiu dend, 1
1:  move v1, ra
    lhu t3, 0(blk_ptr)
    addiu blk_ptr, 2
    addiu blk_left, -1
    sll s0, t3, 3
    addu s0, ram_base
    li s4, %lo(BLOCK)
    li t4, 0xFFFF
    beq t3, t4, 2f                      # block wraps at the end of SPU RAM
    nop
    jal DMAIn
     li t0, DMA_SIZE(16, 1)
    j 3f
     nop
2:  jal DMAIn
     li t0, DMA_SIZE(8, 1)
    move s0, ram_base
    li s4, %lo(BLOCK) + 8
    jal DMAIn
     li t0, DMA_SIZE(8, 1)
3:  lbu t0, %lo(BLOCK) + 0
    andi t3, t0, 0x0F                   # shift
    sltiu t1, t3, 13
    bnez t1, 4f
    addiu t3, 16                        # t3 = right shift amount
    li t3, 19
4:  srl t0, 3
    andi t0, 0x0E                       # filter index * 2
    lhu t4, %lo(FILTERS)(t0)            # predictor routine
    sll t5, dend, 1                     # ring write offset
    li t6, 0                            # output byte offset
5:  srl t0, t6, 2
    lbu v0, %lo(BLOCK) + 2(t0)
    andi t0, t6, 2
    bnez t0, 6f
    sll t1, v0, 24                      # odd sample: high nibble
    sll t1, v0, 28                      # even sample: low nibble
6:  jalr t7, t4                         # t0 = (h1 * f0 + h2 * f1) >> 6
    srav t1, t1, t3
    addu t1, t0
    sll t2, t1, 16
    sra t2, t2, 16
    beq t2, t1, 7f
    nop
    bgez t1, 7f
    li t1, 32767
    li t1, -32768
7:  move h2, h1
    move h1, t1
    andi t5, 0xFF
    sh t1, %lo(RING)(t5)
    sh t1, %lo(STATE)(t6)
    addiu t6, 2
    slti t0, t6, 56
    bnez t0, 5b
    addiu t5, 2
    jr v1
     addiu dend, 28
    .endfunc

# Predictors: t0 = (h1 * f0 + h2 * f1) >> 6. Clobber t2, s4; return through t7.
Filter0:
    jr t7
     li t0, 0
Filter1:                                # 60, 0
    sll t0, h1, 6
    sll t2, h1, 2
    subu t0, t2
    jr t7
     sra t0, 6
Filter2:                                # 115, -52 = 128 h1 - 13 (h1 + 4 h2)
    sll t2, h2, 2
    addu t2, h1
    sll t0, h1, 7
    subu t0, t2
    sll s4, t2, 2
    subu t0, s4
    sll s4, t2, 3
    subu t0, s4
    jr t7
     sra t0, 6
Filter3:                                # 98, -55
    sll t0, h1, 7
    sll t2, h1, 5
    subu t0, t2
    sll t2, h1, 1
    addu t0, t2
    sll t2, h2, 6
    subu t0, t2
    sll t2, h2, 3
    addu t0, t2
    addu t0, h2
    jr t7
     sra t0, 6
Filter4:                                # 122, -60 = 60 (2 h1 - h2) + 2 h1
    sll t2, h1, 1
    subu s4, t2, h2
    sll t0, s4, 6
    sll s4, s4, 2
    subu t0, s4
    addu t0, t2
    jr t7
     sra t0, 6
