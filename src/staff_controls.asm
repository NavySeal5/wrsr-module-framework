OPTION CASEMAP:NONE
EXTERN mbf_staff_resume:QWORD
EXTERN mbf_staff_done:QWORD
EXTERN mbf_staff_change:PROC
.code
INCLUDE people_frame.inc

; R12 points to the site. On normal buildings leave EDI's site cap
; untouched. No trampoline executes a relocated relative branch.
staff_click MACRO idx, delta
    LOCAL native
    save_state
    mov rcx,r12
    mov edx,idx
    mov r8d,delta
    mov r9d,edi
    call mbf_staff_change
    cmp rax,-1
    je native
    IF idx LT 2
        mov dword ptr [r12+0DECh],eax
    ENDIF
    shr rax,32
    mov dword ptr [r12+0DF0h],eax
    restore_all
    IF idx EQ 3
        mov ebx,dword ptr [rsp+54h]
    ENDIF
    jmp qword ptr [mbf_staff_done+idx*8]
native:
    restore_all
ENDM

mbf_staff_less PROC
    staff_click 0,edi
    sub dword ptr [r12+0DECh],edi
    jns worker_positive
    mov dword ptr [r12+0DECh],0
worker_positive:
    jmp qword ptr [mbf_staff_resume]
mbf_staff_less ENDP
mbf_staff_more PROC
    staff_click 1,esi
    add dword ptr [r12+0DECh],esi
    cmp dword ptr [r12+0DECh],edi
    jmp qword ptr [mbf_staff_resume+8]
mbf_staff_more ENDP
mbf_staff_special_less PROC
    staff_click 2,edi
    sub dword ptr [r12+0DF0h],edi
    jns expert_positive
    mov dword ptr [r12+0DF0h],0
expert_positive:
    jmp qword ptr [mbf_staff_resume+16]
mbf_staff_special_less ENDP
mbf_staff_special_more PROC
    staff_click 3,edi
    add dword ptr [r12+0DF0h],edi
    mov rax,qword ptr [rsp+68h]
    mov eax,dword ptr [rax+0A20h]
    jmp qword ptr [mbf_staff_resume+24]
mbf_staff_special_more ENDP
END
