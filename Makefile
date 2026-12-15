# Tessera build. Needs arm-none-eabi-gcc (devkitARM's works too: make PREFIX=arm-none-eabi-)
# and python3 (for tools/mkfirm.py; no third-party packages).
PREFIX ?= arm-none-eabi-
CC := $(PREFIX)gcc
OBJCOPY := $(PREFIX)objcopy

B := build
COMMON := -std=c17 -Os -Wall -Wextra -Werror -ffreestanding -fno-builtin -fno-stack-protector \
          -nostdlib -fno-tree-loop-distribute-patterns -ffunction-sections -fdata-sections -Iinclude
A9  := -mcpu=arm946e-s -marm $(COMMON)
A11 := -mcpu=mpcore -marm -mfloat-abi=soft -mno-unaligned-access $(COMMON)

ARM9_ADDR  := 0x08000000
ARM11_ADDR := 0x1FF80000

all: $(B)/tessera.firm

ARM9_SRC  := boot/arm9_start.S boot/arm9_vectors.S arm9/main.c arm9/irq.c arm9/timer.c arm9/i2c.c arm9/spi.c arm9/svc.c arm9/sdmmc.c \
             drivers/pxi.c drivers/cache.c drivers/crt.c shared/ring.c shared/parse.c
ARM11_SRC := boot/arm11_start.S boot/arm11_vectors.S arm11/main.c arm11/sdui.c shared/fat.c arm9/i2c.c arm9/spi.c arm11/mmu.c arm11/gic.c arm11/timer.c \
             drivers/fb.c drivers/pxi.c drivers/cache.c drivers/crt.c shared/ring.c shared/parse.c ui/text.c

$(B)/arm9.elf: $(ARM9_SRC) arm9/arm9.ld
	$(CC) $(A9) -DTESSERA_ARM9 -Ishared -T arm9/arm9.ld -Wl,--gc-sections -o $@ $(ARM9_SRC)

$(B)/arm11.elf: $(ARM11_SRC) arm11/arm11.ld
	$(CC) $(A11) -DTESSERA_ARM11 -Ishared -T arm11/arm11.ld -Wl,--gc-sections -o $@ $(ARM11_SRC)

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
	cc -std=c11 -O2 -Wall -Wextra -pthread -Iinclude -Ishared -o $(B)/ring_test tests/ring_test.c shared/ring.c && $(B)/ring_test
	cc -std=c17 -O2 -Wall -Wextra -Ishared -o $(B)/parse_test tests/parse_test.c shared/parse.c && $(B)/parse_test
	sh tests/mkimg.sh $(B)/test.img && cc -std=c17 -O2 -Wall -Wextra -Ishared -o $(B)/fat_test tests/fat_test.c shared/fat.c && $(B)/fat_test $(B)/test.img
	@sh tests/mkimg_exfat.sh $(B)/test_exfat.img; rc=$$?; if [ $$rc = 0 ]; then $(B)/fat_test $(B)/test_exfat.img exfat; elif [ $$rc = 77 ]; then echo 'exFAT host test SKIPPED (no fuse/loop here)'; else exit $$rc; fi

clean:
	rm -f $(B)/*.elf $(B)/*.bin $(B)/*.firm $(B)/fb_test $(B)/ring_test $(B)/parse_test $(B)/fat_test $(B)/test.img $(B)/test_exfat.img

.PHONY: all check clean
