option casemap:none
EXTERN mbf_service_resume:QWORD
EXTERN mbf_service_design:PROC
.code
; Each entry is inside an aligned Win64 frame. Preserve volatile registers,
; floating point control and status. Reserve the low 32 bytes for the call.
save_state MACRO
    lea rsp, [rsp-0D0h]
    mov [rsp+20h], rax
    mov [rsp+28h], rcx
    mov [rsp+30h], rdx
    mov [rsp+38h], r8
    mov [rsp+40h], r9
    mov [rsp+48h], r10
    mov [rsp+50h], r11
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
    lea rsp, [rsp+0D0h]
ENDM


; Preserve the current capacity at +DDC. Replace only the divisor.
mbf_service_utilization PROC
    save_state
    mov r9d, [rdx+368h]
    mov r8d, [rdx+0A1Ch]
    mov edx, ecx
    mov rcx, r14
    call mbf_service_design
    mov ecx, eax
    shr rax, 32
    imul eax, ecx
    mov [rsp+20h], rax
    restore_state
    movd xmm0, eax
    cvtdq2ps xmm0, xmm0
    jmp qword ptr [mbf_service_resume]
mbf_service_utilization ENDP

; R10 has no other readers between the two sites. Carry both values
; through the native occupancy calculation to use a single lookup.
mbf_prison_supply PROC
    save_state
    mov rcx, rdx
    mov edx, [r8+0A24h]
    mov r8d, [r8+0A1Ch]
    xor r9d, r9d
    call mbf_service_design
    mov [rsp+48h], rax
    movsxd rax, eax
    mov rcx, [rsp+28h]
    sar rcx, 3
    imul rcx, rax
    mov [rsp+28h], rcx
    restore_state
    jmp qword ptr [mbf_service_resume+16]
mbf_prison_supply ENDP

mbf_prison_score PROC
    mov rax, r10
    sar rax, 32
    movsxd r10, r10d
    test eax, eax
    jg have_design
    mov eax, [r8+0A1Ch]
have_design:
    subss xmm1, xmm0
    imul eax, r10d
    jmp qword ptr [mbf_service_resume+8]
mbf_prison_score ENDP

mbf_prison_caption PROC
    mov rdi, [r14+8]
    sub rdi, [r14]
    sar rdi, 3
    save_state
    mov rcx, r15
    mov edx, [rax+0A24h]
    mov r8d, [rax+0A1Ch]
    xor r9d, r9d
    call mbf_service_design
    mov esi, eax
    shr rax, 32
    imul esi, eax
    restore_state
    jmp qword ptr [mbf_service_resume+24]
mbf_prison_caption ENDP

END
