OPTION CASEMAP:NONE
EXTERN mbf_service_staff_limit:PROC
EXTERN mbf_service_staff_resume:QWORD
EXTERN mbf_service_staff_skip:QWORD
EXTERN mbf_service_staff_contribution:QWORD
INCLUDE people_frame.inc

.code
; Actual attendance is already counted. Only compare the contribution index.
service_limit MACRO labelName, idx, building, counter, person, reject, role
    LOCAL skip_worker
labelName PROC
    save_state
    mov rcx, building
    mov edx, [building+0DECh+4*role]
    mov r8d, role
    call mbf_service_staff_limit
    mov [rsp+68h], eax
    restore_state
    cmp counter, dword ptr [rsp+68h]
    release_frame
    reject skip_worker
    IF idx EQ 5
        ; This school tests a second object before it evaluates the teacher.
        test r13, r13
    ELSE
        mov rdx, person
        ; The two long branches resume at the game's own call.
        IF (idx NE 8) AND (idx NE 10)
            call qword ptr [mbf_service_staff_contribution]
        ENDIF
    ENDIF
    jmp qword ptr [mbf_service_staff_resume+idx*8]
skip_worker:
    jmp qword ptr [mbf_service_staff_skip+idx*8]
labelName ENDP
ENDM

service_limit mbf_service_staff_18aab0, 0, r14, edi, rbx, jae, 0
service_limit mbf_service_staff_18b72d, 1, rbx, edi, rsi, jae, 0
service_limit mbf_service_staff_196309, 2, rdi, r14d, rbx, jge, 0
service_limit mbf_service_staff_196429, 3, rdi, r15d, rbx, jge, 1
service_limit mbf_service_staff_196b1c, 4, rdi, r14d, rbx, jge, 0
service_limit mbf_service_staff_196c59, 5, rdi, r15d, rbx, jge, 1
service_limit mbf_service_staff_19759a, 6, rdi, ebp, rbx, jge, 0
service_limit mbf_service_staff_19771a, 7, rdi, r14d, rbx, jge, 1
service_limit mbf_service_staff_198131, 8, rsi, r14d, rbx, jge, 0
service_limit mbf_service_staff_199032, 9, r14, r15d, rbx, jge, 1
service_limit mbf_service_staff_19986c, 10, rsi, r14d, rbx, jge, 0
service_limit mbf_service_staff_19c3bc, 11, rbx, esi, rdi, jae, 0
service_limit mbf_service_staff_19cb6c, 12, rbx, esi, rdi, jae, 0
service_limit mbf_service_staff_19d76d, 13, rbx, esi, rdi, jae, 0
service_limit mbf_service_staff_19e51d, 14, rbx, esi, rdi, jae, 0
service_limit mbf_service_staff_1ed8ae, 15, r14, esi, rbx, jge, 0
END
