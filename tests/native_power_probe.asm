option casemap:none
EXTERN mbf_living_worker:PROC
EXTERN mbf_living_customer:PROC
EXTERN mbf_living_next:QWORD
.code
mbf_test_living PROC
    push rdi
    sub rsp,30h
    movaps [rsp+20h],xmm7
    mov rdi,rcx
    movaps xmm7,xmm1
    lea rax,worker_done
    mov mbf_living_next,rax
    lea rax,customer_done
    mov [mbf_living_next+8],rax
    test r8d,r8d
    jnz customer
    stc
    jmp mbf_living_worker
customer:
    stc
    jmp mbf_living_customer
worker_done:
    movaps xmm0,xmm7
    jmp finished
customer_done:
    movaps xmm0,xmm1
finished:
    jc flags_ok
    xorps xmm0,xmm0
flags_ok:
    movaps xmm7,[rsp+20h]
    add rsp,30h
    pop rdi
    ret
mbf_test_living ENDP
END
