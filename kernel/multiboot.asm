; QEMU Multiboot v1 starts in 32-bit protected mode. Keep the 64-bit entry
; for other loaders. Identity map low RAM and 32-bit device BARs.
bits 32
section .multiboot progbits alloc noexec nowrite align=4
    dd 0x1badb002, 4, -(0x1badb002+4)
    times 5 dd 0
    dd 0, 1920, 1080, 32

section .text
global multiboot_start
extern _start
multiboot_start:
    cli
    cld
    mov dword [fb_info],0
    cmp eax,0x2badb002
    jne .bios
    mov dword [ram_size],0
    test dword [ebx],1 << 6
    jz .video
    mov esi,[ebx+48]
    mov edx,[ebx+44]
    mov edi,ram_map
.entry:
    cmp edx,24
    jb .video
    cmp edi,ram_map+20*128
    jae .invalid
    lodsd
    cmp eax,20
    jb .invalid
    sub edx,4
    sub edx,eax
    jc .invalid
    mov ecx,5
    rep movsd
    lea esi,[esi+eax-20]
    add dword [ram_size],20
    jmp .entry
.invalid:
    mov dword [ram_size],0
    jmp .nofb
.bios:
    movzx ecx,word [0x4ffc]
    cmp ecx,20*128
    ja .invalid
    mov [ram_size],ecx
    mov esi,0x5000
    mov edi,ram_map
    rep movsb
    jmp .nofb
.video:
    test dword [ebx], 1 << 12
    jz .nofb
    lea esi,[ebx + 88]
    mov edi,fb_info
    mov ecx,7
    rep movsd
.nofb:
    mov edi, tables
    xor eax, eax
    mov ecx, 6 * 4096 / 4
    rep stosd
    mov dword [tables], tables + 4096 + 3
    %assign i 0
    %rep 4
        mov dword [tables + 4096 + 8*i], tables + 8192 + 4096*i + 3
        %assign i i+1
    %endrep
    mov edi, tables+8192
    mov ecx, 2048
    mov eax, 0x83
.pages:
    stosd
    add edi, 4
    add eax, 0x200000
    loop .pages
    mov eax, tables
    mov cr3, eax
    mov eax, cr4
    or eax, (1 << 5) | (1 << 9) | (1 << 10)
    mov cr4, eax
    mov ecx, 0xc0000080
    rdmsr
    or eax, 1 << 8
    wrmsr
    lgdt [gdtr]
    mov eax, cr0
    and eax, ~12
    or eax, (1 << 31) | 2
    mov cr0, eax
    jmp 8:long_mode

bits 64
long_mode:
    fninit
    mov ax, 16
    mov ds, ax
    mov es, ax
    mov ss, ax
    jmp _start

section .rodata
align 8
gdt:
    ; Pre-set the accessed bits so loading a selector leaves the image
    ; byte-for-byte unchanged for the native installer.
    dq 0, 0x00af9b000000ffff, 0x00cf93000000ffff
gdtr:
    dw gdtr - gdt - 1
    dd gdt

section .paging nobits alloc noexec write align=4096
tables: resb 6*4096
global fb_info
fb_info: resb 28
global ram_map,ram_size
ram_size: resd 1
ram_map: resb 20*128
section .note.GNU-stack noalloc noexec nowrite progbits
