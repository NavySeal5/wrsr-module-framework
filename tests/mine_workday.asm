; Run the real adapter with the reviewed register layout. Return the final divisor.
EXTERN mbf_mine_workday:PROC
EXTERN mbf_mine_resume:QWORD
.code
probe_mine_workday PROC
    push rsi
    sub rsp, 20h
    movaps [rsp], xmm6
    movaps [rsp+10h], xmm9
    mov rsi, rcx
    movaps xmm9, xmm1
    movaps xmm6, xmm2
    lea rax, finished
    mov [mbf_mine_resume], rax
    jmp mbf_mine_workday
finished:
    movaps xmm0, xmm9
    movaps xmm9, [rsp+10h]
    movaps xmm6, [rsp]
    add rsp, 20h
    pop rsi
    ret
probe_mine_workday ENDP
END
