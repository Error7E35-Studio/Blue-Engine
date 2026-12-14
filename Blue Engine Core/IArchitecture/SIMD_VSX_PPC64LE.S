// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Blue Engine PPC64LE VSX float32 kernels.
// ELFv2 ABI: r3=destination, r4=left, r5=right, r6=addend/count,
// r7=count for FMA. All numerical work, including the scalar tail, stays here.

    .abiversion 2
    .machine power7
    .text
    .p2align 4

    .globl BlueSIMD_VSX_AddFloat32
    .type BlueSIMD_VSX_AddFloat32, @function
BlueSIMD_VSX_AddFloat32:
    cmpdi   6, 4
    blt     .Lvsx_add_tail
.Lvsx_add_loop:
    lxvw4x  0, 0, 4
    lxvw4x  1, 0, 5
    xvaddsp 2, 0, 1
    stxvw4x 2, 0, 3
    addi    3, 3, 16
    addi    4, 4, 16
    addi    5, 5, 16
    addi    6, 6, -4
    cmpdi   6, 4
    bge     .Lvsx_add_loop
.Lvsx_add_tail:
    cmpdi   6, 0
    beqlr
.Lvsx_add_scalar:
    lfs     0, 0(4)
    lfs     1, 0(5)
    fadds   0, 0, 1
    stfs    0, 0(3)
    addi    3, 3, 4
    addi    4, 4, 4
    addi    5, 5, 4
    addic.  6, 6, -1
    bne     .Lvsx_add_scalar
    blr
    .size BlueSIMD_VSX_AddFloat32, .-BlueSIMD_VSX_AddFloat32

    .globl BlueSIMD_VSX_MultiplyFloat32
    .type BlueSIMD_VSX_MultiplyFloat32, @function
BlueSIMD_VSX_MultiplyFloat32:
    cmpdi   6, 4
    blt     .Lvsx_multiply_tail
.Lvsx_multiply_loop:
    lxvw4x  0, 0, 4
    lxvw4x  1, 0, 5
    xvmulsp 2, 0, 1
    stxvw4x 2, 0, 3
    addi    3, 3, 16
    addi    4, 4, 16
    addi    5, 5, 16
    addi    6, 6, -4
    cmpdi   6, 4
    bge     .Lvsx_multiply_loop
.Lvsx_multiply_tail:
    cmpdi   6, 0
    beqlr
.Lvsx_multiply_scalar:
    lfs     0, 0(4)
    lfs     1, 0(5)
    fmuls   0, 0, 1
    stfs    0, 0(3)
    addi    3, 3, 4
    addi    4, 4, 4
    addi    5, 5, 4
    addic.  6, 6, -1
    bne     .Lvsx_multiply_scalar
    blr
    .size BlueSIMD_VSX_MultiplyFloat32, .-BlueSIMD_VSX_MultiplyFloat32

    .globl BlueSIMD_VSX_FusedMultiplyAddFloat32
    .type BlueSIMD_VSX_FusedMultiplyAddFloat32, @function
BlueSIMD_VSX_FusedMultiplyAddFloat32:
    cmpdi   7, 4
    blt     .Lvsx_fma_tail
.Lvsx_fma_loop:
    lxvw4x  0, 0, 6
    lxvw4x  1, 0, 4
    lxvw4x  2, 0, 5
    xvmaddasp 0, 1, 2
    stxvw4x 0, 0, 3
    addi    3, 3, 16
    addi    4, 4, 16
    addi    5, 5, 16
    addi    6, 6, 16
    addi    7, 7, -4
    cmpdi   7, 4
    bge     .Lvsx_fma_loop
.Lvsx_fma_tail:
    cmpdi   7, 0
    beqlr
.Lvsx_fma_scalar:
    lfs     0, 0(6)
    lfs     1, 0(4)
    lfs     2, 0(5)
    fmadds  0, 1, 2, 0
    stfs    0, 0(3)
    addi    3, 3, 4
    addi    4, 4, 4
    addi    5, 5, 4
    addi    6, 6, 4
    addic.  7, 7, -1
    bne     .Lvsx_fma_scalar
    blr
    .size BlueSIMD_VSX_FusedMultiplyAddFloat32, .-BlueSIMD_VSX_FusedMultiplyAddFloat32

// Float64 / Double coordinate operations.
    .globl BlueSIMD_VSX_AddFloat64
    .type BlueSIMD_VSX_AddFloat64, @function
BlueSIMD_VSX_AddFloat64:
    cmpdi   6, 2
    blt     .Lvsx_add_tail_f64
.Lvsx_add_loop_f64:
    lxvd2x  0, 0, 4
    lxvd2x  1, 0, 5
    xvadddp 2, 0, 1
    stxvd2x 2, 0, 3
    addi    3, 3, 16
    addi    4, 4, 16
    addi    5, 5, 16
    addi    6, 6, -2
    cmpdi   6, 2
    bge     .Lvsx_add_loop_f64
.Lvsx_add_tail_f64:
    cmpdi   6, 0
    beqlr
.Lvsx_add_scalar_f64:
    lfd     0, 0(4)
    lfd     1, 0(5)
    fadd   0, 0, 1
    stfd    0, 0(3)
    addi    3, 3, 8
    addi    4, 4, 8
    addi    5, 5, 8
    addic.  6, 6, -1
    bne     .Lvsx_add_scalar_f64
    blr
    .size BlueSIMD_VSX_AddFloat64, .-BlueSIMD_VSX_AddFloat64
    .globl BlueSIMD_VSX_MultiplyFloat64
    .type BlueSIMD_VSX_MultiplyFloat64, @function
BlueSIMD_VSX_MultiplyFloat64:
    cmpdi   6, 2
    blt     .Lvsx_multiply_tail_f64
.Lvsx_multiply_loop_f64:
    lxvd2x  0, 0, 4
    lxvd2x  1, 0, 5
    xvmuldp 2, 0, 1
    stxvd2x 2, 0, 3
    addi    3, 3, 16
    addi    4, 4, 16
    addi    5, 5, 16
    addi    6, 6, -2
    cmpdi   6, 2
    bge     .Lvsx_multiply_loop_f64
.Lvsx_multiply_tail_f64:
    cmpdi   6, 0
    beqlr
.Lvsx_multiply_scalar_f64:
    lfd     0, 0(4)
    lfd     1, 0(5)
    fmul   0, 0, 1
    stfd    0, 0(3)
    addi    3, 3, 8
    addi    4, 4, 8
    addi    5, 5, 8
    addic.  6, 6, -1
    bne     .Lvsx_multiply_scalar_f64
    blr
    .size BlueSIMD_VSX_MultiplyFloat64, .-BlueSIMD_VSX_MultiplyFloat64
    .globl BlueSIMD_VSX_FusedMultiplyAddFloat64
    .type BlueSIMD_VSX_FusedMultiplyAddFloat64, @function
BlueSIMD_VSX_FusedMultiplyAddFloat64:
    cmpdi   7, 2
    blt     .Lvsx_fma_tail_f64
.Lvsx_fma_loop_f64:
    lxvd2x  0, 0, 6
    lxvd2x  1, 0, 4
    lxvd2x  2, 0, 5
    xvmaddadp 0, 1, 2
    stxvd2x 0, 0, 3
    addi    3, 3, 16
    addi    4, 4, 16
    addi    5, 5, 16
    addi    6, 6, 16
    addi    7, 7, -2
    cmpdi   7, 2
    bge     .Lvsx_fma_loop_f64
.Lvsx_fma_tail_f64:
    cmpdi   7, 0
    beqlr
.Lvsx_fma_scalar_f64:
    lfd     0, 0(6)
    lfd     1, 0(4)
    lfd     2, 0(5)
    fmadd  0, 1, 2, 0
    stfd    0, 0(3)
    addi    3, 3, 8
    addi    4, 4, 8
    addi    5, 5, 8
    addi    6, 6, 8
    addic.  7, 7, -1
    bne     .Lvsx_fma_scalar_f64
    blr
    .size BlueSIMD_VSX_FusedMultiplyAddFloat64, .-BlueSIMD_VSX_FusedMultiplyAddFloat64
    .globl BlueSIMD_VSX_ComposeAffine3x4Float64
    .type BlueSIMD_VSX_ComposeAffine3x4Float64, @function
BlueSIMD_VSX_ComposeAffine3x4Float64:
    .cfi_startproc
    cmpdi 6, 0
    beq .Lvsxd_compose_done
    stdu 1, -128(1)
    .cfi_def_cfa_offset 128
.Lvsxd_compose_matrix:
    mr 7, 4
    addi 9, 1, 32
    li 10, 3
.Lvsxd_compose_row:
    mr 8, 5
    li 11, 4
.Lvsxd_compose_column:
    xxlxor 0, 0, 0
    cmpdi 11, 1
    bne .Lvsxd_compose_no_translation
    lfd 0, 24(7)
.Lvsxd_compose_no_translation:
    lfd 1, 0(7)
    lfd 2, 0(8)
    fmul 1, 1, 2
    fadd 0, 0, 1
    lfd 1, 8(7)
    lfd 2, 32(8)
    fmul 1, 1, 2
    fadd 0, 0, 1
    lfd 1, 16(7)
    lfd 2, 64(8)
    fmul 1, 1, 2
    fadd 0, 0, 1
    stfd 0, 0(9)
    addi 8, 8, 8
    addi 9, 9, 8
    addic. 11, 11, -1
    bne .Lvsxd_compose_column
    addi 7, 7, 32
    addic. 10, 10, -1
    bne .Lvsxd_compose_row
    addi 7, 1, 32
    mr 8, 3
    li 9, 12
.Lvsxd_compose_copy:
    ld 0, 0(7)
    std 0, 0(8)
    addi 7, 7, 8
    addi 8, 8, 8
    addic. 9, 9, -1
    bne .Lvsxd_compose_copy
    addi 3, 3, 96
    addi 4, 4, 96
    addi 5, 5, 96
    addic. 6, 6, -1
    bne .Lvsxd_compose_matrix
    addi 1, 1, 128
    .cfi_def_cfa_offset 0
.Lvsxd_compose_done:
    blr
    .cfi_endproc
    .size BlueSIMD_VSX_ComposeAffine3x4Float64, .-BlueSIMD_VSX_ComposeAffine3x4Float64

    .globl BlueSIMD_VSX_TransformPoints3x4Float64
    .type BlueSIMD_VSX_TransformPoints3x4Float64, @function
BlueSIMD_VSX_TransformPoints3x4Float64:
    clrldi 4, 4, 32
    clrldi 7, 7, 32
    clrldi 8, 8, 32
    cmpdi 8, 0
    beqlr
.Lvsxd_points_point:
    lfd 5, 0(6)
    lfd 6, 8(6)
    lfd 7, 16(6)
    mr 9, 5
    mr 10, 3
    li 11, 3
.Lvsxd_points_row:
    lfd 0, 0(9)
    fmul 0, 0, 5
    lfd 1, 8(9)
    fmul 1, 1, 6
    fadd 0, 0, 1
    lfd 1, 16(9)
    fmul 1, 1, 7
    fadd 0, 0, 1
    lfd 1, 24(9)
    fadd 0, 0, 1
    stfd 0, 0(10)
    addi 9, 9, 32
    addi 10, 10, 8
    addic. 11, 11, -1
    bne .Lvsxd_points_row
    add 3, 3, 4
    add 6, 6, 7
    addic. 8, 8, -1
    bne .Lvsxd_points_point
    blr
    .size BlueSIMD_VSX_TransformPoints3x4Float64, .-BlueSIMD_VSX_TransformPoints3x4Float64
