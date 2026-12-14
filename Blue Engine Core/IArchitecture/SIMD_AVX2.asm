; Copyright (c) 2026 Error7E35 Studio
; See the repository LICENSE.txt for Blue Engine licensing terms.

; Blue Engine AVX2 float32 kernels / Blue Engine AVX2 单精度浮点汇编内核
; ABI: Microsoft x64. These leaf routines use only volatile registers.
; ABI：Microsoft x64。所有过程都是叶函数，只修改易失寄存器。
; Unaligned buffers are supported through vmovups/vmovss.
; 通过 vmovups/vmovss 支持非对齐缓冲区。

option casemap:none

.code

; destination[i] = left[i] + right[i]
; RCX = destination, RDX = left, R8 = right, R9 = count
BlueSIMD_AVX2_AddFloat32 PROC
    xor     r10, r10
    cmp     r9, 8
    jb      avx2_add_tail

avx2_add_vector_loop:
    vmovups ymm0, ymmword ptr [rdx+r10*4]
    vaddps  ymm0, ymm0, ymmword ptr [r8+r10*4]
    vmovups ymmword ptr [rcx+r10*4], ymm0
    add     r10, 8
    lea     r11, [r10+8]
    cmp     r11, r9
    jbe     avx2_add_vector_loop

avx2_add_tail:
    cmp     r10, r9
    jae     avx2_add_done
avx2_add_tail_loop:
    vmovss  xmm0, dword ptr [rdx+r10*4]
    vaddss  xmm0, xmm0, dword ptr [r8+r10*4]
    vmovss  dword ptr [rcx+r10*4], xmm0
    inc     r10
    cmp     r10, r9
    jb      avx2_add_tail_loop
avx2_add_done:
    vzeroupper
    ret
BlueSIMD_AVX2_AddFloat32 ENDP

; destination[i] = left[i] * right[i]
; RCX = destination, RDX = left, R8 = right, R9 = count
BlueSIMD_AVX2_MultiplyFloat32 PROC
    xor     r10, r10
    cmp     r9, 8
    jb      avx2_multiply_tail

avx2_multiply_vector_loop:
    vmovups ymm0, ymmword ptr [rdx+r10*4]
    vmulps  ymm0, ymm0, ymmword ptr [r8+r10*4]
    vmovups ymmword ptr [rcx+r10*4], ymm0
    add     r10, 8
    lea     r11, [r10+8]
    cmp     r11, r9
    jbe     avx2_multiply_vector_loop

avx2_multiply_tail:
    cmp     r10, r9
    jae     avx2_multiply_done
avx2_multiply_tail_loop:
    vmovss  xmm0, dword ptr [rdx+r10*4]
    vmulss  xmm0, xmm0, dword ptr [r8+r10*4]
    vmovss  dword ptr [rcx+r10*4], xmm0
    inc     r10
    cmp     r10, r9
    jb      avx2_multiply_tail_loop
avx2_multiply_done:
    vzeroupper
    ret
BlueSIMD_AVX2_MultiplyFloat32 ENDP

; destination[i] = left[i] * right[i] + addend[i]
; RCX = destination, RDX = left, R8 = right, R9 = addend
; count is the fifth Microsoft x64 argument at [RSP+40].
; count 是 Microsoft x64 ABI 的第五个参数，位于 [RSP+40]。
BlueSIMD_AVX2_FusedMultiplyAddFloat32 PROC
    mov     r11, qword ptr [rsp+40]
    xor     rax, rax
    cmp     r11, 8
    jb      avx2_fma_tail

avx2_fma_vector_loop:
    vmovups     ymm0, ymmword ptr [rdx+rax*4]
    vmovups     ymm1, ymmword ptr [r8+rax*4]
    vfmadd213ps ymm0, ymm1, ymmword ptr [r9+rax*4]
    vmovups     ymmword ptr [rcx+rax*4], ymm0
    add         rax, 8
    lea         r10, [rax+8]
    cmp         r10, r11
    jbe         avx2_fma_vector_loop

avx2_fma_tail:
    cmp     rax, r11
    jae     avx2_fma_done
avx2_fma_tail_loop:
    vmovss      xmm0, dword ptr [rdx+rax*4]
    vmovss      xmm1, dword ptr [r8+rax*4]
    vfmadd213ss xmm0, xmm1, dword ptr [r9+rax*4]
    vmovss      dword ptr [rcx+rax*4], xmm0
    inc         rax
    cmp         rax, r11
    jb          avx2_fma_tail_loop
avx2_fma_done:
    vzeroupper
    ret
BlueSIMD_AVX2_FusedMultiplyAddFloat32 ENDP


; Matrix kernels preserve scalar multiply/add ordering (no FMA contraction).
; Four columns of each affine row are computed together. All inputs for a
; matrix are consumed before any store, permitting exact in-place composition.
BlueSIMD_AVX2_ComposeAffine3x4 PROC
    test r9, r9
    jz math_compose_done
math_compose_loop:
    vmovss xmm0, dword ptr [rdx+12]
    vpslldq xmm0, xmm0, 12
    vbroadcastss xmm3, dword ptr [rdx+0]
    vmulps xmm3, xmm3, xmmword ptr [r8+0]
    vaddps xmm0, xmm0, xmm3
    vbroadcastss xmm3, dword ptr [rdx+4]
    vmulps xmm3, xmm3, xmmword ptr [r8+16]
    vaddps xmm0, xmm0, xmm3
    vbroadcastss xmm3, dword ptr [rdx+8]
    vmulps xmm3, xmm3, xmmword ptr [r8+32]
    vaddps xmm0, xmm0, xmm3
    vmovss xmm1, dword ptr [rdx+28]
    vpslldq xmm1, xmm1, 12
    vbroadcastss xmm3, dword ptr [rdx+16]
    vmulps xmm3, xmm3, xmmword ptr [r8+0]
    vaddps xmm1, xmm1, xmm3
    vbroadcastss xmm3, dword ptr [rdx+20]
    vmulps xmm3, xmm3, xmmword ptr [r8+16]
    vaddps xmm1, xmm1, xmm3
    vbroadcastss xmm3, dword ptr [rdx+24]
    vmulps xmm3, xmm3, xmmword ptr [r8+32]
    vaddps xmm1, xmm1, xmm3
    vmovss xmm2, dword ptr [rdx+44]
    vpslldq xmm2, xmm2, 12
    vbroadcastss xmm3, dword ptr [rdx+32]
    vmulps xmm3, xmm3, xmmword ptr [r8+0]
    vaddps xmm2, xmm2, xmm3
    vbroadcastss xmm3, dword ptr [rdx+36]
    vmulps xmm3, xmm3, xmmword ptr [r8+16]
    vaddps xmm2, xmm2, xmm3
    vbroadcastss xmm3, dword ptr [rdx+40]
    vmulps xmm3, xmm3, xmmword ptr [r8+32]
    vaddps xmm2, xmm2, xmm3
    vmovups xmmword ptr [rcx+0], xmm0
    vmovups xmmword ptr [rcx+16], xmm1
    vmovups xmmword ptr [rcx+32], xmm2
    add rcx, 48
    add rdx, 48
    add r8, 48
    dec r9
    jnz math_compose_loop
math_compose_done:
    vzeroupper
    ret
BlueSIMD_AVX2_ComposeAffine3x4 ENDP

; Six Microsoft x64 arguments: out, output byte stride, matrix, points,
; input byte stride [rsp+40], count [rsp+48]. Never read a fourth point float.
BlueSIMD_AVX2_TransformPoints3x4 PROC
    mov r11d, dword ptr [rsp+48]
    test r11d, r11d
    jz math_transform_done
    mov r10d, dword ptr [rsp+40]
    mov edx, edx
    ; Transpose the three affine rows once. Each lane then computes one
    ; output coordinate, without horizontal reductions for every point.
    vmovups xmm0, xmmword ptr [r8]
    vmovups xmm1, xmmword ptr [r8+16]
    vmovups xmm2, xmmword ptr [r8+32]
    vxorps xmm3, xmm3, xmm3
    vunpcklps xmm4, xmm0, xmm1
    vunpckhps xmm5, xmm0, xmm1
    vunpcklps xmm0, xmm2, xmm3
    vunpckhps xmm1, xmm2, xmm3
    vmovlhps xmm2, xmm4, xmm0
    vmovhlps xmm3, xmm0, xmm4
    vmovlhps xmm0, xmm5, xmm1
    vmovhlps xmm1, xmm1, xmm5
math_transform_loop:
    vbroadcastss xmm4, dword ptr [r9]
    vmulps xmm4, xmm4, xmm2
    vbroadcastss xmm5, dword ptr [r9+4]
    vmulps xmm5, xmm5, xmm3
    vaddps xmm4, xmm4, xmm5
    vbroadcastss xmm5, dword ptr [r9+8]
    vmulps xmm5, xmm5, xmm0
    vaddps xmm4, xmm4, xmm5
    vaddps xmm4, xmm4, xmm1
    vmovq qword ptr [rcx], xmm4
    vextractps dword ptr [rcx+8], xmm4, 2
    add rcx, rdx
    add r9, r10
    dec r11d
    jnz math_transform_loop
math_transform_done:
    vzeroupper
    ret
BlueSIMD_AVX2_TransformPoints3x4 ENDP

; Float64 / Double coordinate operations.
BlueSIMD_AVX2_AddFloat64 PROC
    xor     r10, r10
    cmp     r9, 4
    jb      avx2_add_tail_f64

avx2_add_vector_loop_f64:
    vmovupd ymm0, ymmword ptr [rdx+r10*8]
    vaddpd  ymm0, ymm0, ymmword ptr [r8+r10*8]
    vmovupd ymmword ptr [rcx+r10*8], ymm0
    add     r10, 4
    lea     r11, [r10+4]
    cmp     r11, r9
    jbe     avx2_add_vector_loop_f64

avx2_add_tail_f64:
    cmp     r10, r9
    jae     avx2_add_done_f64
avx2_add_tail_loop_f64:
    vmovsd  xmm0, qword ptr [rdx+r10*8]
    vaddsd  xmm0, xmm0, qword ptr [r8+r10*8]
    vmovsd  qword ptr [rcx+r10*8], xmm0
    inc     r10
    cmp     r10, r9
    jb      avx2_add_tail_loop_f64
avx2_add_done_f64:
    vzeroupper
    ret
BlueSIMD_AVX2_AddFloat64 ENDP

BlueSIMD_AVX2_MultiplyFloat64 PROC
    xor     r10, r10
    cmp     r9, 4
    jb      avx2_multiply_tail_f64

avx2_multiply_vector_loop_f64:
    vmovupd ymm0, ymmword ptr [rdx+r10*8]
    vmulpd  ymm0, ymm0, ymmword ptr [r8+r10*8]
    vmovupd ymmword ptr [rcx+r10*8], ymm0
    add     r10, 4
    lea     r11, [r10+4]
    cmp     r11, r9
    jbe     avx2_multiply_vector_loop_f64

avx2_multiply_tail_f64:
    cmp     r10, r9
    jae     avx2_multiply_done_f64
avx2_multiply_tail_loop_f64:
    vmovsd  xmm0, qword ptr [rdx+r10*8]
    vmulsd  xmm0, xmm0, qword ptr [r8+r10*8]
    vmovsd  qword ptr [rcx+r10*8], xmm0
    inc     r10
    cmp     r10, r9
    jb      avx2_multiply_tail_loop_f64
avx2_multiply_done_f64:
    vzeroupper
    ret
BlueSIMD_AVX2_MultiplyFloat64 ENDP

BlueSIMD_AVX2_FusedMultiplyAddFloat64 PROC
    mov     r11, qword ptr [rsp+40]
    xor     rax, rax
    cmp     r11, 4
    jb      avx2_fma_tail_f64

avx2_fma_vector_loop_f64:
    vmovupd     ymm0, ymmword ptr [rdx+rax*8]
    vmovupd     ymm1, ymmword ptr [r8+rax*8]
    vfmadd213pd ymm0, ymm1, ymmword ptr [r9+rax*8]
    vmovupd     ymmword ptr [rcx+rax*8], ymm0
    add         rax, 4
    lea         r10, [rax+4]
    cmp         r10, r11
    jbe         avx2_fma_vector_loop_f64

avx2_fma_tail_f64:
    cmp     rax, r11
    jae     avx2_fma_done_f64
avx2_fma_tail_loop_f64:
    vmovsd      xmm0, qword ptr [rdx+rax*8]
    vmovsd      xmm1, qword ptr [r8+rax*8]
    vfmadd213sd xmm0, xmm1, qword ptr [r9+rax*8]
    vmovsd      qword ptr [rcx+rax*8], xmm0
    inc         rax
    cmp         rax, r11
    jb          avx2_fma_tail_loop_f64
avx2_fma_done_f64:
    vzeroupper
    ret
BlueSIMD_AVX2_FusedMultiplyAddFloat64 ENDP

; Binary64 affine kernels; preserve scalar mul/add ordering and exact alias.
BlueSIMD_AVX2_ComposeAffine3x4Float64 PROC
    test r9, r9
    jz d2_compose_done
d2_compose_loop:
    vxorpd ymm0, ymm0, ymm0
    vmovsd xmm3, qword ptr [rdx+24]
    vpslldq xmm3, xmm3, 8
    vinsertf128 ymm0, ymm0, xmm3, 1
    vbroadcastsd ymm3, qword ptr [rdx+0]
    vmulpd ymm3, ymm3, ymmword ptr [r8+0]
    vaddpd ymm0, ymm0, ymm3
    vbroadcastsd ymm3, qword ptr [rdx+8]
    vmulpd ymm3, ymm3, ymmword ptr [r8+32]
    vaddpd ymm0, ymm0, ymm3
    vbroadcastsd ymm3, qword ptr [rdx+16]
    vmulpd ymm3, ymm3, ymmword ptr [r8+64]
    vaddpd ymm0, ymm0, ymm3
    vxorpd ymm1, ymm1, ymm1
    vmovsd xmm3, qword ptr [rdx+56]
    vpslldq xmm3, xmm3, 8
    vinsertf128 ymm1, ymm1, xmm3, 1
    vbroadcastsd ymm3, qword ptr [rdx+32]
    vmulpd ymm3, ymm3, ymmword ptr [r8+0]
    vaddpd ymm1, ymm1, ymm3
    vbroadcastsd ymm3, qword ptr [rdx+40]
    vmulpd ymm3, ymm3, ymmword ptr [r8+32]
    vaddpd ymm1, ymm1, ymm3
    vbroadcastsd ymm3, qword ptr [rdx+48]
    vmulpd ymm3, ymm3, ymmword ptr [r8+64]
    vaddpd ymm1, ymm1, ymm3
    vxorpd ymm2, ymm2, ymm2
    vmovsd xmm3, qword ptr [rdx+88]
    vpslldq xmm3, xmm3, 8
    vinsertf128 ymm2, ymm2, xmm3, 1
    vbroadcastsd ymm3, qword ptr [rdx+64]
    vmulpd ymm3, ymm3, ymmword ptr [r8+0]
    vaddpd ymm2, ymm2, ymm3
    vbroadcastsd ymm3, qword ptr [rdx+72]
    vmulpd ymm3, ymm3, ymmword ptr [r8+32]
    vaddpd ymm2, ymm2, ymm3
    vbroadcastsd ymm3, qword ptr [rdx+80]
    vmulpd ymm3, ymm3, ymmword ptr [r8+64]
    vaddpd ymm2, ymm2, ymm3
    vmovupd ymmword ptr [rcx+0], ymm0
    vmovupd ymmword ptr [rcx+32], ymm1
    vmovupd ymmword ptr [rcx+64], ymm2
    add rcx, 96
    add rdx, 96
    add r8, 96
    dec r9
    jnz d2_compose_loop
d2_compose_done:
    vzeroupper
    ret
BlueSIMD_AVX2_ComposeAffine3x4Float64 ENDP

BlueSIMD_AVX2_TransformPoints3x4Float64 PROC
    mov r11d, dword ptr [rsp+48]
    test r11d, r11d
    jz d2_points_done
    mov r10d, dword ptr [rsp+40]
    mov edx, edx
    vmovupd ymm0, ymmword ptr [r8]
    vmovupd ymm1, ymmword ptr [r8+32]
    vmovupd ymm2, ymmword ptr [r8+64]
    vmovapd ymm3, ymm2
    vunpcklpd ymm4, ymm0, ymm1
    vunpckhpd ymm5, ymm0, ymm1
    vunpcklpd ymm0, ymm2, ymm3
    vunpckhpd ymm1, ymm2, ymm3
    vperm2f128 ymm2, ymm4, ymm0, 20h
    vperm2f128 ymm3, ymm5, ymm1, 20h
    vperm2f128 ymm0, ymm4, ymm0, 31h
    vperm2f128 ymm1, ymm5, ymm1, 31h
d2_points_loop:
    vbroadcastsd ymm4, qword ptr [r9]
    vmulpd ymm4, ymm4, ymm2
    vbroadcastsd ymm5, qword ptr [r9+8]
    vmulpd ymm5, ymm5, ymm3
    vaddpd ymm4, ymm4, ymm5
    vbroadcastsd ymm5, qword ptr [r9+16]
    vmulpd ymm5, ymm5, ymm0
    vaddpd ymm4, ymm4, ymm5
    vaddpd ymm4, ymm4, ymm1
    vmovupd xmmword ptr [rcx], xmm4
    vextractf128 xmm5, ymm4, 1
    vmovsd qword ptr [rcx+16], xmm5
    add rcx, rdx
    add r9, r10
    dec r11d
    jnz d2_points_loop
d2_points_done:
    vzeroupper
    ret
BlueSIMD_AVX2_TransformPoints3x4Float64 ENDP

END
