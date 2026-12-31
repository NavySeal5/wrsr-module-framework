; Each entry is inside an aligned Win64 frame. Preserve volatile registers,
; floating point control and flags. Reserve the low 32 bytes for the call.
save_state MACRO
    lea rsp, [rsp-0D0h]
    mov [rsp+20h], rax
    mov [rsp+28h], rcx
    mov [rsp+30h], rdx
    mov [rsp+38h], r8
    mov [rsp+40h], r9
    mov [rsp+48h], r10
    mov [rsp+50h], r11
    pushfq
    pop rax
    mov [rsp+58h], rax
    mov rax, [rsp+20h]
    stmxcsr [rsp+60h]
    movaps [rsp+70h], xmm0
    movaps [rsp+80h], xmm1
    movaps [rsp+90h], xmm2
    movaps [rsp+0A0h], xmm3
    movaps [rsp+0B0h], xmm4
    movaps [rsp+0C0h], xmm5
ENDM
restore_state MACRO
    movaps xmm0, [rsp+70h]
    movaps xmm1, [rsp+80h]
    movaps xmm2, [rsp+90h]
    movaps xmm3, [rsp+0A0h]
    movaps xmm4, [rsp+0B0h]
    movaps xmm5, [rsp+0C0h]
    ldmxcsr [rsp+60h]
    mov rax, [rsp+20h]
    mov rcx, [rsp+28h]
    mov rdx, [rsp+30h]
    mov r8, [rsp+38h]
    mov r9, [rsp+40h]
    mov r10, [rsp+48h]
    mov r11, [rsp+50h]
    push qword ptr [rsp+58h]
    popfq
ENDM
release_frame MACRO
    lea rsp, [rsp+0D0h]
ENDM
restore_all MACRO
    restore_state
    release_frame
ENDM
