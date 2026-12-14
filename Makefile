# Tessera build. Needs arm-none-eabi-gcc (devkitARM's works too: make PREFIX=arm-none-eabi-)
# and python3 (for tools/mkfirm.py; no third-party packages).
PREFIX ?= arm-none-eabi-
CC := $(PREFIX)gcc
OBJCOPY := $(PREFIX)objcopy

B := build
COMMON := -std=c17 -Os -Wall -Wextra -Werror -ffreestanding -fno-builtin -fno-stack-protector \
          -nostdlib -ffunction-sections -fdata-sections -Iinclude
A9  := -mcpu=arm946e-s -marm $(COMMON)
A11 := -mcpu=mpcore -marm -mfloat-abi=soft $(COMMON)

ARM9_ADDR  := 0x08000000
ARM11_ADDR := 0x1FF80000

all: $(B)/tessera.firm

$(B)/arm9.elf: boot/arm9_start.S arm9/main.c arm9/arm9.ld
	$(CC) $(A9) -T arm9/arm9.ld -Wl,--gc-sections -o $@ boot/arm9_start.S arm9/main.c

$(B)/arm11.elf: boot/arm11_start.S arm11/main.c drivers/fb.c arm11/arm11.ld
	$(CC) $(A11) -T arm11/arm11.ld -Wl,--gc-sections -o $@ boot/arm11_start.S arm11/main.c drivers/fb.c

$(B)/%.bin: $(B)/%.elf
	$(OBJCOPY) -O binary $< $@

$(B)/tessera.firm: $(B)/arm9.bin $(B)/arm11.bin tools/mkfirm.py
	python3 tools/mkfirm.py --arm9 $(B)/arm9.bin --arm9-addr $(ARM9_ADDR) \
	  --arm9-entry $$($(PREFIX)nm $(B)/arm9.elf | awk '/ T _start$$/{print "0x"$$1}') \
	  --arm11 $(B)/arm11.bin --arm11-addr $(ARM11_ADDR) \
	  --arm11-entry $$($(PREFIX)nm $(B)/arm11.elf | awk '/ T _start$$/{print "0x"$$1}') -o $@

check: $(B)/tessera.firm
	python3 tools/check_firm.py $<
	cc -std=c17 -Wall -Wextra -Iinclude -o $(B)/fb_test tests/fb_test.c drivers/fb.c && $(B)/fb_test

clean:
	rm -f $(B)/*.elf $(B)/*.bin $(B)/*.firm $(B)/fb_test

.PHONY: all check clean
