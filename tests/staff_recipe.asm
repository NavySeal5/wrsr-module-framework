OPTION CASEMAP:NONE
EXTERN mbf_recipe_resume:QWORD
EXTERN mbf_recipe_skip:QWORD
EXTERN mbf_recipe_contribution:QWORD
.code

; Fourth parameter is the contribution index. Fifth is the staffing factor.
mbf_test_recipe PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp,70h
    movaps [rsp+20h],xmm6
    movaps [rsp+30h],xmm14
    movaps [rsp+40h],xmm15
    movaps [rsp+60h],xmm11
    mov [rsp+50h],rcx
    mov r8d,r8d
    mov [rsp+58h],r8
    mov r13,rdx
    mov rbx,rdx
    mov r12d,r9d
    mov r15d,r9d
    mov r14d,r9d
    mov esi,r9d
    mov edi,0BEEFh
    mov r11d,3F800000h
    movd xmm14,r11d
    movss xmm6,dword ptr [rsp+70h+38h+28h]
    movaps xmm15,xmm6
    lea rax,continues
    lea rdx,mbf_recipe_resume
    mov [rdx+r8*8],rax
    cmp r8d,9
    jae capped
    cmp r8d,4
    jb role_probe
    cmp r8d,6
    jb capped
role_probe:
    lea rax,skipped
    lea rdx,mbf_recipe_skip
    mov [rdx+r8*8],rax
    lea rax,contribution
    mov mbf_recipe_contribution,rax
    cmp r8d,2
    jb enter_hook
    mov rbx,rdi
    cmp r8d,8
    jne enter_hook
    mov edi,r9d
    mov rsi,r13
    jmp enter_hook
capped:
    mov rax,[r13+318h]
enter_hook:
    jmp qword ptr [rsp+50h]
contribution:
    cmp rdx,0BEEFh
    jne broken
    mov r10d,0FACEh
    ret
broken:
    xor r10d,r10d
    ret
continues:
    cmp qword ptr [rsp+58h],6
    jb standard_probe
    cmp qword ptr [rsp+58h],8
    je role_tail
    ja ratio_tail
    cmp rdx,r13
    jne failed
    cmp rcx,r12
    jne failed
    jmp counted
ratio_tail:
    movd eax,xmm0
    cmp eax,esi
    jne failed
    movaps xmm0,xmm11
    cmp qword ptr [rsp+58h],9
    je finished
    movaps xmm0,xmm2
    jmp finished
standard_probe:
    cmp qword ptr [rsp+58h],4
    je finished
    ja alternate
role_tail:
    cmp rdx,0BEEFh
    jne failed
    cmp qword ptr [rsp+58h],1
    je counted
    cmp r10d,0FACEh
    jne failed
counted:
    movaps xmm0,xmm14
    jmp finished
alternate:
    movd eax,xmm3
    cmp eax,3F000000h
    jne failed
    movaps xmm0,xmm15
    jmp finished
failed:
    xorps xmm0,xmm0
    subss xmm0,xmm14
    jmp finished
skipped:
    xorps xmm0,xmm0
finished:
    movaps xmm11,[rsp+60h]
    movaps xmm6,[rsp+20h]
    movaps xmm14,[rsp+30h]
    movaps xmm15,[rsp+40h]
    add rsp,70h
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
mbf_test_recipe ENDP
END
