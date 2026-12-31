OPTION CASEMAP:NONE
EXTERN mbf_people_quality:PROC
EXTERN mbf_people_limit:PROC
EXTERN mbf_service_pair:PROC
EXTERN mbf_people_residence:PROC
EXTERN mbf_people_caption:PROC
EXTERN mbf_teacher_caption:PROC
EXTERN mbf_people_resume:QWORD
EXTERN mbf_people_constant:QWORD
EXTERN mbf_people_ui:QWORD

.code
; Each entry is inside an aligned Win64 frame. Preserve volatile registers,
; floating point control and flags. Reserve the low 32 bytes for the call.
INCLUDE people_frame.inc

quality MACRO site
    save_state
    mov rcx, site
    movss xmm1, dword ptr [rcx+0EB4h]
    call mbf_people_quality
    movd eax, xmm0
    movd xmm0, eax
    movaps [rsp+70h], xmm0
    restore_all
ENDM

mbf_people_sim PROC
    quality rdx
    push rax
    mov rax, mbf_people_constant
    movsd xmm3, qword ptr [rax]
    pop rax
    jmp qword ptr [mbf_people_resume]
mbf_people_sim ENDP
mbf_people_display PROC
    quality rsi
    mov rcx, mbf_people_ui
    jmp qword ptr [mbf_people_resume+8]
mbf_people_display ENDP

; The helper returns a positive count or keeps the exact original count.
vacancy MACRO index, siteReg
    mov rax, [siteReg+970h]
    cvttss2si ecx, dword ptr [rax+8Ch]
    save_state
    mov edx, ecx
    mov rcx, siteReg
    mov r8d, 2
    call mbf_people_limit
    mov eax, eax
    mov [rsp+28h], rax
    restore_all
    jmp qword ptr [mbf_people_resume+index*8]
ENDM
mbf_people_home_a PROC
    vacancy 2,r10
mbf_people_home_a ENDP
mbf_people_home_b PROC
    vacancy 3,r10
mbf_people_home_b ENDP
mbf_people_7a0e64 PROC
    vacancy 31,rsi
mbf_people_7a0e64 ENDP

; The game compares the occupant count with a float from the residence.
; Keep the count in its original register and clear the high lanes as MOVSS does.
housing MACRO siteReg, index, outputSlot
    save_state
    mov rcx, siteReg
    movss xmm1, dword ptr [rax+8Ch]
    call mbf_people_residence
    movd eax,xmm0
    movd xmm0,eax
    movaps [rsp+outputSlot],xmm0
    restore_all
    jmp qword ptr [mbf_people_resume+index*8]
ENDM

mbf_people_8769cb PROC
    mov rax,[r8+970h]
    movd xmm1,edx
    cvtdq2ps xmm1,xmm1
    housing r8,25,70h
mbf_people_8769cb ENDP
mbf_people_876a24 PROC
    mov rax,[r14+970h]
    movd xmm1,ebp
    cvtdq2ps xmm1,xmm1
    housing r14,26,70h
mbf_people_876a24 ENDP
mbf_people_876b8e PROC
    mov rax,[rdx+970h]
    movd xmm1,r8d
    cvtdq2ps xmm1,xmm1
    housing rdx,27,70h
mbf_people_876b8e ENDP
mbf_people_876d03 PROC
    mov rax,[r8+970h]
    movd xmm3,r9d
    cvtdq2ps xmm3,xmm3
    housing r8,28,80h
mbf_people_876d03 ENDP
mbf_people_876e13 PROC
    mov rax,[rdx+970h]
    movd xmm3,ecx
    housing rdx,29,80h
mbf_people_876e13 ENDP
mbf_people_877037 PROC
    mov rax,[r11+970h]
    movd xmm2,ebx
    cvtdq2ps xmm2,xmm2
    housing r11,30,80h
mbf_people_877037 ENDP

; Adjust only the two outgoing format arguments. EBP and R14D still
; contain the original limits when the game draws its controls.
mbf_people_label PROC
    save_state
    mov rcx,[rsp+1D0h]
    mov edx,r14d
    mov r8d,ebp
    ; Formatter frame C8h plus the D0h register save area.
    mov r9,[rsp+198h]
    call mbf_people_caption
    mov [rsp+108h],eax
    shr rax,32
    mov [rsp+118h],eax
    restore_all
    movaps xmm2,xmm10
    mov [rsp+40h],rax
    mov rdx,rdi
    jmp qword ptr [mbf_people_resume+32*8]
mbf_people_label ENDP

; The school passes the selected teachers in ESI and the design maximum in EBX.
; Keep both registers unchanged for subsequent native controls.
mbf_teacher_label PROC
    save_state
    mov rcx,r14
    mov edx,esi
    mov r8d,ebx
    call mbf_teacher_caption
    mov [rsp+108h],eax
    shr rax,32
    mov [rsp+118h],eax
    restore_all
    mov [rsp+40h],rax
    mov eax,[rsp+68h]
    jmp qword ptr [mbf_people_resume+33*8]
mbf_teacher_label ENDP

mbf_people_service PROC
    save_state
    mov rcx, rdi
    mov edx, [rax+0A24h]
    mov r8d, [rdi+0DECh]
    call mbf_service_pair
    mov [rsp+28h], rax
    restore_state
    ; Keep the original integer multiply, including its flags.
    imul ecx, dword ptr [rsp+2Ch]
    lea rsp, [rsp+0D0h]
    movd xmm0, ecx
    jmp qword ptr [mbf_people_resume+32]
mbf_people_service ENDP

staff MACRO memberOffset,categoryId,destReg
    save_state
    mov rcx, rbx
    mov edx, [rbx+memberOffset]
    mov r8d, categoryId
    call mbf_people_limit
    mov destReg, eax
    restore_all
ENDM
mbf_people_workers PROC
    staff 0DECh,0,r12d
    sub r12d, eax
    sub r12d, [rbx+0C44h]
    jmp qword ptr [mbf_people_resume+40]
mbf_people_workers ENDP
mbf_people_educated PROC
    staff 0DF0h,1,r15d
    sub r15d, eax
    sub r15d, [rbx+0C5Ch]
    jmp qword ptr [mbf_people_resume+48]
mbf_people_educated ENDP
mbf_people_ratio PROC
    save_state
    mov rcx, rbx
    mov edx, [rbx+0DECh]
    xor r8d, r8d
    call mbf_people_limit
    movd xmm0, eax
    movaps [rsp+70h], xmm0
    restore_all
    cvtdq2ps xmm0, xmm0
    divss xmm6, xmm0
    jmp qword ptr [mbf_people_resume+56]
mbf_people_ratio ENDP
; The station paths read the first storage record in the definition.
station_load MACRO source
    mov rax, [rax+3A8h]
    save_state
    mov rcx, source
    cvttss2si edx, dword ptr [rax+8Ch]
    mov r8d, 4
    call mbf_people_limit
ENDM
mbf_people_station_a PROC
    station_load rbx
    mov r12d, eax
    restore_all
    jmp qword ptr [mbf_people_resume+64]
mbf_people_station_a ENDP
mbf_people_station_b PROC
    station_load rdi
    mov r12d, eax
    restore_all
    jmp qword ptr [mbf_people_resume+72]
mbf_people_station_b ENDP
mbf_people_station_c PROC
    station_load rdi
    mov r15d, eax
    restore_all
    jmp qword ptr [mbf_people_resume+80]
mbf_people_station_c ENDP
mbf_people_station_d PROC
    station_load r14
    mov eax, eax
    mov [rsp+28h], rax
    restore_all
    jmp qword ptr [mbf_people_resume+88]
mbf_people_station_d ENDP
; Replace the service count in the same XMM register used by each caller.
; The game still computes staff ratios, utility penalties and occupancy.
service_count MACRO siteReg,defReg,resultOffset
    save_state
    mov rcx, siteReg
    mov edx, [defReg+0A24h]
    mov r8d, 3
    call mbf_people_limit
    movd xmm0, eax
    movaps [rsp+resultOffset], xmm0
    restore_all
ENDM
mbf_people_18abd4 PROC
    mov rax, [r14+318h]
    service_count r14,rax,0C0h
    jmp qword ptr [mbf_people_resume+96]
mbf_people_18abd4 ENDP
mbf_people_1982f7 PROC
    mov rax, [rsi+318h]
    service_count rsi,rax,0C0h
    jmp qword ptr [mbf_people_resume+104]
mbf_people_1982f7 ENDP
mbf_people_19918a PROC
    mov rax, [r14+318h]
    service_count r14,rax,0C0h
    jmp qword ptr [mbf_people_resume+112]
mbf_people_19918a ENDP
mbf_people_199a2f PROC
    mov rax, [rsi+318h]
    service_count rsi,rax,0C0h
    jmp qword ptr [mbf_people_resume+120]
mbf_people_199a2f ENDP
mbf_people_19d7ed PROC
    mov rax, [rbx+318h]
    service_count rbx,rax,0C0h
    jmp qword ptr [mbf_people_resume+128]
mbf_people_19d7ed ENDP
mbf_people_19e59d PROC
    mov rax, [rbx+318h]
    service_count rbx,rax,0C0h
    jmp qword ptr [mbf_people_resume+136]
mbf_people_19e59d ENDP
mbf_people_1eda05 PROC
    mov rax, [r14+318h]
    service_count r14,rax,0C0h
    jmp qword ptr [mbf_people_resume+144]
mbf_people_1eda05 ENDP
mbf_people_19cc8f PROC
    mov rdi, [rbx+318h]
    service_count rbx,rdi,0C0h
    jmp qword ptr [mbf_people_resume+152]
mbf_people_19cc8f ENDP
mbf_people_19c4ef PROC
    service_count rbx,rdi,0C0h
    movss xmm2, dword ptr [rdi+9C0h]
    jmp qword ptr [mbf_people_resume+160]
mbf_people_19c4ef ENDP
mbf_people_18b8c3 PROC
    mov rax, [rbx+318h]
    service_count rbx,rax,70h
    jmp qword ptr [mbf_people_resume+168]
mbf_people_18b8c3 ENDP
mbf_people_1965e3 PROC
    service_count rdi,rax,70h
    divss xmm12, xmm1
    cvtdq2ps xmm0, xmm0
    jmp qword ptr [mbf_people_resume+176]
mbf_people_1965e3 ENDP
mbf_people_196ea6 PROC
    service_count rdi,rax,70h
    divss xmm2, xmm1
    cvtdq2ps xmm0, xmm0
    jmp qword ptr [mbf_people_resume+184]
mbf_people_196ea6 ENDP
mbf_people_1978b1 PROC
    service_count rdi,rax,70h
    divss xmm10, xmm1
    cvtdq2ps xmm0, xmm0
    jmp qword ptr [mbf_people_resume+192]
mbf_people_1978b1 ENDP
END
