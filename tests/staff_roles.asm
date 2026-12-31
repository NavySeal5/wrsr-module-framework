OPTION CASEMAP:NONE
EXTERN mbf_role_resume:QWORD
EXTERN mbf_role_finish:QWORD
.code
mbf_test_roles PROC
    push r12
    push rdi
    push rbx
    mov rbx, rcx
    mov rdi, rdx
    mov r11, rdx
    xor r12d, r12d
    lea rax, gate
    mov mbf_role_resume, rax
    lea rax, available
    mov mbf_role_resume[8], rax
    lea rax, worker
    mov mbf_role_resume[16], rax
    lea rax, ratio
    mov mbf_role_resume[24], rax
    lea rax, zero
    mov mbf_role_finish, rax
    mov r8d, r9d
    mov r9d, 15
    mov r10d, 42
    xorps xmm2, xmm2
    jmp rbx
gate:
    setg al
    movzx eax, al
    jmp available
ratio:
    movd eax, xmm0
    movd ecx, xmm2
    cmp ecx, 3E800000h
    jne bad
    jmp available
zero:
    mov eax, -1
    jmp available
worker:
    movd ecx, xmm2
    cmp ecx, 15
    jne bad
available:
    cmp r10d, 42
    jne bad
    cmp rdi, r11
    je done
bad:
    mov eax, -99
done:
    pop rbx
    pop rdi
    pop r12
    ret
mbf_test_roles ENDP
END
