/* OpenBerlyx Kernel Linker Script */

ENTRY(_start)

SECTIONS
{
    . = 0x100000;
    
    .multiboot : { KEEP(*(.multiboot)) }

    .text : ALIGN(4K)
    {
        *(.text .text.*)
    }
    
    .rodata : ALIGN(4K)
    {
        *(.rodata .rodata.*)
    }
    
    .data : ALIGN(4K)
    {
        data_start = .;
        *(.data .data.*)
        image_end = .;
    }
    
    .bss : ALIGN(4K)
    {
        bss_start = .;
        *(COMMON)
        *(.bss .bss.*)
        bss_end = .;
    }
    .paging (NOLOAD) : ALIGN(4K) { gateway_begin = .; *(.paging) gateway_end = .; }
    kernel_end = .;
    ASSERT(. <= 0x3b800000, "native build requires more than 952 MiB")
    ASSERT(image_end < 0x9000000, "kernel exceeds disk boot area")
    ASSERT(image_end - data_start <= 65536, "increase installer data snapshot")
    ASSERT(sys_entry < 0x1ff000, "user entry has to be in the first supervisor page")
    ASSERT(multiboot_start == 0x101000, "disk loader entry mismatch")
    /DISCARD/ : { *(.comment .eh_frame .note*) }
}
