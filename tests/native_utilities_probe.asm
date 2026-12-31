option casemap:none
EXTERN mbf_heating_request:PROC
.code
PUBLIC mbf_probe
PUBLIC mbf_probe_return
; The entry pointer in RCX selects a real utility bridge.
mbf_probe PROC FRAME
    push rbx
    .pushreg rbx
    sub rsp, 30h
    .allocstack 30h
    movaps [rsp+20h], xmm14
    .savexmm128 xmm14,20h
    .endprolog
    mov rbx, rdx
    mov r10, 123
    mov r8, 456
    mov eax, 7
    cvtsi2ss xmm2, eax
    mov eax, 11
    cvtsi2ss xmm14, eax
    mov eax, 19
    cvtsi2ss xmm4, eax
    stmxcsr dword ptr [rsp]
    stc
    jmp rcx
mbf_probe_return LABEL NEAR
    mov eax, 0
    jnc finish
    stmxcsr dword ptr [rsp+4]
    mov ecx, dword ptr [rsp]
    cmp ecx, dword ptr [rsp+4]
    jne finish
    cmp r10, 123
    jne finish
    cmp r8, 456
    jne finish
    cmp rdx, rbx
    jne finish
    cvttss2si ecx, xmm4
    cmp ecx, 19
    jne finish
    cvttss2si eax, xmm14
    imul eax, eax, 100
    cvttss2si ecx, xmm2
    add eax, ecx
finish:
    ldmxcsr dword ptr [rsp]
    movaps xmm14, [rsp+20h]
    add rsp, 30h
    pop rbx
    ret
mbf_probe ENDP
PUBLIC mbf_heat_probe, mbf_indoor_return
mbf_heat_probe PROC
    push rbx
    mov rbx,rcx
    mov rax,rdx
    mov ecx,1
    cvtsi2ss xmm1,ecx
    movaps xmm4,xmm1
    jmp mbf_heating_request
mbf_indoor_return LABEL NEAR
    ; Check that the debit still uses the original stock and time.
    mulss xmm2,xmm4
    subss xmm2,dword ptr [rdx]
    movaps xmm0,xmm3
    addss xmm0,xmm2
    pop rbx
    ret
mbf_heat_probe ENDP

EXTERN mbf_heat_total:PROC
EXTERN mbf_heat_share:PROC
PUBLIC mbf_network_probe, mbf_total_return, mbf_share_return
; A zero total selects the first pass. The second pass has 10 units of flow.
mbf_network_probe PROC
    push r13
    push rdi
    sub rsp,58h
    movaps [rsp+20h],xmm6
    movaps [rsp+30h],xmm8
    movaps [rsp+40h],xmm11
    movaps xmm1,xmm2
    movaps xmm11,xmm3
    xorps xmm0,xmm0
    mov rax,rcx
    comiss xmm11,xmm0
    jbe first_pass
    mov rax,[rcx+1050h]
    lea r13,[rsp]
    lea r8,[rsp+8]
    mov [rsp],r8
    mov [rsp+10h],rcx
    mov edi,1
    mov r8d,2
    cvtsi2ss xmm6,r8d
    mov r8d,5
    cvtsi2ss xmm8,r8d
    jmp mbf_heat_share
first_pass:
    jmp mbf_heat_total
mbf_total_return LABEL NEAR
    maxss xmm0,xmm1
    jmp finished
mbf_share_return LABEL NEAR
    movaps xmm0,xmm8
finished:
    movaps xmm6,[rsp+20h]
    movaps xmm8,[rsp+30h]
    movaps xmm11,[rsp+40h]
    add rsp,58h
    pop rdi
    pop r13
    ret
mbf_network_probe ENDP
END
