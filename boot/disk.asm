; Native BIOS disk loader. The installer only targets primary-master IDE.
org 0x7c00
bits 16
cli
cld
in al, 0x92
or al, 2
out 0x92, al
xor ax, ax
mov ds, ax
%include "boot/ram.inc"
lgdt [gdtr]
mov eax, cr0
or eax, 1
mov cr0, eax
jmp 8:protected

bits 32
protected:
mov ax, 16
mov ds, ax
mov es, ax
mov ss, ax
mov esp, 0x7c00
mov edi, 0x100000
mov ebx, 1
.next:
mov dx, 0x1f6
mov al, 0xe0
out dx, al
mov dx, 0x1f2
mov al, 1
out dx, al
inc dx
mov eax, ebx
out dx, al
inc dx
mov al, ah
out dx, al
inc dx
shr eax, 16
out dx, al
mov dx, 0x1f7
mov al, 0x20
out dx, al
mov ecx, 0x1000000
.wait:
in al, dx
test al, 0x80
jnz .busy
test al, 0x21
jnz .error
test al, 8
jnz .read
.busy:
loop .wait
.error:
mov dword [0xb8000], 0x4f214f45
hlt
jmp .error
.read:
mov dx, 0x1f0
mov ecx, 256
rep insw
inc ebx
cmp ebx, [sectors]
jbe .next
jmp 0x101000
align 8
gdt: dq 0, 0x00cf9a000000ffff, 0x00cf92000000ffff
gdtr: dw gdtr-gdt-1
dd gdt
times 432-($-$$) db 0
db 'OBNATIVE'
sectors: dd 0
times 510-($-$$) db 0
dw 0xaa55
