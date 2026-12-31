option casemap:none
EXTERN mbf_utility_amount:PROC
EXTERN mbf_water_resume:QWORD
EXTERN mbf_sewage_resume:QWORD
EXTERN mbf_heating_resume:QWORD
EXTERN mbf_total_resume:QWORD
EXTERN mbf_share_resume:QWORD
EXTERN mbf_heat_target:PROC
EXTERN mbf_indoor_heat:PROC
INCLUDE people_frame.inc
.code
utility_site MACRO symbol, route, valueReg, resumePtr
PUBLIC symbol
symbol PROC FRAME
    lea rsp, [rsp-0d0h]
    .allocstack 0d0h
    .endprolog
    pushfq
    pop qword ptr [rsp+58h]
    stmxcsr dword ptr [rsp+0c0h]
    mov [rsp+20h], rax
    mov [rsp+28h], rcx
    mov [rsp+30h], rdx
    mov [rsp+38h], r8
    mov [rsp+40h], r9
    mov [rsp+48h], r10
    mov [rsp+50h], r11
    movaps [rsp+60h], xmm0
    movaps [rsp+70h], xmm1
    movaps [rsp+80h], xmm2
    movaps [rsp+90h], xmm3
    movaps [rsp+0a0h], xmm4
    movaps [rsp+0b0h], xmm5
    mov rcx, rbx
    mov edx, route
    movss xmm2, valueReg
    call mbf_utility_amount
    movss valueReg, xmm0
    movaps xmm0, [rsp+60h]
    movaps xmm1, [rsp+70h]
    movaps xmm2, [rsp+80h]
    movaps xmm3, [rsp+90h]
    movaps xmm4, [rsp+0a0h]
    movaps xmm5, [rsp+0b0h]
    mov rax, [rsp+20h]
    mov rcx, [rsp+28h]
    mov rdx, [rsp+30h]
    mov r8, [rsp+38h]
    mov r9, [rsp+40h]
    mov r10, [rsp+48h]
    mov r11, [rsp+50h]
    ldmxcsr dword ptr [rsp+0c0h]
    push qword ptr [rsp+58h]
    popfq
    lea rsp, [rsp+0d0h]
    jmp qword ptr [resumePtr]
symbol ENDP
ENDM
utility_site mbf_water_request, 0, xmm14, mbf_water_resume
utility_site mbf_sewage_request, 1, xmm14, mbf_sewage_resume

; 4AE1BA. RAX identifies the receiver. RDX is its heat storage record.
mbf_heat_total PROC
    mov rcx,[rax+1050h]
    mulss xmm1,dword ptr [rcx]
    save_state
    mov rcx,rax
    mov rax,[rdx]
    movss xmm2,dword ptr [rdx+8Ch]
    movss xmm3,dword ptr [rax+8]
    call mbf_heat_target
    mov [rsp+80h],eax
    restore_all
    mov rax,[rdx]
    subss xmm1,dword ptr [rax+8]
    jmp qword ptr [mbf_total_resume]
mbf_heat_total ENDP

; 4AE301. Use the same receiver and capacity for the individual share.
; XMM8 is the available flow before the pipe and electricity checks.
mbf_heat_share PROC
    mulss xmm1,dword ptr [rax]
    mov rax,[rdx]
    mulss xmm8,xmm6
    save_state
    mov rcx,[r13]
    mov rcx,[rcx+rdi*8]
    movss xmm2,dword ptr [rdx+8Ch]
    movss xmm3,dword ptr [rax+8]
    call mbf_heat_target
    mov [rsp+80h],eax
    shr rax,32
    mov [rsp+68h],eax
    restore_state
    subss xmm1,dword ptr [rax+8]
    divss xmm1,xmm11
    maxss xmm0,xmm1
    mulss xmm8,xmm0
    ; A receiver without an active modifier has an infinite limit.
    cmp dword ptr [rsp+68h],7F800000h
    je unchanged
    minss xmm8,dword ptr [rsp+68h]
unchanged:
    release_frame
    jmp qword ptr [mbf_share_resume]
mbf_heat_share ENDP

; 4AE741. Only change the requirement. Leave stock and time for the
; original withdrawal and temperature instructions at 4AE751.
mbf_heating_request PROC
    minss xmm3,xmm1
    mulss xmm2,xmm4
    mulss xmm3,xmm2
    save_state
    mov rcx,rbx
    movaps xmm1,xmm3
    call mbf_indoor_heat
    movss dword ptr [rsp+0A0h],xmm0
    restore_all
    movss xmm2,dword ptr [rax]
    jmp qword ptr [mbf_heating_resume]
mbf_heating_request ENDP
END
