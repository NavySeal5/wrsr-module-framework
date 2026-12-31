option casemap:none
EXTERN mbf_unload_resume:QWORD
EXTERN mbf_unload_hook:PROC
EXTERN mbf_waste_unload_hook:PROC
EXTERN mbf_waste_unload_resume:QWORD
.code
mbf_test_transfer PROC
    push rbp
    sub rsp,80h
    movaps [rsp+40h],xmm6
    movaps [rsp+30h],xmm7
    movaps [rsp+20h],xmm8
    ; The fifth argument at entry RSP+28h stands in for the vehicle local.
    lea rbp,[rsp+0B0h-3D0h]
    mov [rsp+60h],rcx
    mov rax,rdx
    movaps xmm6,xmm3
    movaps xmm7,xmm3
    movaps xmm8,xmm3
    lea r10,finished
    mov mbf_unload_resume,r10
    mov mbf_waste_unload_resume,r10
    cmp r8d,5
    je wasteout
    stc
    jmp mbf_unload_hook
wasteout:
    stc
    jmp mbf_waste_unload_hook
finished:
    xorps xmm0,xmm0
    jnc failed
    cmp rax,rdx
    jne failed
    movaps xmm0,xmm6
    cmp r8d,5
    jne failed
    movaps xmm0,xmm8
failed:
    movaps xmm6,[rsp+40h]
    movaps xmm7,[rsp+30h]
    movaps xmm8,[rsp+20h]
    add rsp,80h
    pop rbp
    ret
mbf_test_transfer ENDP
END
