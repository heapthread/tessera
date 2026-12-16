# Tessera build. Needs arm-none-eabi-gcc (devkitARM's works too: make PREFIX=arm-none-eabi-)
# and python3 (for tools/mkfirm.py; no third-party packages).
PREFIX ?= arm-none-eabi-
CC := $(PREFIX)gcc
OBJCOPY := $(PREFIX)objcopy

B := build
COMMON := -std=c17 -Os -Wall -Wextra -Werror -ffreestanding -fno-builtin -fno-stack-protector \
          -nostdlib -fno-tree-loop-distribute-patterns -ffunction-sections -fdata-sections -Iinclude
A9  := -mcpu=arm946e-s -marm $(COMMON)
BUILD_ID := $(shell git rev-parse --short HEAD 2>/dev/null || echo nogit)$(shell git diff --quiet 2>/dev/null || echo +)
A11 := -mcpu=mpcore -marm -mfloat-abi=soft -mno-unaligned-access $(COMMON) -DBUILD_ID='"$(BUILD_ID)"'

HDRS := $(wildcard include/*.h include/hw/*.h kernel/*.h shared/*.h ui/*.h gfx/*.h arm9/*.h arm11/*.h)
ARM9_ADDR  := 0x08000000
ARM11_ADDR := 0x1FF80000

all: $(B)/tessera.firm

ARM9_SRC  := boot/arm9_start.S boot/arm9_vectors.S arm9/main.c arm9/irq.c arm9/timer.c arm9/i2c.c arm9/spi.c arm9/svc.c arm9/sdmmc.c \
             drivers/pxi.c drivers/cache.c drivers/crt.c shared/ring.c shared/parse.c
KERNEL_SRC := kernel/ctx.S kernel/vm.c kernel/palloc.c kernel/sched.c kernel/irq.c kernel/syscall.c kernel/usys.c kernel/app.c kernel/appout.c kernel/builtin.S shared/elf.c kernel/klog.c kernel/panic.c kernel/ktest.c kernel/pxi_hooks.c
ARM11_SRC := boot/arm11_start.S boot/arm11_vectors.S arm11/main.c arm11/sdui.c shared/fat.c arm9/i2c.c arm9/spi.c arm11/gic.c arm11/timer.c arm11/kmon.c arm11/khw.c $(KERNEL_SRC) \
             drivers/fb.c drivers/pxi.c drivers/cache.c drivers/crt.c shared/ring.c shared/parse.c ui/text.c \
             arm11/home.c arm11/sdfs.c arm11/launcher.c shared/apps.c gfx/gfx.c gfx/ui.c gfx/home_view.c gfx/font_data.c

# User apps (M6): position independent ELF, one translation unit each. build/apps/hello.elf is also embedded in the firm (kernel/builtin.S).
APPCC := -std=c17 -Os -marm -mcpu=mpcore -mfloat-abi=soft -mno-unaligned-access -ffreestanding -fno-builtin -fno-stack-protector -fPIE -nostdlib \
         -Wall -Wextra -Werror -Iapps
APPS := $(B)/apps/hello.elf $(B)/apps/testapp.elf
$(B)/apps/%.elf: apps/%.c apps/tessera.h apps/app.ld
	@mkdir -p $(B)/apps
	$(CC) $(APPCC) -c -o $(B)/apps/$*.o $<
	$(PREFIX)ld -pie --no-dynamic-linker -z max-page-size=4096 --build-id=none -T apps/app.ld -o $@ $(B)/apps/$*.o
apps: $(APPS)

$(B)/arm9.elf: $(ARM9_SRC) arm9/arm9.ld $(HDRS)
	$(CC) $(A9) -DTESSERA_ARM9 -Ishared -T arm9/arm9.ld -Wl,--gc-sections -o $@ $(ARM9_SRC)

$(B)/arm11.elf: $(ARM11_SRC) arm11/arm11.ld arm11/sections.ld $(HDRS) $(APPS)
	$(CC) $(A11) -DTESSERA_ARM11 -Ishared -T arm11/arm11.ld -Wl,--gc-sections -o $@ $(ARM11_SRC)

$(B)/%.bin: $(B)/%.elf
	$(OBJCOPY) -O binary $< $@

$(B)/tessera.firm: $(B)/arm9.bin $(B)/arm11.bin tools/mkfirm.py
	python3 tools/mkfirm.py --arm9 $(B)/arm9.bin --arm9-addr $(ARM9_ADDR) \
	  --arm9-entry $$($(PREFIX)nm $(B)/arm9.elf | awk '/ T _start$$/{print "0x"$$1}') \
	  --arm11 $(B)/arm11.bin --arm11-addr $(ARM11_ADDR) \
	  --arm11-entry $$($(PREFIX)nm $(B)/arm11.elf | awk '/ T _start$$/{print "0x"$$1}') -o $@

check: $(B)/tessera.firm $(APPS)
	python3 tools/check_firm.py $<
	cc -std=c17 -Wall -Wextra -Iinclude -o $(B)/fb_test tests/fb_test.c drivers/fb.c && $(B)/fb_test
	cc -std=c17 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Iinclude -Igfx -o $(B)/gfx_asan tests/gfx_test.c gfx/gfx.c gfx/ui.c gfx/home_view.c gfx/font_data.c gfx/selftest.c drivers/fb.c ui/text.c && $(B)/gfx_asan $(B)
	cc -std=c11 -O2 -Wall -Wextra -pthread -Iinclude -Ishared -o $(B)/ring_test tests/ring_test.c shared/ring.c && $(B)/ring_test
	cc -std=c17 -O2 -Wall -Wextra -Ishared -o $(B)/parse_test tests/parse_test.c shared/parse.c && $(B)/parse_test
	cc -std=c17 -O2 -Wall -Wextra -Ikernel -o $(B)/palloc_test tests/palloc_test.c kernel/palloc.c && $(B)/palloc_test
	cc -std=c17 -O2 -Wall -Wextra -Ikernel -o $(B)/vmdesc_test tests/vmdesc_test.c && $(B)/vmdesc_test
	cc -std=c17 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Ishared -Ikernel -o $(B)/elf_test tests/elf_test.c shared/elf.c kernel/appout.c && $(B)/elf_test $(B)/apps/hello.elf $(B)/apps/testapp.elf
	@if command -v qemu-system-arm >/dev/null; then $(MAKE) --no-print-directory qemu-test; else echo 'QEMU kernel test SKIPPED (no qemu-system-arm)'; fi
	sh tests/mkimg.sh $(B)/test.img && cc -std=c17 -O2 -Wall -Wextra -Ishared -o $(B)/fat_test tests/fat_test.c shared/fat.c && $(B)/fat_test $(B)/test.img
	sh tests/mkimg_apps.sh $(B)/test_apps.img $(B)/apps/hello.elf && cc -std=c17 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Ishared -o $(B)/apps_test tests/apps_test.c shared/apps.c shared/fat.c && $(B)/apps_test $(B)/test_apps.img
	@sh tests/mkimg_exfat.sh $(B)/test_exfat.img; rc=$$?; if [ $$rc = 0 ]; then $(B)/fat_test $(B)/test_exfat.img exfat; elif [ $$rc = 77 ]; then echo 'exFAT host test SKIPPED (no fuse/loop here)'; else exit $$rc; fi

# Kernel self-test on QEMU's ARM11 MPCore board (MMU permissions, preemption, syscalls). Needs qemu-system-arm.
QEMU_SRC := boot/arm11_start.S boot/arm11_vectors.S arm11/qemu_main.c arm11/gic.c arm11/timer.c $(filter-out kernel/pxi_hooks.c,$(KERNEL_SRC)) \
            drivers/cache.c drivers/crt.c shared/parse.c ui/text.c drivers/fb.c gfx/gfx.c gfx/ui.c gfx/home_view.c gfx/font_data.c gfx/selftest.c \
            arm11/launcher.c arm11/sdfs_qemu.c shared/apps.c shared/fat.c
$(B)/ktest.elf: $(QEMU_SRC) arm11/arm11_qemu.ld arm11/sections.ld $(HDRS) $(APPS)
	$(CC) $(A11) -DTESSERA_ARM11 -DTESSERA_QEMU -Ishared -Ikernel -T arm11/arm11_qemu.ld -Wl,--gc-sections -o $@ $(QEMU_SRC)

qemu-test: $(B)/ktest.elf
	timeout 120 qemu-system-arm -M realview-eb-mpcore -smp 1 -m 256M -display none -serial stdio -monitor none \
	  -semihosting-config enable=on,target=native -kernel $< | tee $(B)/ktest.log
	@grep -q 'RESULT: PASS' $(B)/ktest.log
	@cc -std=c17 -O1 -Wall -Wextra -Iinclude -Igfx -o $(B)/gfx_test tests/gfx_test.c gfx/gfx.c gfx/ui.c gfx/home_view.c gfx/font_data.c gfx/selftest.c drivers/fb.c ui/text.c && $(B)/gfx_test $(B) | grep GFXHASH > $(B)/gfx_host.hash
	@grep GFXHASH $(B)/ktest.log | tr -d '\r' | diff - $(B)/gfx_host.hash && echo 'gfx: ARM11 render matches host render'

clean:
	rm -rf $(B)/apps; rm -f $(B)/*.elf $(B)/*.bin $(B)/*.firm $(B)/fb_test $(B)/gfx_test $(B)/gfx_asan $(B)/gfx_host.hash $(B)/ring_test $(B)/parse_test $(B)/fat_test $(B)/palloc_test $(B)/vmdesc_test $(B)/ktest.elf $(B)/ktest.log $(B)/test.img $(B)/test_exfat.img

.PHONY: all check clean qemu-test apps
