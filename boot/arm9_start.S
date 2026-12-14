@ ARM9 entry stub (ARM946E-S). Entry address is set in the FIRM header.
    .section .text.start, "ax"
    .arm
    .global _start
_start:
    msr  cpsr_c, #0xD2              @ IRQ mode, IRQ+FIQ masked
    ldr  sp, =__irq_stack_top
    msr  cpsr_c, #0xD7              @ abort mode
    ldr  sp, =__abt_stack_top
    msr  cpsr_c, #0xDB              @ undefined mode
    ldr  sp, =__und_stack_top
    msr  cpsr_c, #0xD3              @ SVC mode
    ldr  sp, =__stack_top
    ldr  r0, =__bss_start
    ldr  r1, =__bss_end
    mov  r2, #0
1:  cmp  r0, r1
    strlo r2, [r0], #4
    blo  1b
    bl   arm9_main
2:  mov  r0, #0
    mcr  p15, 0, r0, c7, c0, 4      @ wait for interrupt (ARM9 idiom)
    b    2b
