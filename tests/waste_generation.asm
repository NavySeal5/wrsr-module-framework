OPTION CASEMAP:NONE
EXTERN mbf_direct_resume:QWORD
EXTERN mbf_direct_release:QWORD
EXTERN mbf_direct_generation:PROC
EXTERN mbf_direct_apply:PROC
INCLUDE people_frame.inc
INCLUDE air_capture.inc
.code
mbf_test_air PROC
    push rbx
    push r14
    push rdi
    sub rsp, 30h
    mov [rsp+20h], cl
    mov ebx, 11
    mov r14d, 22
    mov edi, 33
    mov ecx, 44
    mov edx, 55
    mov eax, 66
    movd xmm2, eax
    mov eax, 77
    movd xmm3, eax
    call capture_entry
after_call:
    add rsp, 30h
    pop rdi
    pop r14
    pop rbx
    ret
capture_entry:
    capture_air check_arguments
    cmp rcx, 44
    jne bad_entry
    cmp rdx, 55
    jne bad_entry
    movd eax, xmm3
    cmp eax, 77
    jne bad_entry
    movd eax, xmm2
    ret
bad_entry:
    xor eax, eax
    ret
check_arguments:
    cmp rcx, 44
    jne bad_args
    cmp rdx, 11
    jne bad_args
    movd eax, xmm2
    cmp eax, 66
    jne bad_args
    lea rax, after_call
    cmp r9, rax
    jne bad_args
    cmp qword ptr [rsp+28h], 22
    jne bad_args
    cmp qword ptr [rsp+30h], 33
    jne bad_args
    xorps xmm3, xmm3
    xor edx, edx
    mov eax, 88
    movd xmm0, eax
    ret
bad_args:
    xorps xmm0, xmm0
    ret
mbf_test_air ENDP

; Run the game entry with an unknown world or replay a specific helper result.
mbf_test_direct PROC
    push rbx
    push r12
    push rbp
    sub rsp, 110h
    movaps [rsp+0F0h], xmm9
    mov rax, mbf_direct_resume
    mov [rsp+0E0h], rax
    mov rax, mbf_direct_release
    mov [rsp+0E8h], rax
    lea rax, done
    mov mbf_direct_resume, rax
    lea rax, released
    mov mbf_direct_release, rax
    lea rbp, [rsp+60h]
    xor ebx, ebx
    xor r12d, r12d
    mov [rbp+78h], rbx
    movaps xmm3, xmm0
    xorps xmm0, xmm0
    test r8d, r8d
    jnz mbf_direct_generation
    save_state
    mov rax, rdx
    jmp mbf_direct_apply
released:
    mov eax, 0C0000000h
    movd xmm3, eax
done:
    movaps xmm0, xmm3
    movaps xmm9, [rsp+0F0h]
    mov rax, [rsp+0E0h]
    mov mbf_direct_resume, rax
    mov rax, [rsp+0E8h]
    mov mbf_direct_release, rax
    add rsp, 110h
    pop rbp
    pop r12
    pop rbx
    ret
mbf_test_direct ENDP
END
