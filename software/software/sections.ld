ENTRY(entry)
OUTPUT_FORMAT("elf32-littleriscv")

SECTIONS {
	. = 0x00000000;
	.text : {
		KEEP(*(bootentry))
		main.o (.text)
		*(.text*)
		*(text_end)
	}
	etext = .;
	_etext = .;
	. = 0x00100000;
    .rodata : {
		*(EXCLUDE_FILE (helix_*.o) .rodata*)
	}
	.data : {
		*(.data)
	}
	edata = .;
	_data = .;
	.bss : {
	_bss_start = .;
		*(.bss*)
		*(.sbss*)
		*(.scommon)
	}
	_stack_top = ALIGN(1024);
	. = _stack_top + 1024;
	_stack_pointer = .;
	end = .;
	_end = .;
	_heap_start = ALIGN(1024);

	/* imem is 256 KiB. data BRAM is 128 KiB; reserve its top 4 KiB for
	   the hardware initial stack at 0x00120000. */
	ASSERT(etext <= 0x00040000, "256 KiB instruction BRAM overflow")
	ASSERT(_stack_top <= 0x0011f000, "128 KiB data BRAM overflow or stack below 4 KiB")

	/* Large MP3 tables and work buffers live in DDR2, not the 128 KiB BRAM. */
	. = 0x17100000;
	.mp3_bss (NOLOAD) : {
		*(.mp3_bss)
			*(.ddr_bss)
	}
	. = 0x17000000;
	.mp3_rodata : {
		helix_*.o(.rodata*)
	}
}
