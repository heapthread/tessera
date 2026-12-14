/* ARM11 payload: loaded at start of AXIWRAM; stack below the exception-vector page. */
OUTPUT_ARCH(arm)
ENTRY(_start)
MEMORY { RAM (rwx) : ORIGIN = 0x1FF80000, LENGTH = 0x00060000 }
SECTIONS {
    .text : { *(.text.start) *(.text*) } > RAM
    .rodata : { *(.rodata*) } > RAM
    .data : { *(.data*) } > RAM
    .bss (NOLOAD) : { . = ALIGN(4); __bss_start = .; *(.bss*) *(COMMON) . = ALIGN(4); __bss_end = .; } > RAM
    __stack_top = 0x1FFF0000;
    /DISCARD/ : { *(.ARM.exidx*) *(.comment) *(.note*) }
}
