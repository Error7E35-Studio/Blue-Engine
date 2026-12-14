// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// Blue Engine AArch64 Advanced SIMD kernels.
// AAPCS64 arguments arrive in x0..x4. v0..v7 are caller-saved, so these leaf
// functions require no stack frame and support exact destination/input aliasing.

#if defined(__APPLE__)
#define BLUE_C_SYMBOL(name) _##name
#else
#define BLUE_C_SYMBOL(name) name
#endif

    .text

// Architecture primitives. Detection and dispatch stay in C++; the actual
// Apple AArch64 operations are kept in this assembly translation unit.
    .p2align 2
    .globl BLUE_C_SYMBOL(BlueARM64_MemoryBarrier)
BLUE_C_SYMBOL(BlueARM64_MemoryBarrier):
    dmb     ish
    ret

    .p2align 2
    .globl BLUE_C_SYMBOL(BlueARM64_YieldProcessor)
BLUE_C_SYMBOL(BlueARM64_YieldProcessor):
    yield
    ret

    .p2align 2
    .globl BLUE_C_SYMBOL(BlueARM64_PrefetchRead)
BLUE_C_SYMBOL(BlueARM64_PrefetchRead):
    cbz     x0, 1f
    prfm    pldl1keep, [x0]
1:
    ret

    .p2align 2
    .globl BLUE_C_SYMBOL(BlueSIMD_NEON_AddFloat32)
BLUE_C_SYMBOL(BlueSIMD_NEON_AddFloat32):
    cbz     x3, 3f
    cmp     x3, #4
    b.lo    2f
1:
    ld1     {v0.4s}, [x1], #16
    ld1     {v1.4s}, [x2], #16
    fadd    v0.4s, v0.4s, v1.4s
    st1     {v0.4s}, [x0], #16
    sub     x3, x3, #4
    cmp     x3, #4
    b.hs    1b
2:
    cbz     x3, 3f
    ldr     s0, [x1], #4
    ldr     s1, [x2], #4
    fadd    s0, s0, s1
    str     s0, [x0], #4
    subs    x3, x3, #1
    b.ne    2b
3:
    ret

    .p2align 2
    .globl BLUE_C_SYMBOL(BlueSIMD_NEON_MultiplyFloat32)
BLUE_C_SYMBOL(BlueSIMD_NEON_MultiplyFloat32):
    cbz     x3, 3f
    cmp     x3, #4
    b.lo    2f
1:
    ld1     {v0.4s}, [x1], #16
    ld1     {v1.4s}, [x2], #16
    fmul    v0.4s, v0.4s, v1.4s
    st1     {v0.4s}, [x0], #16
    sub     x3, x3, #4
    cmp     x3, #4
    b.hs    1b
2:
    cbz     x3, 3f
    ldr     s0, [x1], #4
    ldr     s1, [x2], #4
    fmul    s0, s0, s1
    str     s0, [x0], #4
    subs    x3, x3, #1
    b.ne    2b
3:
    ret

    .p2align 2
    .globl BLUE_C_SYMBOL(BlueSIMD_NEON_FusedMultiplyAddFloat32)
BLUE_C_SYMBOL(BlueSIMD_NEON_FusedMultiplyAddFloat32):
    cbz     x4, 3f
    cmp     x4, #4
    b.lo    2f
1:
    ld1     {v0.4s}, [x3], #16
    ld1     {v1.4s}, [x1], #16
    ld1     {v2.4s}, [x2], #16
    fmla    v0.4s, v1.4s, v2.4s
    st1     {v0.4s}, [x0], #16
    sub     x4, x4, #4
    cmp     x4, #4
    b.hs    1b
2:
    cbz     x4, 3f
    ldr     s3, [x3], #4
    ldr     s1, [x1], #4
    ldr     s2, [x2], #4
    fmadd   s0, s1, s2, s3
    str     s0, [x0], #4
    subs    x4, x4, #1
    b.ne    2b
3:
    ret

#if defined(__APPLE__)
    .subsections_via_symbols
#endif

// Float64 / Double coordinate operations.
    .p2align 2
    .globl BLUE_C_SYMBOL(BlueSIMD_NEON_AddFloat64)
BLUE_C_SYMBOL(BlueSIMD_NEON_AddFloat64):
    cbz     x3, 3f
    cmp     x3, #2
    b.lo    2f
1:
    ld1     {v0.2d}, [x1], #16
    ld1     {v1.2d}, [x2], #16
    fadd    v0.2d, v0.2d, v1.2d
    st1     {v0.2d}, [x0], #16
    sub     x3, x3, #2
    cmp     x3, #2
    b.hs    1b
2:
    cbz     x3, 3f
    ldr     d0, [x1], #8
    ldr     d1, [x2], #8
    fadd    d0, d0, d1
    str     d0, [x0], #8
    subs    x3, x3, #1
    b.ne    2b
3:
    ret


    .p2align 2
    .globl BLUE_C_SYMBOL(BlueSIMD_NEON_MultiplyFloat64)
BLUE_C_SYMBOL(BlueSIMD_NEON_MultiplyFloat64):
    cbz     x3, 3f
    cmp     x3, #2
    b.lo    2f
1:
    ld1     {v0.2d}, [x1], #16
    ld1     {v1.2d}, [x2], #16
    fmul    v0.2d, v0.2d, v1.2d
    st1     {v0.2d}, [x0], #16
    sub     x3, x3, #2
    cmp     x3, #2
    b.hs    1b
2:
    cbz     x3, 3f
    ldr     d0, [x1], #8
    ldr     d1, [x2], #8
    fmul    d0, d0, d1
    str     d0, [x0], #8
    subs    x3, x3, #1
    b.ne    2b
3:
    ret


    .p2align 2
    .globl BLUE_C_SYMBOL(BlueSIMD_NEON_FusedMultiplyAddFloat64)
BLUE_C_SYMBOL(BlueSIMD_NEON_FusedMultiplyAddFloat64):
    cbz     x4, 3f
    cmp     x4, #2
    b.lo    2f
1:
    ld1     {v0.2d}, [x3], #16
    ld1     {v1.2d}, [x1], #16
    ld1     {v2.2d}, [x2], #16
    fmla    v0.2d, v1.2d, v2.2d
    st1     {v0.2d}, [x0], #16
    sub     x4, x4, #2
    cmp     x4, #2
    b.hs    1b
2:
    cbz     x4, 3f
    ldr     d3, [x3], #8
    ldr     d1, [x1], #8
    ldr     d2, [x2], #8
    fmadd   d0, d1, d2, d3
    str     d0, [x0], #8
    subs    x4, x4, #1
    b.ne    2b
3:
    ret

#if defined(__APPLE__)
    .subsections_via_symbols
#endif

    .p2align 2
    .globl BLUE_C_SYMBOL(BlueSIMD_NEON_ComposeAffine3x4Float64)
BLUE_C_SYMBOL(BlueSIMD_NEON_ComposeAffine3x4Float64):
    .cfi_startproc
    cbz x3, 9f
    sub sp, sp, #96
    .cfi_def_cfa_offset 96
1:
    mov x4, x1
    mov x5, sp
    mov w6, #3
2:
    movi v2.2d, #0
    movi v3.2d, #0
    ldr d4, [x4, #24]
    ins v3.d[1], v4.d[0]
    ldr d4, [x4, #0]
    dup v4.2d, v4.d[0]
    ldr q0, [x2, #0]
    ldr q1, [x2, #16]
    fmul v0.2d, v0.2d, v4.2d
    fmul v1.2d, v1.2d, v4.2d
    fadd v2.2d, v2.2d, v0.2d
    fadd v3.2d, v3.2d, v1.2d
    ldr d4, [x4, #8]
    dup v4.2d, v4.d[0]
    ldr q0, [x2, #32]
    ldr q1, [x2, #48]
    fmul v0.2d, v0.2d, v4.2d
    fmul v1.2d, v1.2d, v4.2d
    fadd v2.2d, v2.2d, v0.2d
    fadd v3.2d, v3.2d, v1.2d
    ldr d4, [x4, #16]
    dup v4.2d, v4.d[0]
    ldr q0, [x2, #64]
    ldr q1, [x2, #80]
    fmul v0.2d, v0.2d, v4.2d
    fmul v1.2d, v1.2d, v4.2d
    fadd v2.2d, v2.2d, v0.2d
    fadd v3.2d, v3.2d, v1.2d
    stp q2, q3, [x5], #32
    add x4, x4, #32
    subs w6, w6, #1
    b.ne 2b
    ldp q0, q1, [sp]
    stp q0, q1, [x0]
    ldp q2, q3, [sp, #32]
    stp q2, q3, [x0, #32]
    ldp q4, q5, [sp, #64]
    stp q4, q5, [x0, #64]
    add x0, x0, #96
    add x1, x1, #96
    add x2, x2, #96
    subs x3, x3, #1
    b.ne 1b
    add sp, sp, #96
    .cfi_def_cfa_offset 0
9:
    ret
    .cfi_endproc

    .p2align 2
    .globl BLUE_C_SYMBOL(BlueSIMD_NEON_TransformPoints3x4Float64)
BLUE_C_SYMBOL(BlueSIMD_NEON_TransformPoints3x4Float64):
    cbz w5, 9f
    uxtw x1, w1
    uxtw x4, w4
1:
    ldp d5, d6, [x3]
    ldr d7, [x3, #16]
    mov x6, x2
    mov x7, x0
    mov w8, #3
2:
    ldp d0, d1, [x6]
    fmul d0, d0, d5
    fmul d1, d1, d6
    fadd d0, d0, d1
    ldr d1, [x6, #16]
    fmul d1, d1, d7
    fadd d0, d0, d1
    ldr d1, [x6, #24]
    fadd d0, d0, d1
    str d0, [x7], #8
    add x6, x6, #32
    subs w8, w8, #1
    b.ne 2b
    add x0, x0, x1
    add x3, x3, x4
    subs w5, w5, #1
    b.ne 1b
9:
    ret
