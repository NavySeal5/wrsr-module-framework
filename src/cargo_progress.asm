option casemap:none
EXTERN mbf_factor_step:PROC
EXTERN mbf_initial_resume:QWORD
EXTERN mbf_powered_resume:QWORD
EXTERN mbf_direct:QWORD
EXTERN mbf_cabin_resume:QWORD
INCLUDE people_frame.inc

.const
one REAL4 1.0
.code

; Keep the factor local. Restore all volatile state except the register
; written by the original MOVSS. Its memory form clears the upper lanes.
adjust MACRO path,reg
    save_state
    mov rcx,[rsp+130h]
    lea rsp,[rsp-30h]
    mov rdx,[rbp+3D0h]
    xor eax,eax
    mov [rsp+20h],rax
    mov [rsp+28h],rax
    IF (path EQ 0) OR (path EQ 13)
        mov rax,[rbp-68h]
        mov [rsp+20h],rax
        mov [rsp+28h],r14
    ELSEIF path EQ 1
        lea rax,[rdx+3B8h]
        mov [rsp+20h],rax
        mov [rsp+28h],rsi
    ENDIF
    mov r8d,path
    movss xmm3,reg
    call mbf_factor_step
    lea rsp,[rsp+30h]
    IFIDNI <reg>,<xmm0>
        movss dword ptr [rsp+70h],xmm0
    ELSEIFIDNI <reg>,<xmm1>
        movss dword ptr [rsp+80h],xmm0
    ELSEIFIDNI <reg>,<xmm2>
        movss dword ptr [rsp+90h],xmm0
    ELSE
        movss reg,xmm0
    ENDIF
    restore_all
ENDM

; Path 0 also loads the constant 1. Path 1 has a bypass before the read.
; The other sites include COMISS and the conditional jump.
station MACRO idx,base,field,reg,unit,reload,interp,product
    LOCAL bypass
mbf_initial_&idx PROC
    IF idx EQ 1
        test bl,bl
        jne bypass
    ENDIF
    movss reg,dword ptr [base+field]
    adjust idx,reg
    IF idx EQ 0
        movss xmm7,one
    ELSEIF idx NE 1
        comiss reg,unit
        jbe bypass
    ENDIF
    jmp qword ptr [mbf_initial_resume+8*idx]
bypass:
    jmp qword ptr [mbf_direct+8*idx]
mbf_initial_&idx ENDP

mbf_powered_&idx PROC
    movss interp,dword ptr [reload+field]
    adjust idx,interp
    subss interp,unit
    IFIDNI <product>,<xmm0>
        mulss xmm0,interp
    ELSE
        mulss interp,xmm0
    ENDIF
    ; The original ADDSS and the transfer calculation follow this jump.
    jmp qword ptr [mbf_powered_resume+8*idx]
mbf_powered_&idx ENDP
ENDM

; Ordinary goods, water or sewage, mixed waste, then four object loads and three unloads.
station 0,rcx,0A34h,xmm0,xmm7,rax,xmm1,xmm1
station 1,rcx,0A38h,xmm0,xmm7,rax,xmm1,xmm0
station 2,rcx,0A34h,xmm0,xmm9,rax,xmm1,xmm1
station 3,rax,0A38h,xmm0,xmm13,rax,xmm1,xmm1
station 4,rcx,0A34h,xmm0,xmm8,rax,xmm1,xmm1
station 5,rax,0A38h,xmm1,xmm13,rax,xmm1,xmm1
station 6,rax,0A34h,xmm2,xmm10,rax,xmm2,xmm2
station 7,rax,0A34h,xmm2,xmm10,rax,xmm2,xmm2
station 8,rax,0A34h,xmm0,xmm10,rax,xmm1,xmm1
station 9,rax,0A34h,xmm0,xmm10,rax,xmm1,xmm1
station 10,rax,0A38h,xmm1,xmm9,rax,xmm1,xmm0
station 11,rax,0A38h,xmm1,xmm9,rax,xmm1,xmm0
station 12,rax,0A38h,xmm1,xmm13,rbx,xmm1,xmm0

mbf_cabin_load PROC
    movaps xmm8,xmm0
    mulss xmm8,xmm14
    mov rcx,[rbp+3D0h]
    adjust 13,xmm8
    jmp qword ptr [mbf_cabin_resume]
mbf_cabin_load ENDP

.const
PUBLIC mbf_initial_entries, mbf_powered_entries
mbf_initial_entries LABEL QWORD
    DQ mbf_initial_0
    DQ mbf_initial_1
    DQ mbf_initial_2
    DQ mbf_initial_3
    DQ mbf_initial_4
    DQ mbf_initial_5
    DQ mbf_initial_6
    DQ mbf_initial_7
    DQ mbf_initial_8
    DQ mbf_initial_9
    DQ mbf_initial_10
    DQ mbf_initial_11
    DQ mbf_initial_12
mbf_powered_entries LABEL QWORD
    DQ mbf_powered_0
    DQ mbf_powered_1
    DQ mbf_powered_2
    DQ mbf_powered_3
    DQ mbf_powered_4
    DQ mbf_powered_5
    DQ mbf_powered_6
    DQ mbf_powered_7
    DQ mbf_powered_8
    DQ mbf_powered_9
    DQ mbf_powered_10
    DQ mbf_powered_11
    DQ mbf_powered_12
END
