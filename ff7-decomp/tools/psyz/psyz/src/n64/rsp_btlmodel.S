#include <rsp_queue.inc>
#include "rsp_btlmodel.h"

###############################################################################
# Battle model parts: transforms the vertices of one part and sends its opaque
# Gouraud triangles and quads to the RDP.
#
# One command per part, so nothing has to survive between commands. The vertex
# results are those of N64_BtlTransformVerts (battle2.c), including the PS1
# GTE's approximate divide, and the face tests are those of func_800D29D4 and
# EmitRspQuad, so the triangles match the ones the CPU path draws.
#
# Command (64 bytes):
#   w0   command | number of vertices
#   w1   vertices (SVECTOR array, 4 or 8 byte aligned)
#   w2-6 rotation matrix by columns (9 x s16), then h
#   w7-9 translation
#   w10  ofx | ofy
#   w11  screen offset x | y, added to the projected point
#   w12  Gouraud triangle entries (the quads follow them)
#   w13  triangle count | quad count
#   w14  flags (BTLM_*)
#   w15  FF7_RSP_MODELS_CHECK: where to log the results
###############################################################################

#define CMD_SIZE        64
#define FACE_CHUNK      8
#define VTX_SIZE        24      // layout of RDPQ_Triangle_Send_Async
// A shaded Z triangle is 112 bytes, but the triangle routine also writes the
// unused texture words, so each buffer needs the full size
#define OUT_SIZE        0xB0

    .data

    RSPQ_BeginOverlayHeader
        RSPQ_DefineCommand CmdModel, CMD_SIZE
    RSPQ_EndOverlayHeader

    RSPQ_EmptySavedState

# The divide table of the PS1 GTE (g_psyz_unr_table)
UNR_TABLE:
    .byte 0xFF,0xFD,0xFB,0xF9,0xF7,0xF5,0xF3,0xF1,0xEF,0xEE,0xEC,0xEA
    .byte 0xE8,0xE6,0xE4,0xE3,0xE1,0xDF,0xDD,0xDC,0xDA,0xD8,0xD6,0xD5
    .byte 0xD3,0xD1,0xD0,0xCE,0xCD,0xCB,0xC9,0xC8,0xC6,0xC5,0xC3,0xC1
    .byte 0xC0,0xBE,0xBD,0xBB,0xBA,0xB8,0xB7,0xB5,0xB4,0xB2,0xB1,0xB0
    .byte 0xAE,0xAD,0xAB,0xAA,0xA9,0xA7,0xA6,0xA4,0xA3,0xA2,0xA0,0x9F
    .byte 0x9E,0x9C,0x9B,0x9A,0x99,0x97,0x96,0x95,0x94,0x92,0x91,0x90
    .byte 0x8F,0x8D,0x8C,0x8B,0x8A,0x89,0x87,0x86,0x85,0x84,0x83,0x82
    .byte 0x81,0x7F,0x7E,0x7D,0x7C,0x7B,0x7A,0x79,0x78,0x77,0x75,0x74
    .byte 0x73,0x72,0x71,0x70,0x6F,0x6E,0x6D,0x6C,0x6B,0x6A,0x69,0x68
    .byte 0x67,0x66,0x65,0x64,0x63,0x62,0x61,0x60,0x5F,0x5E,0x5D,0x5D
    .byte 0x5C,0x5B,0x5A,0x59,0x58,0x57,0x56,0x55,0x54,0x53,0x53,0x52
    .byte 0x51,0x50,0x4F,0x4E,0x4D,0x4D,0x4C,0x4B,0x4A,0x49,0x48,0x48
    .byte 0x47,0x46,0x45,0x44,0x43,0x43,0x42,0x41,0x40,0x3F,0x3F,0x3E
    .byte 0x3D,0x3C,0x3C,0x3B,0x3A,0x39,0x39,0x38,0x37,0x36,0x36,0x35
    .byte 0x34,0x33,0x33,0x32,0x31,0x31,0x30,0x2F,0x2E,0x2E,0x2D,0x2C
    .byte 0x2C,0x2B,0x2A,0x2A,0x29,0x28,0x28,0x27,0x26,0x26,0x25,0x24
    .byte 0x24,0x23,0x22,0x22,0x21,0x20,0x20,0x1F,0x1E,0x1E,0x1D,0x1D
    .byte 0x1C,0x1B,0x1B,0x1A,0x19,0x19,0x18,0x18,0x17,0x16,0x16,0x15
    .byte 0x15,0x14,0x14,0x13,0x12,0x12,0x11,0x11,0x10,0x0F,0x0F,0x0E
    .byte 0x0E,0x0D,0x0D,0x0C,0x0C,0x0B,0x0A,0x0A,0x09,0x09,0x08,0x08
    .byte 0x07,0x07,0x06,0x06,0x05,0x05,0x04,0x04,0x03,0x03,0x02,0x02
    .byte 0x01,0x01,0x00,0x00,0x00

# The three vertices handed to the triangle routine; the texture fields stay 0
    .align 3
VTXS:
    .long 0, 0, 0, 0, 0x10000, 0x10000
    .long 0, 0, 0, 0, 0x10000, 0x10000
    .long 0, 0, 0, 0, 0x10000, 0x10000

    .bss

    .align 4
# x, y (s13.2, screen offset applied), RDP depth, clip and outcode bits
VCACHE:     .ds.b BTLM_MAX_VERTS * 8 + 16
    .align 3
FACEBUF:    .ds.b FACE_CHUNK * 24 + 8
    .align 3
OUTBUF:     .ds.b OUT_SIZE * 2

    .text

# rsp_queue.inc turns reordering off; the code here leaves the delay slots to
# the assembler (the libdragon code included at the end needs it off again)
    .set reorder

#define M_COL0  $v10
#define M_COL1  $v11
#define M_COL2  $v12
#define VIN     $v01
#define VHI     $v03
#define VLO     $v04
#define AH      $v13
#define AL      $v14
#define BH      $v15
#define BL      $v16
#define RH      $v17
#define RL      $v18

# (A * B) >> 16 of two 32-bit numbers, per element. The result is read from the
# accumulator: the multiply outputs would be clamped.
.macro mul32
    vmudl $v29, AL, BL
    vmadm $v29, AH, BL
    vmadn $v29, AL, BH
    vmadh $v29, AH, BH
    vsar RH, COP2_ACC_MD
    vsar RL, COP2_ACC_LO
.endm

# RH:RL element e as a signed 32-bit register
.macro get32 reg, tmp, e
    mfc2 \reg, RH\e
    mfc2 \tmp, RL\e
    sll \reg, 16
    andi \tmp, 0xFFFF
    or \reg, \tmp
.endm

# (row . vertex >> 12) + translation
.macro row reg, tmp, e, trans
    mfc2 \reg, VHI\e
    mfc2 \tmp, VLO\e
    sll \reg, 16
    andi \tmp, 0xFFFF
    or \reg, \tmp
    sra \reg, 12
    addu \reg, \trans
.endm

.macro clamp_s16 reg, tmp
    sra \tmp, \reg, 15
    addiu \tmp, 1
    sltiu \tmp, 2
    bnez \tmp, 7f
    sra \reg, 31
    xori \reg, 0x7FFF
7:
.endm

#define r_tx    s5
#define r_ty    s6
#define r_tz    s7
#define r_h     k0
#define r_ofx   k1
#define r_ofy   sp
#define r_bx    t8
#define r_by    t9
#define r_out   s1
#define r_in    s2
#define r_n     v1

    .func CmdModel
CmdModel:
    addiu s3, rspq_dmem_buf_ptr, %lo(RSPQ_DMEM_BUFFER) - CMD_SIZE
    # the matrix columns, in elements 0..2
    lsv M_COL0.e0,  8,s3
    lsv M_COL0.e1, 10,s3
    lsv M_COL0.e2, 12,s3
    lsv M_COL1.e0, 14,s3
    lsv M_COL1.e1, 16,s3
    lsv M_COL1.e2, 18,s3
    lsv M_COL2.e0, 20,s3
    lsv M_COL2.e1, 22,s3
    lsv M_COL2.e2, 24,s3
    lhu r_h, 26(s3)
    lw r_tx, 28(s3)
    lw r_ty, 32(s3)
    lw r_tz, 36(s3)
    lh r_ofx, 40(s3)
    lh r_ofy, 42(s3)
    lh r_bx, 44(s3)
    lh r_by, 46(s3)

    # load the vertices into the cache and transform them in place: the results
    # never run ahead of the input, which starts 0 or 4 bytes further on
    andi r_n, a0, 0xFFFF
    sll t0, r_n, 3
    andi t1, a1, 7
    addu t0, t1
    addiu t0, -1
    move s0, a1
    li s4, %lo(VCACHE)
    jal DMAIn
    move r_in, s4
    li r_out, %lo(VCACHE)

vertex_loop:
    ldv VIN.e0, 0,r_in
    addiu r_in, 8
    vmudh $v02, M_COL0, VIN.e0
    vmadh $v02, M_COL1, VIN.e1
    vmadh $v02, M_COL2, VIN.e2
    vsar VHI, COP2_ACC_HI
    vsar VLO, COP2_ACC_MD

#define r_ir1   a0
#define r_ir2   a1
#define r_sz    a2
#define r_div   a3
#define r_flags t7
    row r_ir1, t0, .e0, r_tx
    row r_ir2, t0, .e1, r_ty
    row r_sz, t0, .e2, r_tz
    clamp_s16 r_ir1, t0
    clamp_s16 r_ir2, t0
    li r_flags, 0
    srl t0, r_sz, 16
    beqz t0, sz_in_range
    sra r_sz, 31
    nor r_sz, r_sz, zero
    andi r_sz, 0xFFFF
    li r_flags, 0x100
sz_in_range:
    sll t0, r_sz, 1
    sltu t0, r_h, t0
    move t1, r_h                # numerator
    bnez t0, divide
    li r_div, 0x1FFFF
    ori r_flags, 0x100
    j project

divide:
    # normalise so the divisor has its top bit set
    move t2, r_sz               # divisor
    andi t0, t2, 0xFF00
    bnez t0, 1f
    sll t2, 8
    sll t1, 8
1:  andi t0, t2, 0xF000
    bnez t0, 2f
    sll t2, 4
    sll t1, 4
2:  andi t0, t2, 0xC000
    bnez t0, 3f
    sll t2, 2
    sll t1, 2
3:  andi t0, t2, 0x8000
    bnez t0, 4f
    sll t2, 1
    sll t1, 1
4:  addiu t0, t2, -0x7FC0
    srl t0, 7
    lbu t3, %lo(UNR_TABLE)(t0)
    addiu t3, 0x101             # u
    # d1 = (0x2000080 - d * u) >> 8
    mtc2 t2, AL.e0
    mtc2 t3, BL.e0
    vmudn $v29, AL, BL.e0
    vsar RH, COP2_ACC_MD
    vsar RL, COP2_ACC_LO
    get32 t4, t5, .e0
    li t5, 0x2000080
    subu t4, t5, t4
    srl t4, 8
    # d2 = (0x80 + d1 * u) >> 8
    mtc2 t4, AL.e0
    srl t4, 16
    mtc2 t4, AH.e0
    vmudn $v29, AL, BL.e0
    vmadh $v29, AH, BL.e0
    vsar RH, COP2_ACC_MD
    vsar RL, COP2_ACC_LO
    get32 t4, t5, .e0
    addiu t4, 0x80
    srl t4, 8
    # (2n * d2) >> 16, then rounded down to (n * d2 + 0x8000) >> 16
    sll t1, 1
    mtc2 t1, AL.e0
    srl t1, 16
    mtc2 t1, AH.e0
    mtc2 t4, BL.e0
    srl t4, 16
    mtc2 t4, BH.e0
    mul32
    get32 r_div, t0, .e0
    addiu r_div, 1
    srl r_div, 1
    li t0, 0x20000
    sltu t0, r_div, t0
    bnez t0, project
    li r_div, 0x1FFFF

project:
    # (div * ir) >> 16 for x in element 0 and y in element 1
    mtc2 r_div, AL.e0
    mtc2 r_div, AL.e1
    srl t0, r_div, 16
    mtc2 t0, AH.e0
    mtc2 t0, AH.e1
    mtc2 r_ir1, BL.e0
    mtc2 r_ir2, BL.e1
    sra t0, r_ir1, 16
    mtc2 t0, BH.e0
    sra t0, r_ir2, 16
    mtc2 t0, BH.e1
    mul32
    get32 t0, t2, .e0
    get32 t1, t2, .e1
    addu t0, r_ofx              # sx
    addu t1, r_ofy              # sy
    # clamp to -0x400..0x3FF
    addiu t2, t0, 0x400
    sltiu t2, 0x800
    bnez t2, 1f
    sra t0, 31
    xori t0, 0x3FF
1:  addiu t2, t1, 0x400
    sltiu t2, 0x800
    bnez t2, 1f
    sra t1, 31
    xori t1, 0x3FF
1:  # outcode: 1 left, 2 right, 4 above, 8 below
    srl t2, t0, 31
    or r_flags, t2
    slti t2, t0, 320
    xori t2, 1
    sll t2, 1
    or r_flags, t2
    srl t2, t1, 31
    sll t2, 2
    or r_flags, t2
    slti t2, t1, BTLM_CLIP_H
    xori t2, 1
    sll t2, 3
    or r_flags, t2
    addu t0, r_bx
    addu t1, r_by
    sll t0, 2
    sll t1, 2
    sh t0, 0(r_out)
    sh t1, 2(r_out)
    # RDP depth grows with distance and, like 1/z, is linear on the screen:
    # 0x7FFF - 4 * h/sz, flattened for very near points (h/sz >= 0x1800)
    li t1, 0x7FFF
    sltiu t0, r_div, 0x1800
    beqz t0, 1f
    sll t0, r_div, 2
    subu t1, t0
    j 2f
1:  addiu t0, r_div, -0x1800
    srl t0, 4
    li t1, 0x2000
    subu t1, t0
2:
    sh t1, 4(r_out)
    sh r_flags, 6(r_out)
    addiu r_out, 8
    addiu r_n, -1
    bgtz r_n, vertex_loop

#ifdef FF7_RSP_MODELS_CHECK
    addiu s3, rspq_dmem_buf_ptr, %lo(RSPQ_DMEM_BUFFER) - CMD_SIZE
    lw s0, 60(s3)
    lhu t0, 2(s3)
    sll t0, 3
    addu t1, s0, t0
    sw t1, 60(s3)
    addiu t0, -1
    li s4, %lo(VCACHE)
    jal DMAOut
#endif

###############################################################################
# Faces. These registers survive the triangle routine, including its switch of
# RDP buffers (which uses sp as a return address), and the DMA routines.
###############################################################################
#define r_ram   s5      // next entry in RDRAM
#define r_left  s6      // entries left to load
#define r_size  s7      // 20 triangles, 24 quads
#define r_face  fp      // entry in FACEBUF
#define r_cnt   s2      // entries left in FACEBUF
#define r_mode  k1      // BTLM_* flags
#define r_flip  t8      // -1 after an odd number of mirrors
#define r_buf   s1      // output buffer in use
#define r_ra    k0
#define r_ra2   t9

    addiu s3, rspq_dmem_buf_ptr, %lo(RSPQ_DMEM_BUFFER) - CMD_SIZE
    lw r_ram, 48(s3)
    lhu r_left, 52(s3)
    lw r_mode, 56(s3)
    li r_size, 20
    andi t0, r_mode, BTLM_FLIPPED
    sltu t0, zero, t0
    subu r_flip, zero, t0
    li r_buf, %lo(OUTBUF)

run_loop:
    blez r_left, run_done
    li r_cnt, FACE_CHUNK
    slt t0, r_left, r_cnt
    beqz t0, 1f
    nop
    move r_cnt, r_left
1:  subu r_left, r_cnt
    # bytes = count * size
    sll t0, r_cnt, 4
    sll t1, r_cnt, 2
    li t2, 20
    beq r_size, t2, 1f
    sll t1, r_cnt, 3
1:  addu t0, t1
    move s0, r_ram
    addu r_ram, t0
    andi t1, s0, 7
    addu t0, t1
    addiu t0, -1
    li s4, %lo(FACEBUF)
    jal DMAIn
    move r_face, s4

face_loop:
    lhu a0, 0(r_face)
    lhu a1, 2(r_face)
    lhu a2, 4(r_face)
    addiu a0, %lo(VCACHE)
    addiu a1, %lo(VCACHE)
    addiu a2, %lo(VCACHE)
    lhu t0, 6(a0)
    lhu t1, 6(a1)
    lhu t2, 6(a2)
    or t3, t0, t1
    or t3, t2
    andi t3, 0x100
    bnez t3, face_next
    and t3, t0, t1
    and t3, t2
    li t4, 24
    bne r_size, t4, 1f
    nop
    lhu a3, 6(r_face)
    addiu a3, %lo(VCACHE)
    lhu t0, 6(a3)
    and t3, t0
1:  andi t3, 0xF
    bnez t3, face_next
    nop
    jal area
    # t0 = area of (0,1,2), zero or negative or positive
    li t4, 24
    beq r_size, t4, quad

    beqz t0, face_next          # no area: nothing to draw either way
    andi t1, r_mode, BTLM_NO_CULL
    bnez t1, 1f
    xor t1, t0, r_flip
    bltz t1, face_next
    nop
1:  lw t3, 8(r_face)
    lw t4, 12(r_face)
    lw t5, 16(r_face)
    jal emit
    j face_next

quad:
    # culled by (0,1,2) only; a first half without area does not cull it
    andi t1, r_mode, BTLM_NO_CULL
    bnez t1, 1f
    nop
    beqz t0, 1f
    xor t1, t0, r_flip
    bltz t1, face_next
    nop
1:  beqz t0, 2f
    nop
    lw t3, 8(r_face)
    lw t4, 12(r_face)
    lw t5, 16(r_face)
    jal emit
2:  # the second half is (3,1,2), as EmitRspQuad sends it
    lhu a0, 6(r_face)
    lhu a1, 2(r_face)
    lhu a2, 4(r_face)
    addiu a0, %lo(VCACHE)
    addiu a1, %lo(VCACHE)
    addiu a2, %lo(VCACHE)
    jal area
    beqz t0, face_next
    nop
    lw t3, 20(r_face)
    lw t4, 12(r_face)
    lw t5, 16(r_face)
    jal emit

face_next:
    addu r_face, r_size
    addiu r_cnt, -1
    bgtz r_cnt, face_loop
    j run_loop

run_done:
    li t0, 24
    beq r_size, t0, all_done
    # the quads follow the triangles, behind their own count word
    li r_size, 24
    addiu s3, rspq_dmem_buf_ptr, %lo(RSPQ_DMEM_BUFFER) - CMD_SIZE
    lhu r_left, 54(s3)
    addiu r_ram, 4
    j run_loop

all_done:
    li ra, %lo(RSPQ_Loop)
    j RDPQ_Triangle_Send_End
    .endfunc

###############################################################################
# Signed area (twice) of the cache entries a0, a1, a2 into t0. Leaves the
# entries in $v01-$v03.
###############################################################################
    .func area
area:
    ldv $v01.e0, 0,a0
    ldv $v02.e0, 0,a1
    ldv $v03.e0, 0,a2
    vsubc $v05, $v02, $v01
    vsubc $v06, $v03, $v01
    vsubc $v07, vzero, $v05
    vmudh $v29, $v05, $v06.e1
    vmadh $v29, $v06, $v07.e1
    vsar $v08, COP2_ACC_HI
    vsar $v09, COP2_ACC_MD
    mfc2 t0, $v08.e0
    mfc2 t1, $v09.e0
    sll t0, 16
    andi t1, 0xFFFF
    or t0, t1
    jr ra
    .endfunc

###############################################################################
# Sends the triangle of the cache entries a0, a1, a2 (already in $v01-$v03)
# with the colours t3, t4, t5. Like PushShadedPoly, one that spans more than
# 1023 x 511 pixels is dropped.
###############################################################################
    .func emit
emit:
    vge $v07, $v01, $v02
    vge $v07, $v07, $v03
    vlt $v08, $v01, $v02
    vlt $v08, $v08, $v03
    vsubc $v07, $v07, $v08
    mfc2 t0, $v07.e0
    mfc2 t1, $v07.e1
    andi t0, 0xFFFF
    andi t1, 0xFFFF
    sltiu t0, 1023 * 4 + 1
    sltiu t1, 511 * 4 + 1
    and t0, t1
    beqz t0, JrRa
    ori t3, 0xFF
    ori t4, 0xFF
    ori t5, 0xFF
    li t6, %lo(VTXS)
    sdv $v01.e0, 0,t6
    sdv $v02.e0, VTX_SIZE,t6
    sdv $v03.e0, VTX_SIZE*2,t6
    li t0, 0x003F               # no clipping, inside every reject plane
    sh t0, 6(t6)
    sh t0, VTX_SIZE+6(t6)
    sh t0, VTX_SIZE*2+6(t6)
    sw t3, 8(t6)
    sw t4, VTX_SIZE+8(t6)
    sw t5, VTX_SIZE*2+8(t6)

#ifdef FF7_RSP_MODELS_CHECK
    move r_ra2, ra
    addiu s3, rspq_dmem_buf_ptr, %lo(RSPQ_DMEM_BUFFER) - CMD_SIZE
    lw s0, 60(s3)
    addiu t0, s0, VTX_SIZE * 3
    sw t0, 60(s3)
    li t0, VTX_SIZE * 3 - 1
    li s4, %lo(VTXS)
    jal DMAOut
    move ra, r_ra2
#endif

    andi t0, r_mode, BTLM_NODRAW
    bnez t0, JrRa
    li a0, 0xCC00               # shaded triangle
    andi t0, r_mode, BTLM_ZBUF
    beqz t0, 1f
    li a0, 0xCD00               # shaded triangle with depth
1:  li a1, %lo(VTXS)
    li a2, %lo(VTXS) + VTX_SIZE
    li a3, %lo(VTXS) + VTX_SIZE * 2
    li v0, 2                    # culled already
    move s3, r_buf
    move r_ra, ra
    jal RDPQ_Triangle_Send_Async
    nop
    # switch buffers only if something was sent, which is then in flight
    beq s3, r_buf, 2f
    li t0, %lo(OUTBUF)
    bne r_buf, t0, 1f
    addiu r_buf, t0, OUT_SIZE
    j 2f
1:  move r_buf, t0
2:  jr r_ra
    nop
    .endfunc

RDPQ_Triangle_Clip:
RDPQ_Triangle_Cull:
    jr ra

    .set noreorder
#include <rsp_rdpq.inc>
