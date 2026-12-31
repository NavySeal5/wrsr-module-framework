OPTION CASEMAP:NONE
EXTERN mbf_staff_resume:QWORD
EXTERN mbf_staff_done:QWORD
.code
; Return 1 after the module adjustment, 0 for native continuation.
mbf_test_staff PROC
    push r12
    push rdi
    push rsi
    push rbx
    push r14
    sub rsp,080h
    mov r12,rdx
    mov r14,rcx
    mov rax,[rdx+318h]
    mov [rsp+68h],rax
    mov dword ptr [rsp+54h],78
    mov esi,r9d
    mov edi,r9d
    cmp r8d,1
    jne enter_test
    mov edi,[rax+0a1ch]
enter_test:
    lea rax,mbf_staff_resume
    lea rdx,next_native
    mov r8d,r8d
    mov [rax+r8*8],rdx
    lea rax,mbf_staff_done
    lea rdx,next_module
    mov [rax+r8*8],rdx
    jmp r14
next_native:
    xor eax,eax
    jmp finish
next_module:
    mov eax,1
    cmp r8d,3
    jne finish
    cmp ebx,78
    je finish
    mov eax,-1
finish:
    add rsp,080h
    pop r14
    pop rbx
    pop rsi
    pop rdi
    pop r12
    ret
mbf_test_staff ENDP
END
