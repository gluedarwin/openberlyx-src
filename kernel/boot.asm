; OpenBerlyx Kernel Boot Assembly
; 64-bit entry point and early initialization

section .text
bits 64

global _start
extern kernel_main

_start:
    ; Clear direction flag
    cld
    
    ; Set up stack
    mov rsp, stack_top
    
    ; Clear BSS section
    mov rdi, bss_start
    mov rcx, bss_end
    sub rcx, rdi
    xor rax, rax
    rep stosb
    
    ; Call kernel main
    call kernel_main
    
    ; Halt if kernel_main returns
    cli
halt_loop:
    hlt
    jmp halt_loop

section .bss
align 16
stack_bottom:
    resb 131072 ; 128KB stack
stack_top:

; BSS section markers
extern bss_start
extern bss_end

section .note.GNU-stack noalloc noexec nowrite progbits

; Only IRQ0 is unmasked. Keep the wakeup handler free of C ABI assumptions.
section .text
global tick_irq
tick_irq:
    push rax
    mov al, 0x20
    out 0x20, al
    pop rax
    iretq

; Guard the probe against firmware and hypervisors trapping MSRs or VMXON.
; IRQs remain masked until the normal desktop idle loop.
global virt_insn, virt_gp, virt_ud
virt_insn:
    mov r8,rdx
    mov ecx,esi
    test edi,edi
    jz .read
    cmp edi,2
    je .control
    cmp edi,3
    je .enter
    mov eax,[r8]
    mov edx,[r8+4]
    wrmsr
    jmp .ok
.control:
    mov rax,[r8]
    mov cr4,rax
    jmp .ok
.enter:
    vmxon [r8]
    jbe .fail
    jmp .ok
.read:
    rdmsr
    mov [r8],eax
    mov [r8+4],edx
.ok:
    xor eax,eax
    ret
.fail:
    mov eax,1
    ret
virt_gp:
    add rsp,8
virt_ud:
    mov qword [rsp],virt_insn.fail
    iretq

; Cooperative kernel work. The caller and worker run on the same CPU,
; exclusively in kernel mode, at ordinary System V call boundaries.
section .text
global switch_stack
switch_stack:
    push rbp
    push rbx
    push r12
    push r13
    push r14
    push r15
    mov [rdi], rsp
    mov rsp, rsi
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret
