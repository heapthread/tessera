/* Linker script for Tessera user apps (position independent, loaded by kernel/app.c). Three page-aligned segments:
 * text (R+X), read-only data and relocation tables (R), data + bss (R+W). No segment shares a page with another. */
ENTRY(_start)
PHDRS {
    text PT_LOAD FLAGS(5);
    rodata PT_LOAD FLAGS(4);
    data PT_LOAD FLAGS(6);
    dynamic PT_DYNAMIC FLAGS(6);
}
SECTIONS {
    . = 0;
    .text : ALIGN(4096) { *(.text.start) *(.text*) } :text
    .rodata : ALIGN(4096) { *(.rodata*) } :rodata
    .rel.dyn : { *(.rel.dyn) *(.rel.*) } :rodata
    .dynsym : { *(.dynsym) } :rodata
    .dynstr : { *(.dynstr) } :rodata
    .hash : { *(.hash) } :rodata
    .data : ALIGN(4096) { *(.data.rel.ro*) *(.got*) *(.igot*) *(.data*) } :data
    .dynamic : { *(.dynamic) } :data :dynamic
    .bss (NOLOAD) : { *(.bss*) *(COMMON) . = ALIGN(4); } :data
    /DISCARD/ : { *(.ARM.exidx*) *(.comment) *(.note*) *(.ARM.attributes) *(.interp) *(.gnu.hash) }
}
