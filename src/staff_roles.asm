OPTION CASEMAP:NONE
EXTERN mbf_people_limit:PROC
EXTERN mbf_role_resume:QWORD
EXTERN mbf_role_finish:QWORD
EXTERN mbf_role_bias:QWORD
INCLUDE people_frame.inc

.code
; R11 holds the site. R8D and R9D hold actual role counts after the scan.
role_limit MACRO field, kind
    save_state
    mov rcx, r11
    mov edx, [r11+field]
    mov r8d, kind
    call mbf_people_limit
ENDM

mbf_role_gate PROC
    mov r11, [rdi+80h]
    role_limit 0DF0h, 1
    mov [rsp+68h], eax
    restore_state
    cmp dword ptr [rsp+68h], r12d
    release_frame
    jmp qword ptr [mbf_role_resume]
mbf_role_gate ENDP

mbf_role_available PROC
    role_limit 0DF0h, 1
    mov eax, eax
    mov [rsp+20h], rax
    restore_state
    release_frame
    sub eax, r8d
    test eax, eax
    jle mbf_role_worker
    jmp qword ptr [mbf_role_resume+8]
mbf_role_available ENDP

mbf_role_worker PROC
    role_limit 0DECh, 0
    mov eax, eax
    mov [rsp+20h], rax
    restore_state
    release_frame
    test eax, eax
    jle no_workers
    movd xmm2, r9d
    jmp qword ptr [mbf_role_resume+16]
no_workers:
    jmp qword ptr [mbf_role_finish]
mbf_role_worker ENDP

mbf_role_ratio PROC
    role_limit 0DF0h, 1
    movd xmm0, eax
    movaps [rsp+70h], xmm0
    restore_state
    release_frame
    push rax
    mov rax, mbf_role_bias
    addss xmm2, dword ptr [rax]
    pop rax
    jmp qword ptr [mbf_role_resume+24]
mbf_role_ratio ENDP
END
