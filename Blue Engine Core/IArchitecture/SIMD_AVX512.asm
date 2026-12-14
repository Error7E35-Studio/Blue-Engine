; Copyright (c) 2026 Error7E35 Studio
; See the repository LICENSE.txt for Blue Engine licensing terms.

; Blue Engine AVX-512 float32 kernels / Blue Engine AVX-512 单精度浮点内核
; ABI: Microsoft x64. All routines are leaf functions and modify only volatile GPR/vector registers.
; ABI：Microsoft x64。所有例程均为叶函数，只修改易失通用寄存器和向量寄存器。
; Buffers may be unaligned because vmovups/vmovss are used. Callers validate non-null pointers.
; 使用 vmovups/vmovss，因此缓冲区无需对齐；非空指针由调用方验证。

option casemap:none

.code

; =============================================================================
; AVX-512 float32 addition / AVX-512 单精度浮点加法
; destination[i] = left[i] + right[i]
; RCX = destination, RDX = left, R8 = right, R9 = count
; Each vector iteration processes 16 floats; the scalar tail handles count % 16.
; 每轮向量循环处理 16 个 float；标量尾循环处理 count % 16 个剩余元素。
; In-place use is safe when destination exactly aliases left or right; partial overlap is not guaranteed.
; destination 与 left 或 right 完全重合时可原地运算；不保证部分重叠的正确性。
; =============================================================================
BlueSIMD_AVX512_AddFloat32 PROC
    xor     r10, r10                    ; r10 = current element index / 当前元素索引
    cmp     r9, 16
    jb      add_tail                    ; Fewer than one ZMM vector / 不足一个 ZMM 向量

add_vector_loop:
    vmovups zmm0, zmmword ptr [rdx+r10*4]
    vaddps  zmm0, zmm0, zmmword ptr [r8+r10*4]
    vmovups zmmword ptr [rcx+r10*4], zmm0
    add     r10, 16
    lea     r11, [r10+16]               ; Test whether another full vector remains / 检查是否还剩完整向量
    cmp     r11, r9
    jbe     add_vector_loop

add_tail:
    cmp     r10, r9
    jae     add_done
add_tail_loop:
    vmovss  xmm0, dword ptr [rdx+r10*4]
    vaddss  xmm0, xmm0, dword ptr [r8+r10*4]
    vmovss  dword ptr [rcx+r10*4], xmm0
    inc     r10
    cmp     r10, r9
    jb      add_tail_loop
add_done:
    vzeroupper                          ; Avoid AVX-to-SSE transition penalties / 避免返回旧 SSE 代码时的状态转换开销
    ret
BlueSIMD_AVX512_AddFloat32 ENDP

; =============================================================================
; AVX-512 float32 multiplication / AVX-512 单精度浮点乘法
; destination[i] = left[i] * right[i]
; RCX = destination, RDX = left, R8 = right, R9 = count
; The vector loop consumes 64 bytes per source and output on each iteration.
; 向量循环每轮从每个输入读取 64 字节，并向输出写入 64 字节。
; =============================================================================
BlueSIMD_AVX512_MultiplyFloat32 PROC
    xor     r10, r10                    ; r10 = current element index / 当前元素索引
    cmp     r9, 16
    jb      multiply_tail

multiply_vector_loop:
    vmovups zmm0, zmmword ptr [rdx+r10*4]
    vmulps  zmm0, zmm0, zmmword ptr [r8+r10*4]
    vmovups zmmword ptr [rcx+r10*4], zmm0
    add     r10, 16
    lea     r11, [r10+16]
    cmp     r11, r9
    jbe     multiply_vector_loop

multiply_tail:
    cmp     r10, r9
    jae     multiply_done
multiply_tail_loop:
    vmovss  xmm0, dword ptr [rdx+r10*4]
    vmulss  xmm0, xmm0, dword ptr [r8+r10*4]
    vmovss  dword ptr [rcx+r10*4], xmm0
    inc     r10
    cmp     r10, r9
    jb      multiply_tail_loop
multiply_done:
    vzeroupper
    ret
BlueSIMD_AVX512_MultiplyFloat32 ENDP

; =============================================================================
; AVX-512 fused multiply-add / AVX-512 单精度融合乘加
; destination[i] = left[i] * right[i] + addend[i]
; RCX = destination, RDX = left, R8 = right, R9 = addend
; The fifth argument, count, is at [RSP+40] under the Microsoft x64 ABI: return address + 32-byte shadow space.
; Microsoft x64 ABI 下，第五个参数 count 位于 [RSP+40]：8 字节返回地址之后是 32 字节影子空间。
; vfmadd213ps/ss performs one rounding after multiplication and addition, as required for a true fused operation.
; vfmadd213ps/ss 在乘法与加法完成后只舍入一次，符合真正融合运算的语义。
; =============================================================================
BlueSIMD_AVX512_FusedMultiplyAddFloat32 PROC
    mov     r11, qword ptr [rsp+40]     ; r11 = count / 元素总数
    xor     rax, rax                    ; rax = current element index / 当前元素索引
    cmp     r11, 16
    jb      fma_tail

fma_vector_loop:
    vmovups     zmm0, zmmword ptr [rdx+rax*4]
    vmovups     zmm1, zmmword ptr [r8+rax*4]
    vfmadd213ps zmm0, zmm1, zmmword ptr [r9+rax*4]
    vmovups     zmmword ptr [rcx+rax*4], zmm0
    add         rax, 16
    lea         r10, [rax+16]
    cmp         r10, r11
    jbe         fma_vector_loop

fma_tail:
    cmp     rax, r11
    jae     fma_done
fma_tail_loop:
    vmovss      xmm0, dword ptr [rdx+rax*4]
    vmovss      xmm1, dword ptr [r8+rax*4]
    vfmadd213ss xmm0, xmm1, dword ptr [r9+rax*4]
    vmovss      dword ptr [rcx+rax*4], xmm0
    inc         rax
    cmp         rax, r11
    jb          fma_tail_loop
fma_done:
    vzeroupper
    ret
BlueSIMD_AVX512_FusedMultiplyAddFloat32 ENDP

; Affine composition: one ZMM holds all three result rows, with a duplicate
; fourth row. Only 12 floats are stored. Separate mul/add preserves the scalar
; ordering and exact left/right aliasing; no FMA contraction is used.
BlueSIMD_AVX512_ComposeAffine3x4 PROC
    test r9, r9
    jz affine512_compose_done
    mov eax, 00fffh
    kmovw k1, eax
    mov eax, 08888h
    kmovw k2, eax
affine512_compose_loop:
    vmovups xmm0, xmmword ptr [rdx]
    vmovups xmm4, xmmword ptr [rdx+16]
    vinsertf32x4 zmm0, zmm0, xmm4, 1
    vmovups xmm4, xmmword ptr [rdx+32]
    vinsertf32x4 zmm0, zmm0, xmm4, 2
    vinsertf32x4 zmm0, zmm0, xmm4, 3
    vshufps zmm2, zmm0, zmm0, 0ffh
    vmovaps zmm3{k2}{z}, zmm2
    vshufps zmm2, zmm0, zmm0, 0
    vbroadcastf32x4 zmm1, xmmword ptr [r8]
    vmulps zmm2, zmm2, zmm1
    vaddps zmm3, zmm3, zmm2
    vshufps zmm2, zmm0, zmm0, 055h
    vbroadcastf32x4 zmm1, xmmword ptr [r8+16]
    vmulps zmm2, zmm2, zmm1
    vaddps zmm3, zmm3, zmm2
    vshufps zmm2, zmm0, zmm0, 0aah
    vbroadcastf32x4 zmm1, xmmword ptr [r8+32]
    vmulps zmm2, zmm2, zmm1
    vaddps zmm3, zmm3, zmm2
    vmovups zmmword ptr [rcx]{k1}, zmm3
    add rcx, 48
    add rdx, 48
    add r8, 48
    dec r9
    jnz affine512_compose_loop
affine512_compose_done:
    vzeroupper
    ret
BlueSIMD_AVX512_ComposeAffine3x4 ENDP

; Transform four strided points in one ZMM. Packing reads exactly XYZ and
; stores exactly XYZ per point. The tail duplicates valid input in unused
; lanes, so no input/output padding or AVX-512VL/DQ/BW feature is required.
; ZMM16/17 are volatile under the Microsoft x64 ABI; no nonvolatile low XMM
; registers or stack state are modified.
AFFINE512_EVALUATE MACRO
    vshufps zmm16, zmm4, zmm4, 0
    vmulps zmm16, zmm16, zmm2
    vshufps zmm17, zmm4, zmm4, 055h
    vmulps zmm17, zmm17, zmm3
    vaddps zmm16, zmm16, zmm17
    vshufps zmm17, zmm4, zmm4, 0aah
    vmulps zmm17, zmm17, zmm0
    vaddps zmm16, zmm16, zmm17
    vaddps zmm16, zmm16, zmm1
ENDM
AFFINE512_STORE MACRO quarter
    vextractf32x4 xmm4, zmm16, quarter
    vmovq qword ptr [rcx], xmm4
    vextractps dword ptr [rcx+8], xmm4, 2
    add rcx, rdx
ENDM
BlueSIMD_AVX512_TransformPoints3x4 PROC
    mov r11d, dword ptr [rsp+48]
    test r11d, r11d
    jz affine512_points_done
    mov r10d, dword ptr [rsp+40]
    mov edx, edx
    vmovups xmm0, xmmword ptr [r8]
    vmovups xmm1, xmmword ptr [r8+16]
    vmovups xmm2, xmmword ptr [r8+32]
    vmovaps xmm3, xmm2
    vunpcklps xmm4, xmm0, xmm1
    vunpckhps xmm5, xmm0, xmm1
    vunpcklps xmm0, xmm2, xmm3
    vunpckhps xmm1, xmm2, xmm3
    vmovlhps xmm2, xmm4, xmm0
    vmovhlps xmm3, xmm0, xmm4
    vmovlhps xmm0, xmm5, xmm1
    vmovhlps xmm1, xmm1, xmm5
    vshuff32x4 zmm0, zmm0, zmm0, 0
    vshuff32x4 zmm1, zmm1, zmm1, 0
    vshuff32x4 zmm2, zmm2, zmm2, 0
    vshuff32x4 zmm3, zmm3, zmm3, 0
affine512_points_loop:
    cmp r11d, 4
    jb affine512_points_tail
    mov r8, r9
    vmovq xmm4, qword ptr [r8]
    vinsertps xmm4, xmm4, dword ptr [r8+8], 20h
    add r8, r10
    vmovq xmm5, qword ptr [r8]
    vinsertps xmm5, xmm5, dword ptr [r8+8], 20h
    vinsertf32x4 zmm4, zmm4, xmm5, 1
    add r8, r10
    vmovq xmm5, qword ptr [r8]
    vinsertps xmm5, xmm5, dword ptr [r8+8], 20h
    vinsertf32x4 zmm4, zmm4, xmm5, 2
    add r8, r10
    vmovq xmm5, qword ptr [r8]
    vinsertps xmm5, xmm5, dword ptr [r8+8], 20h
    vinsertf32x4 zmm4, zmm4, xmm5, 3
    lea r9, [r8+r10]
    AFFINE512_EVALUATE
    AFFINE512_STORE 0
    AFFINE512_STORE 1
    AFFINE512_STORE 2
    AFFINE512_STORE 3
    sub r11d, 4
    jnz affine512_points_loop
    jmp affine512_points_done
affine512_points_tail:
    vmovq xmm4, qword ptr [r9]
    vinsertps xmm4, xmm4, dword ptr [r9+8], 20h
    vshuff32x4 zmm4, zmm4, zmm4, 0
    cmp r11d, 2
    jb affine512_points_tail_evaluate
    lea r8, [r9+r10]
    vmovq xmm5, qword ptr [r8]
    vinsertps xmm5, xmm5, dword ptr [r8+8], 20h
    vinsertf32x4 zmm4, zmm4, xmm5, 1
    cmp r11d, 3
    jb affine512_points_tail_evaluate
    add r8, r10
    vmovq xmm5, qword ptr [r8]
    vinsertps xmm5, xmm5, dword ptr [r8+8], 20h
    vinsertf32x4 zmm4, zmm4, xmm5, 2
affine512_points_tail_evaluate:
    AFFINE512_EVALUATE
    AFFINE512_STORE 0
    cmp r11d, 2
    jb affine512_points_done
    AFFINE512_STORE 1
    cmp r11d, 3
    jb affine512_points_done
    AFFINE512_STORE 2
affine512_points_done:
    vzeroupper
    ret
BlueSIMD_AVX512_TransformPoints3x4 ENDP


; Float64 / Double coordinate operations.
BlueSIMD_AVX512_AddFloat64 PROC
    xor     r10, r10                    ; r10 = current element index / 当前元素索引
    cmp     r9, 8
    jb      add_tail_f64                    ; Fewer than one ZMM vector / 不足一个 ZMM 向量

add_vector_loop_f64:
    vmovupd zmm0, zmmword ptr [rdx+r10*8]
    vaddpd  zmm0, zmm0, zmmword ptr [r8+r10*8]
    vmovupd zmmword ptr [rcx+r10*8], zmm0
    add     r10, 8
    lea     r11, [r10+8]               ; Test whether another full vector remains / 检查是否还剩完整向量
    cmp     r11, r9
    jbe     add_vector_loop_f64

add_tail_f64:
    cmp     r10, r9
    jae     add_done_f64
add_tail_loop_f64:
    vmovsd  xmm0, qword ptr [rdx+r10*8]
    vaddsd  xmm0, xmm0, qword ptr [r8+r10*8]
    vmovsd  qword ptr [rcx+r10*8], xmm0
    inc     r10
    cmp     r10, r9
    jb      add_tail_loop_f64
add_done_f64:
    vzeroupper                          ; Avoid AVX-to-SSE transition penalties / 避免返回旧 SSE 代码时的状态转换开销
    ret
BlueSIMD_AVX512_AddFloat64 ENDP

BlueSIMD_AVX512_MultiplyFloat64 PROC
    xor     r10, r10                    ; r10 = current element index / 当前元素索引
    cmp     r9, 8
    jb      multiply_tail_f64

multiply_vector_loop_f64:
    vmovupd zmm0, zmmword ptr [rdx+r10*8]
    vmulpd  zmm0, zmm0, zmmword ptr [r8+r10*8]
    vmovupd zmmword ptr [rcx+r10*8], zmm0
    add     r10, 8
    lea     r11, [r10+8]
    cmp     r11, r9
    jbe     multiply_vector_loop_f64

multiply_tail_f64:
    cmp     r10, r9
    jae     multiply_done_f64
multiply_tail_loop_f64:
    vmovsd  xmm0, qword ptr [rdx+r10*8]
    vmulsd  xmm0, xmm0, qword ptr [r8+r10*8]
    vmovsd  qword ptr [rcx+r10*8], xmm0
    inc     r10
    cmp     r10, r9
    jb      multiply_tail_loop_f64
multiply_done_f64:
    vzeroupper
    ret
BlueSIMD_AVX512_MultiplyFloat64 ENDP

BlueSIMD_AVX512_FusedMultiplyAddFloat64 PROC
    mov     r11, qword ptr [rsp+40]     ; r11 = count / 元素总数
    xor     rax, rax                    ; rax = current element index / 当前元素索引
    cmp     r11, 8
    jb      fma_tail_f64

fma_vector_loop_f64:
    vmovupd     zmm0, zmmword ptr [rdx+rax*8]
    vmovupd     zmm1, zmmword ptr [r8+rax*8]
    vfmadd213pd zmm0, zmm1, zmmword ptr [r9+rax*8]
    vmovupd     zmmword ptr [rcx+rax*8], zmm0
    add         rax, 8
    lea         r10, [rax+8]
    cmp         r10, r11
    jbe         fma_vector_loop_f64

fma_tail_f64:
    cmp     rax, r11
    jae     fma_done_f64
fma_tail_loop_f64:
    vmovsd      xmm0, qword ptr [rdx+rax*8]
    vmovsd      xmm1, qword ptr [r8+rax*8]
    vfmadd213sd xmm0, xmm1, qword ptr [r9+rax*8]
    vmovsd      qword ptr [rcx+rax*8], xmm0
    inc         rax
    cmp         rax, r11
    jb          fma_tail_loop_f64
fma_done_f64:
    vzeroupper
    ret
BlueSIMD_AVX512_FusedMultiplyAddFloat64 ENDP

; Two result rows per ZMM, third row duplicated and masked to four doubles.
BlueSIMD_AVX512_ComposeAffine3x4Float64 PROC
    test r9, r9
    jz d512_compose_done
    mov eax, 0fh
    kmovw k1, eax
    mov eax, 088h
    kmovw k2, eax
d512_compose_loop:
    vbroadcastf64x4 zmm1, ymmword ptr [r8]
    vbroadcastf64x4 zmm2, ymmword ptr [r8+32]
    vbroadcastf64x4 zmm3, ymmword ptr [r8+64]
    vmovupd zmm4, zmmword ptr [rdx]
    vbroadcastf64x4 zmm5, ymmword ptr [rdx+64]
    vpermpd zmm16, zmm4, 0ffh
    vmovapd zmm16{k2}{z}, zmm16
    vpermpd zmm17, zmm5, 0ffh
    vmovapd zmm17{k2}{z}, zmm17
    vpermpd zmm18, zmm4, 0
    vmulpd zmm18, zmm18, zmm1
    vaddpd zmm16, zmm16, zmm18
    vpermpd zmm18, zmm5, 0
    vmulpd zmm18, zmm18, zmm1
    vaddpd zmm17, zmm17, zmm18
    vpermpd zmm18, zmm4, 055h
    vmulpd zmm18, zmm18, zmm2
    vaddpd zmm16, zmm16, zmm18
    vpermpd zmm18, zmm5, 055h
    vmulpd zmm18, zmm18, zmm2
    vaddpd zmm17, zmm17, zmm18
    vpermpd zmm18, zmm4, 0aah
    vmulpd zmm18, zmm18, zmm3
    vaddpd zmm16, zmm16, zmm18
    vpermpd zmm18, zmm5, 0aah
    vmulpd zmm18, zmm18, zmm3
    vaddpd zmm17, zmm17, zmm18
    vmovupd zmmword ptr [rcx], zmm16
    vmovupd zmmword ptr [rcx+64]{k1}, zmm17
    add rcx, 96
    add rdx, 96
    add r8, 96
    dec r9
    jnz d512_compose_loop
d512_compose_done:
    vzeroupper
    ret
BlueSIMD_AVX512_ComposeAffine3x4Float64 ENDP

; Two strided XYZ doubles per ZMM, with a valid-data duplicated tail.
BlueSIMD_AVX512_TransformPoints3x4Float64 PROC
    mov r11d, dword ptr [rsp+48]
    test r11d, r11d
    jz d512_points_done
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
    vinsertf64x4 zmm0, zmm0, ymm0, 1
    vinsertf64x4 zmm1, zmm1, ymm1, 1
    vinsertf64x4 zmm2, zmm2, ymm2, 1
    vinsertf64x4 zmm3, zmm3, ymm3, 1
d512_points_loop:
    vmovupd xmm4, xmmword ptr [r9]
    vmovsd xmm5, qword ptr [r9+16]
    vinsertf128 ymm4, ymm4, xmm5, 1
    vinsertf64x4 zmm16, zmm4, ymm4, 1
    cmp r11d, 2
    jb d512_points_evaluate
    lea r8, [r9+r10]
    vmovupd xmm4, xmmword ptr [r8]
    vmovsd xmm5, qword ptr [r8+16]
    vinsertf128 ymm4, ymm4, xmm5, 1
    vinsertf64x4 zmm16, zmm16, ymm4, 1
d512_points_evaluate:
    vpermpd zmm17, zmm16, 0
    vmulpd zmm17, zmm17, zmm2
    vpermpd zmm18, zmm16, 055h
    vmulpd zmm18, zmm18, zmm3
    vaddpd zmm17, zmm17, zmm18
    vpermpd zmm18, zmm16, 0aah
    vmulpd zmm18, zmm18, zmm0
    vaddpd zmm17, zmm17, zmm18
    vaddpd zmm17, zmm17, zmm1
    vextractf64x4 ymm4, zmm17, 0
    vmovupd xmmword ptr [rcx], xmm4
    vextractf128 xmm5, ymm4, 1
    vmovsd qword ptr [rcx+16], xmm5
    cmp r11d, 2
    jb d512_points_done
    add rcx, rdx
    vextractf64x4 ymm4, zmm17, 1
    vmovupd xmmword ptr [rcx], xmm4
    vextractf128 xmm5, ymm4, 1
    vmovsd qword ptr [rcx+16], xmm5
    add rcx, rdx
    lea r9, [r8+r10]
    sub r11d, 2
    jnz d512_points_loop
d512_points_done:
    vzeroupper
    ret
BlueSIMD_AVX512_TransformPoints3x4Float64 ENDP

END
