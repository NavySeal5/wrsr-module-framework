OPTION CASEMAP:NONE
EXTERN mbf_people_limit:PROC
EXTERN mbf_people_residence:PROC
EXTERN mbf_housing_resume:QWORD
INCLUDE people_frame.inc

.code
; Immigration uses the definition. Searches use the live candidate.
; Keep the store in RAX and return the limit in ECX for the game comparison.
places MACRO labelName, idx, building, source, field
labelName PROC
    save_state
    mov rcx, building
    mov rax, [source+field]
    mov [rsp+20h], rax
    cvttss2si edx, dword ptr [rax+8Ch]
    stmxcsr [rsp+60h]
    mov r8d, 2
    call mbf_people_limit
    mov eax, eax
    mov [rsp+28h], rax
    restore_state
    release_frame
    jmp qword ptr [mbf_housing_resume+8*idx]
labelName ENDP
ENDM
places mbf_housing_usd, 0, r12, rax, 3A8h
places mbf_housing_usd_confirm, 1, r12, rsi, 3A8h
places mbf_housing_rub, 2, r12, rdi, 3A8h
places mbf_housing_rub_a, 3, r12, rdi, 3A8h
places mbf_housing_rub_b, 4, r12, rdi, 3A8h
places mbf_housing_expert, 5, r12, rdi, 3A8h
places mbf_housing_expert_confirm, 6, r12, rdi, 3A8h
places mbf_housing_local_a, 7, rax, rax, 970h
places mbf_housing_local_b, 8, rax, rax, 970h
places mbf_housing_world_a, 9, rax, rax, 970h
places mbf_housing_world_b, 10, rax, rax, 970h

read_capacity MACRO building
    save_state
    mov rcx, building
    movss xmm1, dword ptr [rax+8Ch]
    call mbf_people_residence
    movss dword ptr [rsp+68h], xmm0
    restore_state
ENDM

mbf_housing_gate PROC
    mov rax, [rdx+970h]
    movd xmm0, ebx
    cvtdq2ps xmm0, xmm0
    read_capacity rdx
    comiss xmm0, dword ptr [rsp+68h]
    release_frame
    jmp qword ptr [mbf_housing_resume+8*11]
mbf_housing_gate ENDP

mbf_housing_move PROC
    mov rcx, rdi
    mov byte ptr [rsp+20h], 1
    read_capacity rdx
    movss xmm1, dword ptr [rsp+68h]
    release_frame
    jmp qword ptr [mbf_housing_resume+8*12]
mbf_housing_move ENDP

free_places MACRO labelName, idx, building, occupants
labelName PROC
    mov rax, [building+970h]
    movd xmm0, occupants
    cvtdq2ps xmm0, xmm0
    read_capacity building
    movss xmm1, dword ptr [rsp+68h]
    release_frame
    jmp qword ptr [mbf_housing_resume+8*idx]
labelName ENDP
ENDM
free_places mbf_housing_demolish, 13, r8, edx
free_places mbf_housing_display, 14, r10, r8d

mbf_housing_create PROC
    mov rax, [rdi+970h]
    read_capacity rdi
    mulss xmm0, dword ptr [rsp+68h]
    release_frame
    jmp qword ptr [mbf_housing_resume+8*15]
mbf_housing_create ENDP
END
