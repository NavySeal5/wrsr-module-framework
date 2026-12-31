OPTION CASEMAP:NONE
EXTERN mbf_power_request:PROC
EXTERN mbf_power_next:QWORD
EXTERN mbf_living_next:QWORD
.code
; The original power function is a leaf. Some callers reuse R11 after the call.
; Keep all volatile registers and the caller's flags, except the selected scalar.
save_state MACRO
    lea rsp, [rsp-0D0h]
    mov [rsp+20h], rax
    mov [rsp+28h], rcx
    mov [rsp+30h], rdx
    mov [rsp+38h], r8
    mov [rsp+40h], r9
    mov [rsp+48h], r10
    mov [rsp+50h], r11
    pushfq
    pop rax
    mov [rsp+58h], rax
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
    push qword ptr [rsp+58h]
    popfq
    lea rsp, [rsp+0D0h]
ENDM

power_site MACRO symbol, idx
symbol PROC
    lea rsp, [rsp-8]
    save_state
    mov rcx, rdx
    mov edx, idx
    call mbf_power_request
    movss dword ptr [rsp+90h], xmm0
    restore_state
    lea rsp, [rsp+8]
    jmp qword ptr [mbf_power_next+8*idx]
symbol ENDP
ENDM
power_site mbf_power_0, 0
power_site mbf_power_1, 1
power_site mbf_power_2, 2
power_site mbf_power_3, 3
power_site mbf_power_4, 4
power_site mbf_power_5, 5
power_site mbf_power_6, 6
power_site mbf_power_7, 7
power_site mbf_power_8, 8
power_site mbf_power_9, 9
power_site mbf_power_10, 10
power_site mbf_power_11, 11
power_site mbf_power_12, 12
power_site mbf_power_13, 13
power_site mbf_power_14, 14
power_site mbf_power_15, 15
power_site mbf_power_16, 16
power_site mbf_power_17, 17
power_site mbf_power_18, 18
power_site mbf_power_19, 19
power_site mbf_power_20, 20
power_site mbf_power_21, 21
power_site mbf_power_22, 22
power_site mbf_power_23, 23
power_site mbf_power_24, 24
power_site mbf_power_25, 25
power_site mbf_power_26, 26
power_site mbf_power_27, 27
power_site mbf_power_28, 28
power_site mbf_power_29, 29
power_site mbf_power_30, 30

; At both sites RDI is the building. The continuation multiplies the local time
; by the shared worker coefficient. The following JLE uses the original flags.
mbf_living_worker PROC
    save_state
    mov rcx,rdi
    mov edx,31
    movss xmm2,xmm7
    call mbf_power_request
    movss xmm7,xmm0
    restore_state
    jmp qword ptr [mbf_living_next]
mbf_living_worker ENDP
mbf_living_customer PROC
    save_state
    mov rcx,rdi
    mov edx,31
    movss xmm2,xmm1
    call mbf_power_request
    movss dword ptr [rsp+80h],xmm0
    restore_state
    jmp qword ptr [mbf_living_next+8]
mbf_living_customer ENDP
.const
PUBLIC mbf_power_entries
mbf_power_entries LABEL QWORD
    dq mbf_power_0
    dq mbf_power_1
    dq mbf_power_2
    dq mbf_power_3
    dq mbf_power_4
    dq mbf_power_5
    dq mbf_power_6
    dq mbf_power_7
    dq mbf_power_8
    dq mbf_power_9
    dq mbf_power_10
    dq mbf_power_11
    dq mbf_power_12
    dq mbf_power_13
    dq mbf_power_14
    dq mbf_power_15
    dq mbf_power_16
    dq mbf_power_17
    dq mbf_power_18
    dq mbf_power_19
    dq mbf_power_20
    dq mbf_power_21
    dq mbf_power_22
    dq mbf_power_23
    dq mbf_power_24
    dq mbf_power_25
    dq mbf_power_26
    dq mbf_power_27
    dq mbf_power_28
    dq mbf_power_29
    dq mbf_power_30
END
