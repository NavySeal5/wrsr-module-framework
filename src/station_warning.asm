OPTION CASEMAP:NONE
EXTERN mbf_warning_capacity:PROC
EXTERN mbf_warning_resume:QWORD
INCLUDE people_frame.inc

.code
; RDX and R8 hold the two list lengths. The game applies its own threshold.
mbf_warning_read PROC
    mov rax, [rax+3A8h]
    save_state
    mov rcx, r15
    movss xmm1, dword ptr [rax+8Ch]
    call mbf_warning_capacity
    movd eax, xmm0
    movd xmm0, eax
    movaps [rsp+70h], xmm0
    restore_state
    release_frame
    jmp qword ptr [mbf_warning_resume]
mbf_warning_read ENDP
END
