.DEFAULT_GOAL := all

RISCV_PREFIX ?= riscv-none-elf-
CC := $(RISCV_PREFIX)gcc
OBJCOPY := $(RISCV_PREFIX)objcopy
SIZE := $(RISCV_PREFIX)size

TCC_DIR := ../../resources/tcc-riscv32
TCC_BUILD := $(TCC_DIR)/build-rv32
MAIN_ELF := ../software/main.elf
PAYLOAD := tcc_payload

ARCH_FLAGS := -march=rv32im -mabi=ilp32 -mcmodel=medany
COMMON_FLAGS := $(ARCH_FLAGS) -O2 -ffreestanding -fno-builtin -fno-pie \
                -ffunction-sections -fdata-sections -fno-strict-aliasing -MMD -MP
CFLAGS := $(COMMON_FLAGS) -Wall -Wextra -Wno-unused-parameter
TCC_DEFINES := -Dmain=tcc_cli_main -DONE_SOURCE=1 \
               -DTCC_TARGET_RISCV32 -DTCC_RISCV_ilp32 \
               -DTCC_BAREMETAL -DCONFIG_TCC_STATIC -DCONFIG_TCC_SEMLOCK=0 \
               -DCONFIG_TCC_BCHECK=0 \
               -DCONFIG_TCC_BACKTRACE=0 -DCONFIG_TCCDIR=\"/tcc\"
TCC_INCLUDES := -I$(TCC_DIR) -I$(TCC_BUILD)
LDFLAGS := $(ARCH_FLAGS) -static -no-pie -nostdlib -nostartfiles \
           -Tpayload.ld -Wl,--gc-sections -Wl,-Map,$(PAYLOAD).map \
           -Wl,--just-symbols=$(abspath $(MAIN_ELF))

TCC_SOURCES := $(wildcard $(TCC_DIR)/*.c)
TCC_HEADERS := $(wildcard $(TCC_DIR)/*.h) $(TCC_BUILD)/config.h \
               $(TCC_BUILD)/tccdefs_.h

-include start.d payload.d syscalls.d tcc.d

.PHONY: all clean
all: $(PAYLOAD).bin
	$(SIZE) $(PAYLOAD).elf

start.o: start.S
	$(CC) $(ARCH_FLAGS) -MMD -MP -c $< -o $@

payload.o: payload.c
	$(CC) $(CFLAGS) -c $< -o $@

syscalls.o: syscalls.c
	$(CC) $(CFLAGS) -c $< -o $@

tcc.o: $(TCC_SOURCES) $(TCC_HEADERS)
	$(CC) $(COMMON_FLAGS) $(TCC_DEFINES) $(TCC_INCLUDES) \
	      -Wno-pointer-sign -Wno-sign-compare -Wno-unused-result \
	      -Wno-format-truncation -Wno-stringop-truncation \
	      -c $(TCC_DIR)/tcc.c -o $@

$(PAYLOAD).elf: start.o payload.o syscalls.o tcc.o $(MAIN_ELF) payload.ld
	@test -f "$(MAIN_ELF)" || \
		(echo "Build ../software/main.elf first."; false)
	$(CC) $(LDFLAGS) -o $@ start.o payload.o syscalls.o tcc.o \
	      -Wl,--start-group -lc -lm -lgcc -Wl,--end-group

$(PAYLOAD).bin: $(PAYLOAD).elf
	$(OBJCOPY) -O binary $< $@

clean:
	rm -f *.o *.d *.elf *.bin *.map
