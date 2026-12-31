; The station loop has a 16-byte aligned stack at each site.
; Preserve volatile registers, flags and the upper lanes of the budget.
option casemap:none
EXTERN mbf_cabin_unload:PROC
EXTERN mbf_unload_resume:QWORD
EXTERN mbf_waste_unload_resume:QWORD
.code
TransferHook MACRO entry, continuation, budget, route
PUBLIC entry
entry PROC FRAME
    lea rsp, [rsp-0D0h]
    .allocstack 0D0h
    .endprolog
    mov [rsp+0C8h], rax
    mov [rsp+28h], rcx
    mov [rsp+30h], rdx
    mov [rsp+38h], r8
    mov [rsp+40h], r9
    mov [rsp+48h], r10
    mov [rsp+50h], r11
    pushfq
    pop r11
    mov [rsp+58h], r11
    stmxcsr dword ptr [rsp+0C0h]
    movaps [rsp+60h], xmm0
    movaps [rsp+70h], xmm1
    movaps [rsp+80h], xmm2
    movaps [rsp+90h], xmm3
    movaps [rsp+0A0h], xmm4
    movaps [rsp+0B0h], xmm5
    ; The station is at caller RSP+60h. RAX identifies the slot only for a single item.
    mov rcx, [rsp+130h]
    IF route LT 2
        mov rdx, rax
    ELSE
        xor edx, edx
    ENDIF
    mov r8d, route
    mov rax, [rbp+3D0h]
    mov [rsp+20h], rax
    movss xmm3, budget
    call mbf_cabin_unload
    movss budget, xmm0
    ldmxcsr dword ptr [rsp+0C0h]
    movaps xmm0, [rsp+60h]
    movaps xmm1, [rsp+70h]
    movaps xmm2, [rsp+80h]
    movaps xmm3, [rsp+90h]
    movaps xmm4, [rsp+0A0h]
    movaps xmm5, [rsp+0B0h]
    mov rax, [rsp+0C8h]
    mov rcx, [rsp+28h]
    mov rdx, [rsp+30h]
    mov r8, [rsp+38h]
    mov r9, [rsp+40h]
    mov r10, [rsp+48h]
    mov r11, [rsp+50h]
    push qword ptr [rsp+58h]
    popfq
    lea rsp, [rsp+0D0h]
    jmp qword ptr [continuation]
entry ENDP
ENDM
TransferHook mbf_unload_hook, mbf_unload_resume, xmm6, 1
TransferHook mbf_waste_unload_hook, mbf_waste_unload_resume, xmm8, 5
END
