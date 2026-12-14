// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Blue Engine RV64 RISC-V Vector float32 kernels.
// The standard ELF psABI passes pointers/count through a0..a4 and treats all
// vector registers as caller-saved. VLA loops consume every tail in RVV too;
// there is deliberately no C++ numeric loop behind these entry points.

    .option push
    .option arch, +v
    .text
    .p2align 2

    .globl BlueSIMD_RVV_Float32LaneCount
    .type BlueSIMD_RVV_Float32LaneCount, @function
BlueSIMD_RVV_Float32LaneCount:
    vsetvli a0, zero, e32, m1, ta, ma
    ret
    .size BlueSIMD_RVV_Float32LaneCount, .-BlueSIMD_RVV_Float32LaneCount

    .globl BlueSIMD_RVV_AddFloat32
    .type BlueSIMD_RVV_AddFloat32, @function
BlueSIMD_RVV_AddFloat32:
    beqz    a3, .Lrvv_add_done
.Lrvv_add_loop:
    vsetvli t0, a3, e32, m1, ta, ma
    vle32.v v0, (a1)
    vle32.v v1, (a2)
    vfadd.vv v2, v0, v1
    vse32.v v2, (a0)
    slli    t1, t0, 2
    add     a0, a0, t1
    add     a1, a1, t1
    add     a2, a2, t1
    sub     a3, a3, t0
    bnez    a3, .Lrvv_add_loop
.Lrvv_add_done:
    ret
    .size BlueSIMD_RVV_AddFloat32, .-BlueSIMD_RVV_AddFloat32

    .globl BlueSIMD_RVV_MultiplyFloat32
    .type BlueSIMD_RVV_MultiplyFloat32, @function
BlueSIMD_RVV_MultiplyFloat32:
    beqz    a3, .Lrvv_multiply_done
.Lrvv_multiply_loop:
    vsetvli t0, a3, e32, m1, ta, ma
    vle32.v v0, (a1)
    vle32.v v1, (a2)
    vfmul.vv v2, v0, v1
    vse32.v v2, (a0)
    slli    t1, t0, 2
    add     a0, a0, t1
    add     a1, a1, t1
    add     a2, a2, t1
    sub     a3, a3, t0
    bnez    a3, .Lrvv_multiply_loop
.Lrvv_multiply_done:
    ret
    .size BlueSIMD_RVV_MultiplyFloat32, .-BlueSIMD_RVV_MultiplyFloat32

    .globl BlueSIMD_RVV_FusedMultiplyAddFloat32
    .type BlueSIMD_RVV_FusedMultiplyAddFloat32, @function
BlueSIMD_RVV_FusedMultiplyAddFloat32:
    beqz    a4, .Lrvv_fma_done
.Lrvv_fma_loop:
    vsetvli t0, a4, e32, m1, ta, ma
    vle32.v v0, (a3)
    vle32.v v1, (a1)
    vle32.v v2, (a2)
    vfmacc.vv v0, v1, v2
    vse32.v v0, (a0)
    slli    t1, t0, 2
    add     a0, a0, t1
    add     a1, a1, t1
    add     a2, a2, t1
    add     a3, a3, t1
    sub     a4, a4, t0
    bnez    a4, .Lrvv_fma_loop
.Lrvv_fma_done:
    ret
    .size BlueSIMD_RVV_FusedMultiplyAddFloat32, .-BlueSIMD_RVV_FusedMultiplyAddFloat32


// Float64 / Double coordinate operations.
    .globl BlueSIMD_RVV_AddFloat64
    .type BlueSIMD_RVV_AddFloat64, @function
BlueSIMD_RVV_AddFloat64:
    beqz    a3, .Lrvv_add_done_f64
.Lrvv_add_loop_f64:
    vsetvli t0, a3, e64, m1, ta, ma
    vle64.v v0, (a1)
    vle64.v v1, (a2)
    vfadd.vv v2, v0, v1
    vse64.v v2, (a0)
    slli    t1, t0, 3
    add     a0, a0, t1
    add     a1, a1, t1
    add     a2, a2, t1
    sub     a3, a3, t0
    bnez    a3, .Lrvv_add_loop_f64
.Lrvv_add_done_f64:
    ret
    .size BlueSIMD_RVV_AddFloat64, .-BlueSIMD_RVV_AddFloat64
    .globl BlueSIMD_RVV_MultiplyFloat64
    .type BlueSIMD_RVV_MultiplyFloat64, @function
BlueSIMD_RVV_MultiplyFloat64:
    beqz    a3, .Lrvv_multiply_done_f64
.Lrvv_multiply_loop_f64:
    vsetvli t0, a3, e64, m1, ta, ma
    vle64.v v0, (a1)
    vle64.v v1, (a2)
    vfmul.vv v2, v0, v1
    vse64.v v2, (a0)
    slli    t1, t0, 3
    add     a0, a0, t1
    add     a1, a1, t1
    add     a2, a2, t1
    sub     a3, a3, t0
    bnez    a3, .Lrvv_multiply_loop_f64
.Lrvv_multiply_done_f64:
    ret
    .size BlueSIMD_RVV_MultiplyFloat64, .-BlueSIMD_RVV_MultiplyFloat64
    .globl BlueSIMD_RVV_FusedMultiplyAddFloat64
    .type BlueSIMD_RVV_FusedMultiplyAddFloat64, @function
BlueSIMD_RVV_FusedMultiplyAddFloat64:
    beqz    a4, .Lrvv_fma_done_f64
.Lrvv_fma_loop_f64:
    vsetvli t0, a4, e64, m1, ta, ma
    vle64.v v0, (a3)
    vle64.v v1, (a1)
    vle64.v v2, (a2)
    vfmacc.vv v0, v1, v2
    vse64.v v0, (a0)
    slli    t1, t0, 3
    add     a0, a0, t1
    add     a1, a1, t1
    add     a2, a2, t1
    add     a3, a3, t1
    sub     a4, a4, t0
    bnez    a4, .Lrvv_fma_loop_f64
.Lrvv_fma_done_f64:
    ret
    .size BlueSIMD_RVV_FusedMultiplyAddFloat64, .-BlueSIMD_RVV_FusedMultiplyAddFloat64
    .globl BlueSIMD_RVV_Float64LaneCount
    .type BlueSIMD_RVV_Float64LaneCount, @function
BlueSIMD_RVV_Float64LaneCount:
    vsetvli a0, zero, e64, m1, ta, ma
    ret
    .size BlueSIMD_RVV_Float64LaneCount, .-BlueSIMD_RVV_Float64LaneCount

    .globl BlueSIMD_RVV_ComposeAffine3x4Float64
    .type BlueSIMD_RVV_ComposeAffine3x4Float64, @function
BlueSIMD_RVV_ComposeAffine3x4Float64:
    .cfi_startproc
    beqz a3, .Lrvvd_compose_done
    addi sp, sp, -96
    .cfi_def_cfa_offset 96
.Lrvvd_compose_matrix:
    mv t1, a1
    mv t2, sp
    li a5, 3
.Lrvvd_compose_row:
    fld ft0, 0(t1)
    fld ft1, 8(t1)
    fld ft2, 16(t1)
    fld ft3, 24(t1)
    fmv.d.x ft4, zero
    li t3, 0
    li t4, 4
    mv t5, a2
.Lrvvd_compose_columns:
    vsetvli t0, t4, e64, m1, ta, ma
    vid.v v2
    vadd.vx v2, v2, t3
    vmseq.vi v0, v2, 3
    vfmv.v.f v3, ft4
    vfmerge.vfm v3, v3, ft3, v0
    vle64.v v4, (t5)
    vfmul.vf v4, v4, ft0
    vfadd.vv v3, v3, v4
    addi t6, t5, 32
    vle64.v v4, (t6)
    vfmul.vf v4, v4, ft1
    vfadd.vv v3, v3, v4
    addi t6, t5, 64
    vle64.v v4, (t6)
    vfmul.vf v4, v4, ft2
    vfadd.vv v3, v3, v4
    vse64.v v3, (t2)
    slli a4, t0, 3
    add t2, t2, a4
    add t5, t5, a4
    add t3, t3, t0
    sub t4, t4, t0
    bnez t4, .Lrvvd_compose_columns
    addi t1, t1, 32
    addi a5, a5, -1
    bnez a5, .Lrvvd_compose_row
    mv t1, sp
    mv t2, a0
    li a4, 12
.Lrvvd_compose_copy:
    ld a5, 0(t1)
    sd a5, 0(t2)
    addi t1, t1, 8
    addi t2, t2, 8
    addi a4, a4, -1
    bnez a4, .Lrvvd_compose_copy
    addi a0, a0, 96
    addi a1, a1, 96
    addi a2, a2, 96
    addi a3, a3, -1
    bnez a3, .Lrvvd_compose_matrix
    addi sp, sp, 96
    .cfi_def_cfa_offset 0
.Lrvvd_compose_done:
    ret
    .cfi_endproc
    .size BlueSIMD_RVV_ComposeAffine3x4Float64, .-BlueSIMD_RVV_ComposeAffine3x4Float64

    .globl BlueSIMD_RVV_TransformPoints3x4Float64
    .type BlueSIMD_RVV_TransformPoints3x4Float64, @function
BlueSIMD_RVV_TransformPoints3x4Float64:
    slli a1, a1, 32
    srli a1, a1, 32
    slli a4, a4, 32
    srli a4, a4, 32
    slli a5, a5, 32
    srli a5, a5, 32
    beqz a5, .Lrvvd_points_done
.Lrvvd_points_point:
    fld ft0, 0(a3)
    fld ft1, 8(a3)
    fld ft2, 16(a3)
    mv t1, a2
    mv t2, a0
    li t3, 3
    li t4, 32
.Lrvvd_points_rows:
    vsetvli t0, t3, e64, m1, ta, ma
    vlse64.v v2, (t1), t4
    vfmul.vf v2, v2, ft0
    addi t5, t1, 8
    vlse64.v v3, (t5), t4
    vfmul.vf v3, v3, ft1
    vfadd.vv v2, v2, v3
    addi t5, t1, 16
    vlse64.v v3, (t5), t4
    vfmul.vf v3, v3, ft2
    vfadd.vv v2, v2, v3
    addi t5, t1, 24
    vlse64.v v3, (t5), t4
    vfadd.vv v2, v2, v3
    vse64.v v2, (t2)
    slli t5, t0, 3
    add t2, t2, t5
    slli t5, t0, 5
    add t1, t1, t5
    sub t3, t3, t0
    bnez t3, .Lrvvd_points_rows
    add a0, a0, a1
    add a3, a3, a4
    addi a5, a5, -1
    bnez a5, .Lrvvd_points_point
.Lrvvd_points_done:
    ret
    .size BlueSIMD_RVV_TransformPoints3x4Float64, .-BlueSIMD_RVV_TransformPoints3x4Float64

    .option pop

