@ ARM11 exception vectors and entry paths. Every IRQ/SVC/abort path builds the same 17-word "frame" on the thread's SVC stack:
@   [0] sp slot (banked user sp; unused for SVC-mode frames)   [1] lr slot (banked user lr / SVC lr)
@   [2..14] r0..r12   [15] pc (resume address)   [16] cpsr
@ so the scheduler can switch threads by switching stack pointers (kernel/ctx.S: ctx_restore). Frame size is 68 bytes.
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
    .macro SAVE_FRAME                   @ in SVC mode with pc/cpsr already pushed (srsdb)
    stmfd sp!, {r0-r12}
    sub   sp, sp, #8
    ldr   r0, [sp, #(8 + 13*4 + 4)]     @ saved cpsr
    and   r0, r0, #0x1f
    cmp   r0, #0x10
    bne   1f
    stmia sp, {sp, lr}^                 @ interrupted user mode: store user sp, lr
    b     2f
1:  str   lr, [sp, #4]                  @ interrupted SVC mode: store its lr
2:
    .endm

h_irq:
    sub   lr, lr, #4
    srsdb sp!, #0x13                    @ push lr_irq (resume pc) and spsr_irq on the SVC stack
    cps   #0x13
    SAVE_FRAME
    mov   r4, sp
    cps   #0x12                         @ run the C part on the IRQ stack
    mov   r0, r4
    bl    sched_irq                     @ r0 = frame sp to resume (maybe another thread's)
    mov   r4, r0
    cps   #0x13
    mov   sp, r4
    b     ctx_restore

h_svc:
    srsdb sp!, #0x13                    @ pc = instruction after svc, cpsr = caller's
    SAVE_FRAME
    ldr   r0, [sp, #(8 + 13*4 + 4)]
    and   r0, r0, #0x1f
    cmp   r0, #0x10
    bne   svc_from_kernel               @ svc is for user threads only
    mov   r0, sp
    cpsie i
    bl    syscall_c
    cpsid i
    b     ctx_restore
svc_from_kernel:
    mov   r0, #2
    ldr   r1, [sp, #(8 + 13*4)]
    mov   r2, #0
    mov   r3, #0
    bl    kpanic_exc

@ aborts: registers go on the abort-mode stack so a kernel stack overflow can still be reported
    .macro ABORT_ENTRY type, adj
    sub   lr, lr, #\adj
    stmfd sp!, {r0-r12, lr}             @ [1..13]=r0-r12  [14]=pc
    mrs   r1, spsr
    stmfd sp!, {r1}                     @ [0]=spsr
    mov   r0, #\type
    bl    dbg_abort_entry               @ progress marker only (r0-r12 are saved)
    mov   r1, sp
    mov   r0, #\type
    bl    fault_c                       @ returns the frame sp to resume (user-mode faults only; kernel faults panic)
    mov   r4, r0
    cps   #0x13
    mov   sp, r4
    b     ctx_restore
    .endm
h_undef: ABORT_ENTRY 1, 4
h_pabt:  ABORT_ENTRY 3, 4
h_dabt:  ABORT_ENTRY 4, 8
h_reset:
    mov   r0, #0
    b     exc
h_rsvd:
    mov   r0, #5
    b     exc
h_fiq:
    mov   r0, #7
exc:
    mov   r1, lr
    mov   r2, #0
    mov   r3, #0
    bl    kpanic_exc
3:  b     3b
