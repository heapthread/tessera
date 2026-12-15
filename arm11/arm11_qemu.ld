/* Kernel self-test image for QEMU realview-eb-mpcore (RAM at 0). */
OUTPUT_ARCH(arm)
ENTRY(_start)
MEMORY { RAM (rwx) : ORIGIN = 0x00100000, LENGTH = 0x00060000 }
__stack_top = 0x00170000;
__irq_stack_top = 0x0016C000;
__abt_stack_top = 0x0016B000;
__und_stack_top = 0x0016A000;
INCLUDE arm11/sections.ld
