OPTION CASEMAP:NONE
EXTERN mbf_warning_resume:QWORD
.code
mbf_test_warning PROC
    push r15
    mov r15, rdx
    lea rax, done
    mov mbf_warning_resume, rax
    mov rax, r8
    mov edx, 17
    mov r8d, 25
    jmp rcx
done:
    pop r15
    cmp rdx, 17
    jne bad
    cmp r8, 25
    jne bad
    ret
bad:
    pcmpeqd xmm0, xmm0
    ret
mbf_test_warning ENDP
END
