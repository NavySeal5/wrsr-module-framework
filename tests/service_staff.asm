OPTION CASEMAP:NONE
EXTERN mbf_service_staff_resume:QWORD
EXTERN mbf_service_staff_skip:QWORD
EXTERN mbf_service_staff_contribution:QWORD

.code
mbf_test_service_staff PROC
    push rbx
    push rbp
    push rdi
    push rsi
    push r13
    push r14
    push r15
    sub rsp, 30h
    mov r8d, r8d
    mov [rsp+20h], r8
    lea rax, mbf_service_staff_resume
    lea rbx, counted
    mov [rax+r8*8], rbx
    lea rax, mbf_service_staff_skip
    lea rbx, skipped
    mov [rax+r8*8], rbx
    lea rax, contribution
    mov mbf_service_staff_contribution, rax
    xor r13d, r13d
    xor r10d, r10d
    mov rbx, 0BEEFh
    mov r14d, r9d
    mov r15d, r9d
    mov ebp, r9d
    mov rdi, rdx
    cmp r8d, 2
    jb first
    cmp r8d, 8
    jb run
    mov rsi, rdx
    cmp r8d, 9
    je use_r14
    cmp r8d, 11
    jb run
    mov esi, r9d
    cmp r8d, 15
    je use_r14
    mov rbx, rdx
    mov rdi, 0BEEFh
    jmp run
first:
    mov edi, r9d
    test r8d, r8d
    jz use_r14
    mov rbx, rdx
    mov rsi, 0BEEFh
    jmp run
use_r14:
    mov r14, rdx
run:
    jmp rcx
contribution:
    inc r10d
    ret
counted:
    setz al
    cmp qword ptr [rsp+20h], 5
    je school
    cmp rdx, 0BEEFh
    jne broken
    cmp qword ptr [rsp+20h], 8
    je next_call
    cmp qword ptr [rsp+20h], 10
    je next_call
    cmp r10d, 1
    jne broken
    jmp success
school:
    test al, al
    jz broken
next_call:
    test r10d, r10d
    jnz broken
success:
    mov eax, 1
    jmp done
skipped:
    test r10d, r10d
    jnz broken
    xor eax, eax
    jmp done
broken:
    mov eax, -1
done:
    add rsp, 30h
    pop r15
    pop r14
    pop r13
    pop rsi
    pop rdi
    pop rbp
    pop rbx
    ret
mbf_test_service_staff ENDP
END
