; Single-CPU transition page. The only supervisor mappings visible in a
; client CR3 are the entry code and the private gateway data region.
bits 64
section .paging nobits align=4096
global exchange, gate_top, kernel_map, saved_idt, guest_idt
kernel_map: resq 1
kernel_sp: resq 1
user_sp: resq 1
saved_idt: resb 10
guest_idt: resb 10
alignb 16
kernel_fp: resb 512
resb 4096
exchange: resq 22
gate_top:
section .text
global trap_addresses,sys_entry,abi_step
abi_step:
    push rbp
    push rbx
    push r12
    push r13
    push r14
    push r15
    mov [kernel_sp],rsp
    mov rax,cr3
    mov [kernel_map],rax
    sidt [saved_idt]
    lidt [guest_idt]
    fxsave64 [kernel_fp]
    fxrstor64 [rsi]
    mov rsp,exchange
    mov cr3,rdi
    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rbp
    pop rdi
    pop rsi
    pop rdx
    pop rcx
    pop rbx
    pop rax
    add rsp,16
    iretq
sys_entry:
    mov [user_sp],rsp
    mov rsp,gate_top
    push 0x1b
    push qword [user_sp]
    push r11
    push 0x23
    push rcx
    push 0
    push 256
    jmp back
%assign v 0
%rep 33
trap%+v:
%if v!=8 && v!=10 && v!=11 && v!=12 && v!=13 && v!=14 && v!=17 && v!=21 && v!=29 && v!=30
    push 0
%endif
    push v
    jmp back
%assign v v+1
%endrep
back:
    cld
    push rax
    push rbx
    push rcx
    push rdx
    push rsi
    push rdi
    push rbp
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15
    mov rax,[kernel_map]
    mov cr3,rax
    lidt [saved_idt]
    mov rsp,[kernel_sp]
    ; The caller stores the active FP buffer in gate_fp.
    mov rax,[gate_fp]
    fxsave64 [rax]
    fxrstor64 [kernel_fp]
    mov ax,16
    mov ds,ax
    mov es,ax
    mov ss,ax
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret
section .rodata
trap_addresses:
%assign v 0
%rep 33
    dq trap%+v
%assign v v+1
%endrep
section .bss
global gate_fp
gate_fp: resq 1
section .note.GNU-stack noalloc noexec nowrite progbits
