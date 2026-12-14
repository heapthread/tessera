@ ARM11 exception vector page. mmu.c maps it at virtual address 0 (low vectors), so the literal loads stay in-page.
    .section .vectors, "ax"
    .arm
    .global vector_page
vector_page:
    ldr pc, [pc, #0x18]     @ 0x00 reset
    ldr pc, [pc, #0x18]     @ 0x04 undefined
    ldr pc, [pc, #0x18]     @ 0x08 svc
    ldr pc, [pc, #0x18]     @ 0x0C prefetch abort
    ldr pc, [pc, #0x18]     @ 0x10 data abort
    ldr pc, [pc, #0x18]     @ 0x14 reserved
    ldr pc, [pc, #0x18]     @ 0x18 irq
    ldr pc, [pc, #0x18]     @ 0x1C fiq
    .word h_reset, h_undef, h_svc, h_pabt, h_dabt, h_rsvd, h_irq, h_fiq

    .text
h_irq:
    sub  lr, lr, #4
    stmfd sp!, {r0-r5, r12, lr}
    bl   arm11_irq
    ldmfd sp!, {r0-r5, r12, pc}^
h_reset: mov r0, #0 ; b exc
h_undef: mov r0, #1 ; b exc
h_svc:   mov r0, #2 ; b exc
h_pabt:  mov r0, #3 ; b exc
h_dabt:  mov r0, #4 ; b exc
h_rsvd:  mov r0, #5 ; b exc
h_fiq:   mov r0, #7 ; b exc
exc:
    mov  r1, lr
    bl   arm11_fault                @ never returns
3:  b    3b
