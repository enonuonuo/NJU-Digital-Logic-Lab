ENTRY(tcc_payload_entry)
OUTPUT_FORMAT("elf32-littleriscv")

SECTIONS
{
    . = 0x15800000;
    .text :
    {
        *(.text.entry)
        *(.text.startup)
        *(.text*)
    }

    . = ALIGN(16);
    .rodata :
    {
        *(.rodata*)
        *(.srodata*)
    }

    . = ALIGN(16);
    .data :
    {
        _data_start = .;
        *(.data*)
        *(.sdata*)
        _data_end = .;
    }

    . = ALIGN(16);
    __global_pointer$ = . + 0x800;
    .bss (NOLOAD) :
    {
        _bss_start = .;
        *(.bss*)
        *(.sbss*)
        *(COMMON)
        . = ALIGN(16);
        _bss_end = .;
    }

    . = ALIGN(16);
    end = .;
    _end = .;

    _heap_start = 0x15c00000;
    _heap_end = 0x15ef0000;
    tcc_payload_stack_top = 0x15f00000;

    /* The data snapshot fits between the 64 KiB stack and the MP3 buffers. */
    ASSERT(_data_end - _data_start <= 0x00100000,
           "TCC data exceeds its 1 MiB snapshot region")
    ASSERT(_end <= _heap_start, "TCC payload exceeds its 4 MiB DDR region")

    /DISCARD/ :
    {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }
}
