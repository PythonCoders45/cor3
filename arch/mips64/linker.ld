ENTRY(_start)

SECTIONS
{
    . = 0xFFFFFFFF80100000;

    PROVIDE(kernel_start = .);

    .text ALIGN(4K) :
    {
        KEEP(*(.multiboot))
        *(.text .text.*)
    }

    .rodata ALIGN(4K) :
    {
        *(.rodata .rodata.*)
    }

    .data ALIGN(4K) :
    {
        *(.data .data.*)
    }

    .bss ALIGN(4K) :
    {
        PROVIDE(bss_start = .);
        *(COMMON)
        *(.bss .bss.*)
        PROVIDE(bss_end = .);
        *(.stack)
    }

    . = ALIGN(4K);
    PROVIDE(kernel_end = .);

    /DISCARD/ :
    {
        *(.comment)
        *(.eh_frame)
        *(.note.*)
    }
}
