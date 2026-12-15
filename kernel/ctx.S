@ Context switch primitives. Frame layout: see boot/arm11_vectors.S (17 words, 68 bytes, sp points at the sp slot).
    .text
    .arm
    .global ctx_restore
ctx_restore:                            @ SVC mode, IRQs masked, sp = frame to resume
    ldr   r0, [sp, #(8 + 13*4 + 4)]
    and   r0, r0, #0x1f
    cmp   r0, #0x10
    bne   1f
    ldmia sp, {sp, lr}^                 @ user mode: reload user sp, lr
    nop
    b     2f
1:  ldr   lr, [sp, #4]
2:  add   sp, sp, #8
    ldmfd sp!, {r0-r12}
    rfeia sp!                           @ pops pc and cpsr: leaves SVC stack at the top of the thread's kernel stack

@ void k_switch(void): voluntary switch from kernel (SVC) mode, called with IRQs masked. Returns (to the caller) when
@ this thread is scheduled again, with the caller's cpsr restored.
    .global k_switch
k_switch:
    mrs   ip, cpsr
    stmfd sp!, {ip}                     @ [16] cpsr
    stmfd sp!, {lr}                     @ [15] pc = return address
    stmfd sp!, {r0-r12}
    sub   sp, sp, #8
    str   lr, [sp, #4]
    mov   r0, sp
    bl    sched_switch_c                @ returns the next thread's frame sp
    mov   sp, r0
    b     ctx_restore

@ void k_first(uint32_t *frame): leave the boot context for good, resuming the frame (used if the boot context is not a thread)
    .global k_first
k_first:
    mov   sp, r0
    b     ctx_restore
