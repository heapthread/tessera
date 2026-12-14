@ ARM11 entry stub (MPCore). Only core 0 continues; other cores park.
    .section .text.start, "ax"
    .arm
    .global _start
_start:
    cpsid aif                       @ mask all exceptions
    mrc  p15, 0, r0, c0, c0, 5      @ MPIDR
    ands r0, r0, #3
    bne  park
    msr  cpsr_c, #0xD2              @ IRQ mode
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
    bl   arm11_main
park:
    wfi
    b    park
