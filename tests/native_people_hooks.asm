OPTION CASEMAP:NONE
EXTERN mbf_people_resume:QWORD
.code
; Pass the detour, a synthetic building and the site index. The test enters
; each hook from an aligned frame and takes the place of its continuation.
mbf_test_people PROC
    push rbx
    push rsi
    push rdi
    push r12
    push r15
    push r14
    push r13
    mov r14, rdx
    sub rsp,110h
    mov [rsp+90h],rbp
    movaps [rsp+70h], xmm10
    movaps [rsp+80h], xmm12
    mov r8d, r8d
    mov r13d, r8d
    movaps [rsp+0A0h], xmm6
    mov rbx, rdx
    mov rsi, rdx
    mov rdi, rdx
    mov r10, rdx
    mov r11, rcx
    lea rax, done
    lea rcx, mbf_people_resume
    mov [rcx+r8*8], rax
    mov eax, 2
    movd xmm6, eax
    cvtdq2ps xmm6, xmm6
    cmp r8d, 8
    jae station
    cmp r8d, 4
    jne enter_hook
station:
    mov rax, [rdx+318h]
enter_hook:
    movaps xmm1, xmm6
    movaps xmm2, xmm6
    movaps xmm12, xmm6
    movaps xmm10, xmm6
    cmp r8d, 20
    jne continue_test
    mov rdi, rax
continue_test:
    mov ecx, 0ABCDh
    cmp r13d,33
    jne shared_caption
    mov esi,7
    mov ebx,13
    mov eax,55
    mov dword ptr [rsp+68h],42
    jmp regular
shared_caption:
    cmp r13d,32
    jne regular
    mov qword ptr [rsp+100h],0
    mov r14d,8
    mov ebp,16
    mov eax,55
regular:
    mov [rsp], r11
    cmp r13d, 25
    je use_r8
    cmp r13d, 28
    je use_r8
    cmp r13d, 30
    jne jump_site
    mov r11,rdx
    jmp jump_site
use_r8:
    mov r8,rdx
jump_site:
    jmp qword ptr [rsp]
done:
    mov r8d, r13d
    cmp r8d,33
    jne shared_result
    cmp eax,42
    jne finish
    xor eax,eax
    cmp ebx,13
    jne finish
    cmp esi,7
    jne finish
    cmp qword ptr [rsp+40h],55
    jne finish
    mov eax,[rsp+48h]
    shl eax,8
    or eax,[rsp+38h]
    jmp finish
shared_result:
    cmp r8d,32
    jne other
    xor eax,eax
    cmp qword ptr [rsp+40h],55
    jne finish
    cmp rdx,rdi
    jne finish
    mov eax,[rsp+48h]
    shl eax,8
    or eax,[rsp+38h]
    jmp finish
other:
    cmp r8d, 31
    je got_count
    cmp r8d, 28
    jb earlier
    movd eax, xmm1
    jmp finish
earlier:
    cmp r8d, 21
    jae got_quality
    cmp r8d, 12
    jb below_service
    movd eax, xmm5
    jmp finish
below_service:
    cmp r8d, 2
    jb got_quality
    cmp r8d, 5
    jb got_count
    je got_workers
    cmp r8d, 6
    je got_educated
    cmp r8d, 7
    je got_ratio
    cmp r8d, 10
    jb got_workers
    je got_educated
    jmp got_count
got_ratio:
    movd eax, xmm6
    jmp finish
got_quality:
    movd eax, xmm0
    jmp finish
got_count:
    mov eax, ecx
    jmp finish
got_workers:
    mov eax, r12d
    jmp finish
got_educated:
    mov eax, r15d
finish:
    movaps xmm6, [rsp+0A0h]
    movaps xmm10, [rsp+70h]
    movaps xmm12, [rsp+80h]
    mov rbp,[rsp+90h]
    add rsp,110h
    pop r13
    pop r14
    pop r15
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
mbf_test_people ENDP
END
