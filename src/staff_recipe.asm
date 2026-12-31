OPTION CASEMAP:NONE
EXTERN mbf_recipe_resume:QWORD
EXTERN mbf_recipe_skip:QWORD
EXTERN mbf_recipe_contribution:QWORD
EXTERN mbf_recipe_selected:PROC
EXTERN mbf_recipe_cap:PROC
.code
; Each entry is inside an aligned Win64 frame. Preserve volatile registers,
; floating point control and replay the comparisons. Reserve the low 32 bytes for the call.
save_state MACRO
    lea rsp, [rsp-0D0h]
    mov [rsp+20h], rax
    mov [rsp+28h], rcx
    mov [rsp+30h], rdx
    mov [rsp+38h], r8
    mov [rsp+40h], r9
    mov [rsp+48h], r10
    mov [rsp+50h], r11
    stmxcsr [rsp+60h]
    movaps [rsp+70h], xmm0
    movaps [rsp+80h], xmm1
    movaps [rsp+90h], xmm2
    movaps [rsp+0A0h], xmm3
    movaps [rsp+0B0h], xmm4
    movaps [rsp+0C0h], xmm5
ENDM
restore_state MACRO
    movaps xmm0, [rsp+70h]
    movaps xmm1, [rsp+80h]
    movaps xmm2, [rsp+90h]
    movaps xmm3, [rsp+0A0h]
    movaps xmm4, [rsp+0B0h]
    movaps xmm5, [rsp+0C0h]
    ldmxcsr [rsp+60h]
    mov rax, [rsp+20h]
    mov rcx, [rsp+28h]
    mov rdx, [rsp+30h]
    mov r8, [rsp+38h]
    mov r9, [rsp+40h]
    mov r10, [rsp+48h]
    mov r11, [rsp+50h]
    lea rsp, [rsp+0D0h]
ENDM



; Recreate the original signed comparison. The restore sequence preserves flags.
check_role MACRO index,building,roleOffset,role,countReg,person
    LOCAL skip_worker
    save_state
    mov rcx, building
    mov edx, [building+roleOffset]
    mov r8d, role
    call mbf_recipe_selected
    cmp countReg,eax
    restore_state
    IF index EQ 8
        jae skip_worker
    ELSE
        jge skip_worker
    ENDIF
    mov rdx,person
    IF (index EQ 6) OR (index EQ 7)
        mov rcx,r12
    ELSEIF index NE 1
        call qword ptr [mbf_recipe_contribution]
    ENDIF
    jmp qword ptr [mbf_recipe_resume+8*index]
skip_worker:
    jmp qword ptr [mbf_recipe_skip+8*index]
ENDM

mbf_recipe_regular PROC
    check_role 0,rbx,0DECh,0,r15d,rdi
mbf_recipe_regular ENDP
mbf_recipe_educated PROC
    check_role 1,rbx,0DF0h,1,r12d,rdi
mbf_recipe_educated ENDP
mbf_recipe_regular_alt PROC
    check_role 2,r13,0DECh,0,esi,rbx
mbf_recipe_regular_alt ENDP
mbf_recipe_educated_alt PROC
    check_role 3,r13,0DF0h,1,r14d,rbx
mbf_recipe_educated_alt ENDP

; Consult the adjusted bound only for work above the native ceiling.
mbf_recipe_ceiling PROC
    comiss xmm6,xmm14
    jbe normal
    save_state
    mov rcx,rbx
    movaps xmm1,xmm14
    call mbf_recipe_cap
    movaps xmm1,xmm14
    movss xmm1,xmm0
    movaps [rsp+70h],xmm1
    restore_state
    comiss xmm6,xmm0
    ja finished
normal:
    movaps xmm0,xmm6
finished:
    jmp qword ptr [mbf_recipe_resume+32]
mbf_recipe_ceiling ENDP

mbf_recipe_ceiling_alt PROC
    comiss xmm15,xmm14
    jbe next_step
    save_state
    mov rcx,r13
    movaps xmm1,xmm14
    call mbf_recipe_cap
    comiss xmm15,xmm0
    jbe keep_work
    movaps xmm15,xmm14
    movss xmm15,xmm0
keep_work:
    restore_state
next_step:
    movss xmm3,dword ptr [rax+9C0h]
    jmp qword ptr [mbf_recipe_resume+40]
mbf_recipe_ceiling_alt ENDP

mbf_treatment_regular PROC
    check_role 6,r13,0DECh,0,esi,r13
mbf_treatment_regular ENDP
mbf_treatment_educated PROC
    check_role 7,r13,0DF0h,1,r14d,r13
mbf_treatment_educated ENDP
mbf_well_regular PROC
    check_role 8,rsi,0DECh,0,edi,rbx
mbf_well_regular ENDP

; The alternate branches apply a minimum contribution from the selected
; worker count. Use the same selection as the loop and preserve flags.
worker_ratio MACRO index,destination
    pushfq
    lea rsp, [rsp-8]
    save_state
    mov rcx,r13
    mov edx,[r13+0DECh]
    xor r8d,r8d
    call mbf_recipe_selected
    movd xmm0,eax
    movaps [rsp+70h],xmm0
    restore_state
    lea rsp, [rsp+8]
    popfq
    cvtdq2ps destination,xmm0
    movd xmm0,esi
    jmp qword ptr [mbf_recipe_resume+8*index]
ENDM
mbf_treatment_ratio PROC
    worker_ratio 9,xmm11
mbf_treatment_ratio ENDP
mbf_plant_ratio PROC
    worker_ratio 10,xmm2
mbf_plant_ratio ENDP
END
