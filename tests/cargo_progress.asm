option casemap:none
EXTERN mbf_initial_resume:QWORD
EXTERN mbf_powered_resume:QWORD
EXTERN mbf_direct:QWORD
EXTERN mbf_cabin_resume:QWORD
.code
; RCX entry, RDX synthetic definition/vehicle, R8 station/slots, R9 path.
; Phase 0 tests the initial branch. Phase 1 tests the powered read.
mbf_test_progress PROC
    push rbp
    push rbx
    push rsi
    push r14
    sub rsp,548h
    movaps [rsp+70h],xmm7
    movaps [rsp+80h],xmm8
    movaps [rsp+90h],xmm9
    movaps [rsp+0A0h],xmm10
    movaps [rsp+0B0h],xmm13
    movaps [rsp+0C0h],xmm14
    lea rbp,[rsp+140h]
    mov [rsp+60h],r8
    mov [rbp-68h],r8
    mov [rbp+3D0h],rdx
    mov r11,rcx
    mov r9d,r9d
    mov r14d,1
    mov esi,1
    mov eax,3f800000h
    movd xmm7,eax
    movaps xmm8,xmm7
    movaps xmm9,xmm7
    movaps xmm10,xmm7
    movaps xmm13,xmm7
    movaps xmm14,xmm7
    movss xmm0,dword ptr [rsp+598h]
    cmp r9d,13
    je cabin
    lea rax,first
    lea rcx,mbf_initial_resume
    mov [rcx+r9*8],rax
    lea rax,direct
    lea rcx,mbf_direct
    mov [rcx+r9*8],rax
    lea rax,powered
    lea rcx,mbf_powered_resume
    mov [rcx+r9*8],rax
    xor ebx,ebx
    cmp dword ptr [rsp+590h],0
    je run
    mov rbx,rdx
run:
    mov rcx,rdx
    mov rax,rdx
    jmp r11
cabin:
    lea rax,loaded
    mov mbf_cabin_resume,rax
    jmp r11
loaded:
    movaps xmm0,xmm8
    jmp done
direct:
    ; The test uses a negative result to identify the direct branch.
    xorps xmm3,xmm3
    subss xmm3,xmm7
    jmp select_first
first:
    movaps xmm3,xmm7
select_first:
    cmp r9d,5
    je first_one
    cmp r9d,10
    jae first_one
    cmp r9d,6
    jb first_done
    cmp r9d,7
    ja first_done
    movaps xmm0,xmm2
    jmp first_done
first_one:
    movaps xmm0,xmm1
first_done:
    mulss xmm0,xmm3
    jmp done
powered:
    cmp r9d,1
    je add_one
    cmp r9d,10
    jae add_one
    movaps xmm0,xmm1
    cmp r9d,6
    jb add_one
    cmp r9d,7
    ja add_one
    movaps xmm0,xmm2
add_one:
    addss xmm0,xmm7
done:
    movaps xmm7,[rsp+70h]
    movaps xmm8,[rsp+80h]
    movaps xmm9,[rsp+90h]
    movaps xmm10,[rsp+0A0h]
    movaps xmm13,[rsp+0B0h]
    movaps xmm14,[rsp+0C0h]
    add rsp,548h
    pop r14
    pop rsi
    pop rbx
    pop rbp
    ret
mbf_test_progress ENDP
END
