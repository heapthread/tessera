/* Shared by arm11.ld (3DS) and arm11_qemu.ld. Every region the MMU treats differently starts on a 4 KiB page (kernel/vm.c). */
SECTIONS {
    .text : ALIGN(4096) { __text_start = .; *(.text.start) *(.text*) . = ALIGN(4096); __text_end = .; } > RAM
    .vectors : ALIGN(4096) { __vectors_start = .; KEEP(*(.vectors)) . = ALIGN(4096); __vectors_end = .; } > RAM
    .utext : ALIGN(4096) { __utext_start = .; KEEP(*(.utext*)) . = ALIGN(4096); __utext_end = .; } > RAM
    .rodata : ALIGN(4096) { __ro_start = .; *(.rodata*) . = ALIGN(4096); __ro_end = .; } > RAM
    .udata : ALIGN(4096) { __udata_start = .; KEEP(*(.udata*)) . = ALIGN(4096); __udata_end = .; } > RAM
    .data : ALIGN(4096) { __data_start = .; *(.data*) } > RAM
    .bss (NOLOAD) : { . = ALIGN(4); __bss_start = .; *(.bss*) *(COMMON) . = ALIGN(4); __bss_end = .; . = ALIGN(4096); __kimg_end = .; } > RAM
    /DISCARD/ : { *(.ARM.exidx*) *(.comment) *(.note*) *(.ARM.attributes) }
}
ASSERT(__kimg_end <= ORIGIN(RAM) + LENGTH(RAM), "ARM11 image does not fit its region")
