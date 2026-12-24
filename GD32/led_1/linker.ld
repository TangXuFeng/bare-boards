OUTPUT_ARCH("riscv")
ENTRY(_start)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 4M
    RAM   (rwx) : ORIGIN = 0x20008000, LENGTH = 320K
}

__stack_size = 4K;

SECTIONS
{
    .text :
    {
        KEEP(*(.init))
        KEEP(*(.text.start))
        *(.text .text.*)
        *(.rodata .rodata.*)
        *(.srodata .srodata.*)
        . = ALIGN(4);
        _etext = .;
    } > FLASH

    .data :
    {
        . = ALIGN(4);
        _data_start = .;
        *(.data .data.*)
        *(.sdata .sdata.*)
        . = ALIGN(4);
        _data_end = .;
    } > RAM AT > FLASH

    _data_load_addr = LOADADDR(.data);

    /* RISC-V GP 松弛寻址基准（±2KB 覆盖 sdata/sbss 起始区） */
    __global_pointer$ = MIN(_data_start + 0x800, MAX(_data_end - 0x800, _data_start));

    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        _bss_start = .;
        *(.bss .bss.*)
        *(.sbss .sbss.*)
        *(COMMON)
        . = ALIGN(4);
        _bss_end = .;
    } > RAM

    .stack (NOLOAD) :
    {
        . = ALIGN(16);
        _stack_bottom = .;
        . += __stack_size;
        . = ALIGN(16);
        _stack_top = .;
    } > RAM

    _end = .;
}
