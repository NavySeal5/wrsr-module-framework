OPTION CASEMAP:NONE
EXTERN mbf_housing_resume:QWORD
.code
mbf_test_housing PROC
    push rbx
    push rdi
    push rsi
    push r12
    push r14
    sub rsp, 30h
    mov r12, rdx
    mov r14d, r8d
    mov ebx, r9d
    mov r10, rdx
    mov r8d, ebx
    mov byte ptr [rsp+20h], 0
    lea rax, mbf_housing_resume
    lea rdi, done
    mov [rax+r14*8], rdi
    mov rax, [rdx+318h]
    mov rsi, rax
    mov rdi, rax
    cmp r14d, 7
    jb enter_hook
    mov rax, rdx
    mov rdi, rdx
    movd xmm0, ebx
    cvtdq2ps xmm0, xmm0
    cmp r14d, 12
    jne demolition
    mov rax, [rdx+970h]
demolition:
    cmp r14d, 13
    jne creation
    mov r8, rdx
    mov edx, ebx
creation:
    cmp r14d, 15
    jne enter_hook
    mov eax, 3F000000h
    movd xmm0, eax
enter_hook:
    jmp rcx
done:
    setb r9b
    cmp r14d, 11
    jb integer
    je gate
    cmp r14d, 15
    je initial
    cmp r14d, 12
    jne free
    cmp byte ptr [rsp+20h], 1
    jne bad
    cmp rcx, rdi
    jne bad
free:
    subss xmm1, xmm0
    cvttss2si eax, xmm1
    jmp finish
initial:
    cvttss2si eax, xmm0
    jmp finish
gate:
    movzx eax, r9b
    jmp finish
integer:
    cmp r14d, 7
    jae live
    cmp rax, [rsi+3A8h]
    jne bad
    jmp result
live:
    cmp rax, [r12+970h]
    jne bad
result:
    mov eax, ecx
    jmp finish
bad:
    mov eax, -99
finish:
    add rsp, 30h
    pop r14
    pop r12
    pop rsi
    pop rdi
    pop rbx
    ret
mbf_test_housing ENDP
END
