; E820 map in conventional RAM. Publish only a complete list.
    mov es, ax
    mov ss, ax
    mov sp, 0x7c00
    mov word [0x4ffc], 0
    mov di, 0x5000
    xor ebx, ebx
.ram_next:
    mov edx, 0x534d4150
    mov eax, 0xe820
    mov ecx, 20
    int 0x15
    jc .ram_done
    cmp eax, 0x534d4150
    jne .ram_fail
    cmp ecx, 20
    jb .ram_fail
    add di, 20
    test ebx, ebx
    jz .ram_done
    cmp di, 0x5a00
    jb .ram_next
.ram_fail:
    mov di, 0x5000
.ram_done:
    sub di, 0x5000
    mov [0x4ffc], di
    xor ax, ax
    cld
