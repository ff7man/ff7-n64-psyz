#include <rsp_queue.inc>

###############################################################################
# Opaque Gouraud polygons without a texture (GP0 0x30 / 0x38), one command per
# polygon, sent in the order the ordering table is walked. Does what
# PushShadedPoly and EmitRspQuad do on the CPU (n64_gpu.c), so the triangles are
# the same: 11-bit coordinates, the 1023 x 511 span cull, the drawing offset,
# and no triangle for a half without area.
#
# CmdTri  (32 bytes): command, offset x|y, xy0-2, colour 0-2
# CmdQuad (40 bytes): command, offset x|y, xy0-3, colour 0-3
###############################################################################

#define VTX_SIZE   24      // layout of RDPQ_Triangle_Send_Async
// A shaded triangle is 96 bytes, but the triangle routine also writes the
// unused texture words, so each buffer needs the full size
#define OUT_SIZE   0xB0

    .data

    RSPQ_BeginOverlayHeader
        RSPQ_DefineCommand CmdTri, 32
        RSPQ_DefineCommand CmdQuad, 40
    RSPQ_EndOverlayHeader

    RSPQ_EmptySavedState

# The three vertices handed to the triangle routine; the texture fields stay 0
    .align 3
VTXS:
    .long 0, 0, 0, 0, 0x10000, 0x10000
    .long 0, 0, 0, 0, 0x10000, 0x10000
    .long 0, 0, 0, 0, 0x10000, 0x10000

    .bss

    .align 3
XY:         .ds.b 16            # the corners in s13.2, offset applied
    .align 3
OUTBUF:     .ds.b OUT_SIZE * 2

    .text

    .set reorder

#define r_c0    s5
#define r_c1    s6
#define r_c2    s7
#define r_c3    k1
#define r_quad  k0
#define r_buf   s1
#define r_ra    s2

    .func CmdTri
CmdTri:
    addiu s3, rspq_dmem_buf_ptr, %lo(RSPQ_DMEM_BUFFER) - 32
    lw r_c0, 20(s3)
    lw r_c1, 24(s3)
    lw r_c2, 28(s3)
    ldv $v01.e0, 8,s3
    llv $v02.e0, 16,s3
    vmov $v02.e2, $v01.e0       # a triangle's fourth corner is its first
    vmov $v02.e3, $v01.e1
    li r_quad, 0
    j polygon
    .endfunc

    .func CmdQuad
CmdQuad:
    addiu s3, rspq_dmem_buf_ptr, %lo(RSPQ_DMEM_BUFFER) - 40
    lw r_c0, 24(s3)
    lw r_c1, 28(s3)
    lw r_c2, 32(s3)
    lw r_c3, 36(s3)
    ldv $v01.e0, 8,s3
    ldv $v02.e0, 16,s3
    li r_quad, 1
    .endfunc

    .func polygon
polygon:
    # sign extend the 11-bit coordinates: (v << 5) >> 5
    li t0, 32
    mtc2 t0, $v06.e0
    li t0, 0x0800
    mtc2 t0, $v06.e1
    vmudh $v29, $v01, $v06.e0
    vsar $v03, COP2_ACC_MD
    vmudm $v01, $v03, $v06.e1
    vmudh $v29, $v02, $v06.e0
    vsar $v04, COP2_ACC_MD
    vmudm $v02, $v04, $v06.e1

    # drop polygons that span more than 1023 x 511
    vge $v03, $v01, $v02
    vge $v04, $v03, $v03.e2
    vge $v05, $v03, $v03.e3
    vlt $v07, $v01, $v02
    vlt $v08, $v07, $v07.e2
    vlt $v09, $v07, $v07.e3
    mfc2 t0, $v04.e0
    mfc2 t1, $v08.e0
    subu t0, t1
    sltiu t0, 1024
    beqz t0, RSPQ_Loop
    mfc2 t0, $v05.e1
    mfc2 t1, $v09.e1
    subu t0, t1
    sltiu t0, 512
    beqz t0, RSPQ_Loop

    llv $v06.e0, 4,s3
    llv $v06.e2, 4,s3
    vaddc $v01, $v01, $v06
    vaddc $v02, $v02, $v06
    vaddc $v01, $v01, $v01
    vaddc $v02, $v02, $v02
    vaddc $v01, $v01, $v01
    vaddc $v02, $v02, $v02
    li t0, %lo(XY)
    sdv $v01.e0, 0,t0
    sdv $v02.e0, 8,t0
    li r_buf, %lo(OUTBUF)

    li a0, %lo(XY)
    li a1, %lo(XY) + 4
    li a2, %lo(XY) + 8
    jal area
    move fp, t0                 # area of (0,1,2)
    beqz fp, second
    move t3, r_c0
    move t4, r_c1
    move t5, r_c2
    jal emit

second:
    beqz r_quad, done
    li a0, %lo(XY) + 12
    li a1, %lo(XY) + 4
    li a2, %lo(XY) + 8
    jal area
    beqz t0, done
    move t3, r_c3
    move t4, r_c1
    move t5, r_c2
    bnez fp, 1f
    # only the second half has area: EmitRspQuad sends it as (1,3,2)
    li a0, %lo(XY) + 4
    li a1, %lo(XY) + 12
    li a2, %lo(XY) + 8
    jal area
    move t3, r_c1
    move t4, r_c3
    move t5, r_c2
1:  jal emit

done:
    li ra, %lo(RSPQ_Loop)
    j RDPQ_Triangle_Send_End
    .endfunc

###############################################################################
# Signed area (twice) of the corners at a0, a1, a2 into t0. Leaves the corners
# in $v01-$v03.
###############################################################################
    .func area
area:
    llv $v01.e0, 0,a0
    llv $v02.e0, 0,a1
    llv $v03.e0, 0,a2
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
# Sends the triangle of the corners in $v01-$v03 with the colours t3, t4, t5.
###############################################################################
    .func emit
emit:
    ori t3, 0xFF
    ori t4, 0xFF
    ori t5, 0xFF
    li t6, %lo(VTXS)
    slv $v01.e0, 0,t6
    slv $v02.e0, VTX_SIZE,t6
    slv $v03.e0, VTX_SIZE*2,t6
    li t0, 0x003F               # no clipping, inside every reject plane
    sh t0, 6(t6)
    sh t0, VTX_SIZE+6(t6)
    sh t0, VTX_SIZE*2+6(t6)
    sw t3, 8(t6)
    sw t4, VTX_SIZE+8(t6)
    sw t5, VTX_SIZE*2+8(t6)

    li a0, 0xCC00               # shaded triangle
    li a1, %lo(VTXS)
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
