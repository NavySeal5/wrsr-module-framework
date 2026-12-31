; 1CC8B0. The game has already limited productive work (XMM6) to available space.
; The first output coefficient (XMM9) is local to this mine update.
EXTERN mbf_mine_coefficient:PROC
EXTERN mbf_mine_resume:QWORD
.code
mbf_mine_workday PROC FRAME
    sub rsp, 20h
    .allocstack 20h
    .endprolog
    mov rcx, rsi
    movaps xmm1, xmm9
    movaps xmm2, xmm6
    call mbf_mine_coefficient
    add rsp, 20h
    ; Later code divides by XMM9. Keep the original divisor for a disabled output.
    xorps xmm1, xmm1
    ucomiss xmm0, xmm1
    je store_sample
    movss xmm9, xmm0
    movaps xmm0, xmm6
    mulss xmm0, xmm9
store_sample:
    movss dword ptr [rsi+0DDCh], xmm0
    jmp qword ptr [mbf_mine_resume]
mbf_mine_workday ENDP
END
