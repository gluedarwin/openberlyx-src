; Native, no-emulation El Torito BIOS loader. The ISO builder sets the
; boot information table. Copy from a 32 KiB bounce buffer above 1 MiB.
org 0x7c00
bits 16
jmp short start
times 8-($-$$) db 0
dd 0
lba: dd 0
length: dd 0
times 64-($-$$) db 0
start:
    jmp 0:real
real:
    cli
    xor ax,ax
    mov ss,ax
    mov sp,0x7c00
    mov ds,ax
    mov es,ax
    mov [drive],dl
%include "boot/ram.inc"
    in al,0x92
    or al,2
    out 0x92,al
    mov eax,[lba]
    inc eax
    mov [source],eax
    mov eax,[length]
    dec eax
    shr eax,11
    mov [remaining],eax
.read:
    mov eax,16
    cmp [remaining],eax
    jae .full
    mov ax,[remaining]
.full:
    mov [count],ax
    mov [chunk],ax
    mov si,packet
    mov dl,[drive]
    mov ah,0x42
    sti
    int 0x13
    jc error
    cli
    lgdt [gdtr]
    mov eax,cr0
    or eax,1
    mov cr0,eax
    jmp 8:copy
error:
    mov ax,0x0e45
    int 0x10
    cli
    hlt
    jmp error

bits 32
copy:
    mov ax,16
    mov ds,ax
    mov es,ax
    mov ss,ax
    mov edi,[dest]
    mov esi,0x10000
    movzx ecx,word [chunk]
    add [source],ecx
    sub [remaining],ecx
    shl ecx,9
    cld
    rep movsd
    mov [dest],edi
    cmp dword [remaining],0
    je 0x101000
    jmp 24:exit32
bits 16
exit32:
    mov ax,32
    mov ds,ax
    mov es,ax
    mov ss,ax
    mov eax,cr0
    and eax,~1
    mov cr0,eax
    jmp 0:resume
resume:
    xor ax,ax
    mov ds,ax
    mov es,ax
    mov ss,ax
    jmp real.read
align 8
gdt:
    dq 0,0x00cf9a000000ffff,0x00cf92000000ffff
    dq 0x00009a000000ffff,0x000092000000ffff
gdtr:
    dw gdtr-gdt-1
    dd gdt
align 4
packet:
    db 16,0
count: dw 0
    dw 0,0x1000
source: dq 0
dest: dd 0x100000
remaining: dd 0
chunk: dw 0
drive: db 0
times 2048-($-$$) db 0
