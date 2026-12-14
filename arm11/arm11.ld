/* ARM11 payload: loaded at start of AXIWRAM. Shared PXI region at 0x1FFE0000 (4 KiB), stacks below the vector page. */
OUTPUT_ARCH(arm)
ENTRY(_start)
MEMORY { RAM (rwx) : ORIGIN = 0x1FF80000, LENGTH = 0x00060000 }
SECTIONS {
    .text : { *(.text.start) *(.text*) } > RAM
    .vectors : ALIGN(4096) { KEEP(*(.vectors)) } > RAM
    .rodata : { *(.rodata*) } > RAM
    .data : { *(.data*) } > RAM
    .bss (NOLOAD) : { . = ALIGN(4); __bss_start = .; *(.bss*) *(COMMON) . = ALIGN(4); __bss_end = .; } > RAM
    __stack_top = 0x1FFF0000;
    __irq_stack_top = 0x1FFEC000;
    __abt_stack_top = 0x1FFEB000;
    __und_stack_top = 0x1FFEA000;
    /DISCARD/ : { *(.ARM.exidx*) *(.comment) *(.note*) }
}
