CROSS_COMPILE ?= riscv64-unknown-elf-
CC      := $(CROSS_COMPILE)gcc
OBJCOPY := $(CROSS_COMPILE)objcopy
OBJDUMP := $(CROSS_COMPILE)objdump
SIZE    := $(CROSS_COMPILE)size

TARGET     := gd32vw553_led
RAM_TARGET := $(TARGET)_ram
BUILD_DIR  := build

LINKER     ?= linker.ld
RAM_LINKER ?= linker.ram.ld

ISP        ?= gd32_isp
PORT       ?= /dev/ttyUSB0
ADDR       ?= 0x08000000
RAM_ADDR   ?= 0x20008000
READ_LEN   ?= 4096
DUMP       := $(abspath $(BUILD_DIR)/readback.bin)

ARCH    := -march=rv32imafc_zicsr_zifencei -mabi=ilp32f
CFLAGS  := $(ARCH) -O2 -g -Wall -Wextra -ffreestanding -fno-builtin -nostdlib

SRCS_S := start.s
SRCS_C := main.c

.PHONY: all ram clean erase flash run disasm disasm-ram flash-ram run-ram read

all: $(BUILD_DIR)/$(TARGET).bin $(BUILD_DIR)/$(TARGET).hex
	$(SIZE) $(BUILD_DIR)/$(TARGET).elf

ram: $(BUILD_DIR)/$(RAM_TARGET).bin $(BUILD_DIR)/$(RAM_TARGET).hex
	$(SIZE) $(BUILD_DIR)/$(RAM_TARGET).elf

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

# 参数化生成构建规则：$(1)=目标前缀, $(2)=对象目录, $(3)=链接脚本
define BUILD_IMAGE_RULES
$(2)/%.o: %.s | $(BUILD_DIR) $(2)
	$$(CC) $$(CFLAGS) -c $$< -o $$@

$(2)/%.o: %.c | $(BUILD_DIR) $(2)
	$$(CC) $$(CFLAGS) -c $$< -o $$@

$(2):
	mkdir -p $$@

$(BUILD_DIR)/$(1).elf: $$(patsubst %.s,$(2)/%.o,$$(SRCS_S)) $$(patsubst %.c,$(2)/%.o,$$(SRCS_C)) $(3)
	$$(CC) $$(CFLAGS) $$(filter %.o,$$^) $$(ARCH) -T $(3) -nostdlib -Wl,-Map=$(BUILD_DIR)/$(1).map -o $$@
endef

$(eval $(call BUILD_IMAGE_RULES,$(TARGET),$(BUILD_DIR)/flash,$(LINKER)))
$(eval $(call BUILD_IMAGE_RULES,$(RAM_TARGET),$(BUILD_DIR)/ram,$(RAM_LINKER)))

# 统一生成 bin / hex / lst
$(BUILD_DIR)/%.bin: $(BUILD_DIR)/%.elf
	$(OBJCOPY) -O binary $< $@

$(BUILD_DIR)/%.hex: $(BUILD_DIR)/%.elf
	$(OBJCOPY) -O ihex $< $@

$(BUILD_DIR)/%.lst: $(BUILD_DIR)/%.elf
	$(OBJDUMP) -d -S $< > $@

disasm: $(BUILD_DIR)/$(TARGET).lst
disasm-ram: $(BUILD_DIR)/$(RAM_TARGET).lst

erase:
	@echo "gd32_isp has no standalone erase subcommand; use 'make flash' or run gd32_isp directly." >&2
	@false

flash: $(BUILD_DIR)/$(TARGET).bin
	$(ISP) write -device $(PORT) -addr $(ADDR) -file "$(abspath $<)" -erase

run:
	$(ISP) run -device $(PORT) -addr $(ADDR)

flash-ram: $(BUILD_DIR)/$(RAM_TARGET).bin
	$(ISP) write -device $(PORT) -addr $(RAM_ADDR) -file "$(abspath $<)"

run-ram: flash-ram
	$(ISP) run -device $(PORT) -addr $(RAM_ADDR)

clean:
	rm -rf $(BUILD_DIR)

read:
	$(ISP) read -device $(PORT) -addr $(ADDR) -len $(READ_LEN) -file "$(DUMP)"
