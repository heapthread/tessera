/* ARM9 payload: loaded at start of ARM9 RAM (see docs/memory-map.md). */
OUTPUT_ARCH(arm)
ENTRY(_start)
MEMORY { RAM (rwx) : ORIGIN = 0x08000000, LENGTH = 0x000F0000 }
SECTIONS {
    .text : { *(.text.start) *(.text*) } > RAM
    .rodata : { *(.rodata*) } > RAM
    .data : { *(.data*) } > RAM
    .bss (NOLOAD) : { . = ALIGN(4); __bss_start = .; *(.bss*) *(COMMON) . = ALIGN(4); __bss_end = .; } > RAM
    __stack_top = 0x08100000;
    /DISCARD/ : { *(.ARM.exidx*) *(.comment) *(.note*) }
}
