default: all

RISCV_PREFIX ?= riscv-none-elf-
RISCV_GCC ?= $(RISCV_PREFIX)gcc
GCC_WARNS := -Wall -Wextra -Wconversion -pedantic -Wcast-qual -Wcast-align -Wwrite-strings
DEPFLAGS := -MMD -MP
RISCV_GCC_OPTS ?= -O2 -ffreestanding -fno-builtin -static -march=rv32im -mabi=ilp32 -mcmodel=medany -fvisibility=hidden -Tsections.ld -nostdlib -nolibc -nostartfiles ${GCC_WARNS}
RISCV_OBJDUMP ?= $(RISCV_PREFIX)objdump --disassemble-all --disassemble-zeroes --section=.text --section=.text.startup --section=.text.init --section=.data
RISCV_OBJCOPY ?= $(RISCV_PREFIX)objcopy -O verilog --remove-section=.mp3_rodata --remove-section=.mp3_bss
RISCV_HEXGEN ?= 'BEGIN{output=0;}{ gsub("\r","",$$(NF)); if ($$1 ~/@/) {if ($$1 ~/@00000000/) {output=code;} else {output=1- code;}; gsub("@","0x",$$1); addr=strtonum($$1); if (output==1) {printf "@%08x\n",(addr%262144)/4;}} else {if (output==1) { for(i=1;i<NF;i+=4) print $$(i+3)$$(i+2)$$(i+1)$$i;}}}'
RISCV_COEGEN ?= 'BEGIN{printf "memory_initialization_radix=16;\n memory_initialization_vector=\n"; addr=0;} { gsub("\r","",$$(NF)); if ($$1 ~/@/) {gsub("@","0x",$$1);temp=strtonum($$1);for(;addr<temp;addr++){print "00000000,";}} else {printf "%s,\n", $$1; addr=addr+1;}} END{print "0;\n";}'

SRCS := $(wildcard  *.c)
HELIX_DIR := ../../third_party/libhelix-mp3
HELIX_TOP := mp3dec mp3tabs
HELIX_REAL := bitstream dct32 dequant dqchan huffman hufftabs imdct polyphase scalfact stproc subband trigtabs
HELIX_OBJS := $(addprefix helix_,$(addsuffix .o,$(HELIX_TOP) $(HELIX_REAL)))
OBJS := $(SRCS:.c=.o) $(HELIX_OBJS)
HELIX_INCLUDES := -I$(HELIX_DIR)/pub -I$(HELIX_DIR)/real
HELIX_GCC_OPTS := $(filter-out -Wconversion -Wcast-qual -Wcast-align -Wwrite-strings -pedantic,$(RISCV_GCC_OPTS)) $(HELIX_INCLUDES)
EXEC := main

-include $(OBJS:.o=.d)

.c.o:
	$(RISCV_GCC) -c $(DEPFLAGS) $(RISCV_GCC_OPTS)  $< -o $@

mp3.o: mp3.c
	$(RISCV_GCC) -c $(DEPFLAGS) $(RISCV_GCC_OPTS) $(HELIX_INCLUDES) $< -o $@

helix_buffers.o: helix_buffers.c
	$(RISCV_GCC) -c $(DEPFLAGS) $(RISCV_GCC_OPTS) $(HELIX_INCLUDES) $< -o $@

helix_%.o: $(HELIX_DIR)/%.c
	$(RISCV_GCC) -c $(DEPFLAGS) $(HELIX_GCC_OPTS) $< -o $@

helix_%.o: $(HELIX_DIR)/real/%.c
	$(RISCV_GCC) -c $(DEPFLAGS) $(HELIX_GCC_OPTS) $< -o $@

${EXEC}.elf : $(OBJS)
	${RISCV_GCC}  ${RISCV_GCC_OPTS} -Wl,-Map,${EXEC}.map -e entry $(OBJS) -o $@
	${RISCV_OBJDUMP} ${EXEC}.elf > ${EXEC}.dump

${EXEC}.tmp: ${EXEC}.elf
	$(RISCV_OBJCOPY) $<  $@

${EXEC}.hex: ${EXEC}.tmp
	gawk -v code=1 $(RISCV_HEXGEN) $< > $@
	gawk -v code=0 $(RISCV_HEXGEN) $< > ${EXEC}_d.hex

${EXEC}.coe: ${EXEC}.hex
	gawk  ${RISCV_COEGEN} $< > $@
	gawk  ${RISCV_COEGEN} ${EXEC}_d.hex > ${EXEC}_d.coe

mp3_tables.bin: ${EXEC}.elf
	$(RISCV_PREFIX)objcopy -O binary --only-section=.mp3_rodata $< $@

.PHONY: all clean 

all: ${EXEC}.coe mp3_tables.bin

clean:
	rm -f *.o
	rm -f *.d
	rm -f *.dump
	rm -f *.tmp
	rm -f *.elf
	rm -f *.hex
	rm -f *.coe
	rm -f mp3_tables.bin
