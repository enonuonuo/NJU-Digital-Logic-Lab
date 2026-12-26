ENTRY(entry)
OUTPUT_FORMAT("elf32-littleriscv")
SECTIONS
{
    . = 0x00000000;
    .text : {
        KEEP(*(bootentry))
        *(.text.entry)
        *(.text*)
    }
    . = 0x00100000;
    .rodata : { *(.rodata*) }
    .data : { *(.data*) *(.sdata*) }
    _bss_start = .;
    .bss : { *(.bss*) *(.sbss*) *(COMMON) }
    _bss_end = .;
    . = 0x00110000;
    . = ALIGN(16);
    _stack_top = .;
    . = 0x11000000;
    .test_wav : { *(.test_wav) }
    ASSERT(_stack_top <= 0x00110000, "audio CPU test exceeds its data memory")
}
