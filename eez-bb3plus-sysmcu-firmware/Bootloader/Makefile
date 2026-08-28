# SYSMCU bootloader. Needs arm-none-eabi-gcc and make in PATH, e.g. from
# STM32CubeIDE: plugins/*gnu-tools-for-stm32*/tools/bin and plugins/*make*/tools/bin

PREFIX ?= arm-none-eabi-
CC = $(PREFIX)gcc
OBJCOPY = $(PREFIX)objcopy
SIZE = $(PREFIX)size

BUILD = build
TARGET = $(BUILD)/bootloader

CFLAGS = -mcpu=cortex-m0plus -mthumb -Os -g3 -std=gnu11 \
	-ffreestanding -fno-tree-loop-distribute-patterns \
	-ffunction-sections -fdata-sections \
	-Wall -Wextra \
	-DSTM32G071xx \
	-I../Core/Inc \
	-I../Drivers/CMSIS/Device/ST/STM32G0xx/Include \
	-I../Drivers/CMSIS/Include

LDFLAGS = -mcpu=cortex-m0plus -mthumb -nostdlib -Wl,--gc-sections \
	-T bootloader.ld -Wl,-Map=$(TARGET).map -lgcc

all: $(TARGET).elf $(TARGET).bin $(TARGET).hex

$(BUILD):
	mkdir -p $(BUILD)

$(TARGET).elf: main.c ../Core/Inc/fw_layout.h ../Core/Inc/board_rev.h bootloader.ld | $(BUILD)
	$(CC) $(CFLAGS) main.c $(LDFLAGS) -o $@
	$(SIZE) $@

$(TARGET).bin: $(TARGET).elf
	$(OBJCOPY) -O binary $< $@

$(TARGET).hex: $(TARGET).elf
	$(OBJCOPY) -O ihex $< $@

clean:
	rm -rf $(BUILD)

.PHONY: all clean
