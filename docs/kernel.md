# Kernel (M4): MMU protection and preemptive scheduler (ARM11)

Scope: ARM11 core 0 only (New 3DS extra cores stay parked in `wfi`). The ARM9 is unchanged: it stays the PXI I/O service CPU.

## Memory model (`kernel/vm.c`, `kernel/vmdesc.h`)
One address space, VA == PA, ARMv6 short descriptors with SCTLR.XP = 1 (v6 format: XN and APX available), domain 0 = *client* (so AP/XN are enforced; M1-M3 used manager and enforced nothing).

| Region | Mapping | Why |
|---|---|---|
| VA 0, one page | kernel RX (cached) = exception vector page | low vectors; a user NULL access faults |
| `0x10000000-0x17FFFFFF` MMIO, VRAM `0x18000000` (6 MiB), FCRAM `0x20000000` (128 MiB) | 1 MiB sections, kernel RW, XN, **strongly ordered** | exactly the semantics M1-M3 ran with on hardware |
| framebuffers | their 1 MiB sections are added at boot from the PDC registers | the bootloader may put them anywhere |
| image `.text` + vectors | kernel RX, cached (I-cache) | |
| image `.utext` | user RX (read-only for everyone) | user-mode code |
| image `.rodata` | kernel RO, XN | |
| image `.udata` | user RW, XN | data user threads may share |
| image `.data/.bss` | kernel RW, XN | |
| `0x1FFE0000-0x1FFF3FFF` | kernel RW, XN, strongly ordered | PXI shared region, SD buffer, exception stacks, boot stack |
| page pool `0x24000000`, 32 MiB (4096 on QEMU) | per page: kernel RW XN **write-back cached** by default; guard pages unmapped; user stacks user RW XN | thread stacks |
| everything else | unmapped: any access faults | e.g. ARM9 RAM, DSP memory, the rest of AXIWRAM |

The D-cache is only used for the pool; all device, shared and kernel-global memory stays strongly ordered. **Hold A while booting to turn the D-cache on** (default is OFF until proven on hardware; SCTLR.C = 0 makes the pool effectively uncached). The pool is pattern-tested with the MMU off before use; if FCRAM at that address is not usable the kernel panics with that message.
Linker script sections are 4 KiB aligned (`arm11/sections.ld`), so the image grows by padding (about 24 KiB).

Fault status codes checked by the self-test: `0xF` page permission, `0xD` section permission, `0x5` section translation, `0x7` page translation.

## Scheduler (`kernel/sched.c`)
- 8 priorities (7 highest, 0 idle), strict priority, round-robin among equals with a 10 ms slice, 1 ms tick from the ARM11 private timer. A higher-priority wake preempts immediately (also from IRQ).
- Up to 32 threads. Kernel threads run in SVC mode, user threads in USR mode with their own kernel stack (for exceptions/syscalls) and user stack.
- Thread stacks come from the page pool with an unmapped guard page below each. A kernel stack overflow is reported as `KERNEL STACK OVERFLOW (GUARD PAGE)`. Abort-mode has its own stack, so the report works.
- IRQ-off critical sections protect all kernel structures. Semaphores (priority ordered wait queue) and a mutex built on them. **No priority inheritance** (known limitation). `thread_join` returns the exit code and frees the thread; detached threads are reaped by the idle thread.
- Context frame, 17 words (68 bytes) on the thread's SVC stack, identical for IRQ, SVC, abort and voluntary switches: `[0]` user sp, `[1]` lr, `[2..14]` r0-r12, `[15]` pc, `[16]` cpsr (`boot/arm11_vectors.S`, `kernel/ctx.S`). Switching threads is switching the stack pointer and `rfe`.
- No VFP state is saved: the kernel is built soft-float and never enables VFP. M5 must add lazy VFP switching if it uses it.
- Single address space for now: no TTBR/ASID switch on context switch. M6 added the ELF loader without per-process address spaces (see docs/shell.md): apps are protected from the kernel, not from each other.

## User mode and faults
Syscalls: `svc #0`, number in r7, arguments r0-r3, result r0 (`kernel/usys.h`): exit, yield, sleep(ms), ticks, putc, getid. M6 adds `SYS_WRITE` (pointer + length, validated by `vm_user_ok`) and `SYS_KEYS`.
A data/prefetch/undefined exception from user mode kills that thread only (recorded: kind, address, status, pc; joiner gets exit code `0xFFFFFFF0|kind`) and scheduling continues. The same exception in kernel mode panics with a red screen (message, thread, pc, address, FSR) and sets the PXI sync byte to `0xEF`.
`PXI` calls are serialised by a mutex and yield while waiting (`kernel/pxi_hooks.c`), so threads can use the ARM9 services concurrently.

## Self-tests (`kernel/ktest.c`)
19 tests run on every boot (kernel thread, prio 5), results on screen. The same code runs on QEMU: `make qemu-test` boots the kernel on QEMU's `realview-eb-mpcore` (an ARM11 MPCore board, private region at 0x10100000) and prints PASS/FAIL on the UART. `make check` runs it when `qemu-system-arm` exists (CI installs it), plus host tests for the page allocator and the descriptor bit layout.
Tests: page allocator; syscalls (sleep accuracy); 9 user-mode faults (read kernel data, write own text, write kernel text, execute data (XN), execute kernel text, NULL read, unmapped read, MMIO write, stack overflow into guard page: each must kill only that thread with the expected status and address); 100 thread create/exit with zero page leak; 3 spinning user threads share the CPU (preemption without any yield); strict priority (a lower-priority spinner gets zero CPU); wake latency under load; two threads with a mutex counting exactly 6000 (the same loop without the lock loses updates, shown as `UNLOCKED LOST n`); semaphore producer/consumer; context switch rate; syscall rate; and (hardware only) 450 PXI pings from 3 threads at once with 0 errors.

## What is verified where
- QEMU (ARM11 MPCore): everything above except PXI. This checks the exception/context code, the permission model (including XN) and the scheduler logic. QEMU does not model the 3DS bus, caches or FCRAM.
- **Hardware: not yet tested.** Open risks: D-cache enable on this core, FCRAM pool at 0x24000000 usable from the ARM11 after Luma's firmlaunch, framebuffer location (handled dynamically), private timer rate (unchanged since M1).

## Hardware findings (2026-12-16, Old 3DS XL)
- ARM11 does not implement IFAR (CP15 c6,c0,2): reading it raised an undefined-instruction exception inside the fault handler and locked the CPU. The handler now reads only DFSR/DFAR for data aborts and IFSR for prefetch aborts (prefetch-abort address = pc). Found with the boot progress squares (arm11/main.c `dbg_mark`).
- With X held (no self-tests) the monitor, timer, scheduler and PXI worked on hardware before this fix.
- The app thread polls at the same priority as the tests; the strict-priority test therefore uses priorities 5/4, and the monitor sleeps instead of spinning in wfi.
- Debug aids kept: progress squares (green boot stages, yellow tests, red fault/syscall/abort), hold X = no self-tests, hold Y = skip user-fault tests, hold A = D-cache on.
