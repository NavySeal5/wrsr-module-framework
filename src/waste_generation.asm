OPTION CASEMAP:NONE
EXTERN mbf_direct_resume:QWORD
EXTERN mbf_direct_release:QWORD
EXTERN mbf_direct_factor:PROC
INCLUDE people_frame.inc
INCLUDE air_capture.inc
EXTERN mbf_air_previous:QWORD
EXTERN mbf_air_amount:PROC

.code
mbf_air_deposit PROC
    capture_air mbf_air_amount
    jmp qword ptr [mbf_air_previous]
mbf_air_deposit ENDP

; The original frame keeps the return address at RBP+78h. The temporary
; mixture belongs to the game. Change only the factor before its loop.
mbf_direct_generation PROC
    movdqu xmmword ptr [rbp-50h], xmm0
    mov qword ptr [rbp-40h], 0
    xorps xmm9, xmm9
    save_state
    mov rcx, rbx
    mov rdx, r12
    movaps xmm2, xmm3
    mov r9, [rbp+78h]
    call mbf_direct_factor
    jmp mbf_direct_apply
mbf_direct_generation ENDP

mbf_direct_apply PROC
    mov [rsp+0A0h], eax
    shr rax, 32
    jnz release_only
    restore_all
    jmp qword ptr [mbf_direct_resume]
release_only:
    restore_all
    jmp qword ptr [mbf_direct_release]
mbf_direct_apply ENDP
END
