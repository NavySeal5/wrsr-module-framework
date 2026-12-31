option casemap:none
EXTERN mbf_service_resume:QWORD
.code
; Return service places, prison score or occupancy and maximum.
mbf_test_service PROC
    push rdi
    push rsi
    push r14
    push r15
    push rbx
    sub rsp, 20h
    mov rbx, rcx
    mov r15, rdx
    mov r14, rdx
    mov rax, [rdx+318h]
    lea rcx, after_hook
    lea r9, mbf_service_resume
    mov [r9+r8*8], rcx
    cmp r8d, 0
    je utilization
    cmp r8d, 3
    je caption
    lea rcx, score_tail
    mov [r9+8], rcx
    mov r8, rax
    mov ecx, 40
    movsxd r10, dword ptr [rax+0A24h]
    mov eax, 8
    cvtsi2ss xmm0, eax
    jmp qword ptr [rbx+16]
after_hook:
    cvtsi2ss xmm1, rcx
    jmp qword ptr [rbx+8]
score_tail:
    cvtsi2ss xmm0, eax
    divss xmm1, xmm0
    movaps xmm0, xmm1
    jmp done
utilization:
    mov rdx, rax
    mov ecx, [rax+0A24h]
    lea r9, done
    mov [mbf_service_resume], r9
    jmp qword ptr [rbx]
caption:
    lea r9, caption_tail
    mov [mbf_service_resume+24], r9
    jmp qword ptr [rbx+24]
caption_tail:
    imul edi, edi, 1000
    add esi, edi
    cvtsi2ss xmm0, esi
    jmp done
done:
    add rsp, 20h
    pop rbx
    pop r15
    pop r14
    pop rsi
    pop rdi
    ret
mbf_test_service ENDP
END
