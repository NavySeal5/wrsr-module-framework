; Wrap the Win64 deposit entry before the compiler can reuse any register.
; The fifth argument selects another map channel. Forward it unchanged.
capture_air MACRO helper
    LOCAL forward_air
    cmp byte ptr [rsp+28h], 0
    jne forward_air
    lea rsp, [rsp-8]
    save_state
    mov rdx, rbx
    mov r9, [rsp+0D8h]
    lea rsp, [rsp-30h]
    mov [rsp+20h], r14
    mov [rsp+28h], rdi
    call helper
    lea rsp, [rsp+30h]
    movss dword ptr [rsp+90h], xmm0
    restore_all
    lea rsp, [rsp+8]
forward_air:
ENDM
