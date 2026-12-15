/* ARM11 payload: loaded at start of AXIWRAM (0x1FF80000..0x1FFE0000 for the image). Shared PXI region 0x1FFE0000 (4 KiB),
 * SD buffer 0x1FFE1000 (16 KiB), then exception stacks and the boot stack, all below the Luma vector page at 0x1FFF4000. */
OUTPUT_ARCH(arm)
ENTRY(_start)
MEMORY { RAM (rwx) : ORIGIN = 0x1FF80000, LENGTH = 0x00060000 }
__stack_top = 0x1FFF0000;
__irq_stack_top = 0x1FFEC000;
__abt_stack_top = 0x1FFEB000;
__und_stack_top = 0x1FFEA000;
INCLUDE arm11/sections.ld
