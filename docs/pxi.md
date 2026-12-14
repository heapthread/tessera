# PXI: ARM9 <-> ARM11 link (M1)

Three layers, all in `drivers/pxi.c` + `shared/ring.c`:

1. **Sync byte** (PXI_SYNC bits 8-15, each side's own byte): handshake and fault flag.
2. **FIFO** (PXI_SEND/RECV): only a *doorbell*. Word value is ignored by the receiver, which on a "not empty" IRQ (ARM9 IRQ bit 14, ARM11 GIC ID 0x53) drains the FIFO. If the send FIFO is full the bell is dropped and counted (`pxi_stats.dropped`); that is safe because the receiver always drains the ring after any bell and the full FIFO already guarantees a pending bell.
3. **Rings** in AXIWRAM at `0x1FFE0000` (4 KiB, Tessera's choice, accessible from both CPUs; ARM11 image ends at 0x1FFE0000 at most): 16-slot SPSC rings, one per direction (`req` ARM11->ARM9, `rep` ARM9->ARM11).

## Message
```
{ u16 service; u16 cmd; u32 tag; u32 len; u32 args[4]; }   // 28 bytes, one 32-byte cache line per slot
```
Reply: same service/tag, `cmd = request cmd | 0x8000`, or `cmd = 0xFFFF` with `args[0]` = error code. `len` = meaningful bytes of args.
Service 0 (SYS), cmd 0 (PING): reply args = {cookie echoed, ARM9 IRQ ms ticks, raw ARM9 timer value, 0x504F4E47 'PONG'}.

## Ring memory ordering
`head` (consumer-written) and `tail` (producer-written) each own a 32-byte line; each slot is one line. Producer: invalidate head line, check space, write slot, clean slot, drain write buffer, write tail, clean tail. Consumer: invalidate tail line, read, invalidate slot line, copy, drain, write head, clean head. A side never writes a line the other side writes, so line-granular clean/invalidate cannot lose data. Cache ops are CP15 c7 ops (no-ops when the D-cache is off, as on ARM11 here). Indices are free-running; `tail-head > 16` is reported as `PXI_ERR_CORRUPT`.

## Handshake and sync byte values
| Byte | Side | Meaning |
|---|---|---|
| 0x00 | both | after `pxi_hw_init` |
| 0xB0 | ARM9 | in `arm9_main`, PXI up, before timer/vectors |
| 0xB1 | ARM9 | ITCM vectors installed, IRQs unmasked |
| 0xA1 | ARM11 | rings initialised, ready |
| 0xA9 | ARM9 | saw 0xA1 and a valid shared header; attached |
| 0xE0+n | either | CPU took exception n (0 reset, 1 undef, 2 svc, 3 prefetch abort, 4 data abort, 5 rsvd, 7 fiq) or 0xEC = ring corrupt |

ARM11 shows the ARM9 byte on screen (bottom line, "ARM9 SYNC BYTE"), so on hardware: `B0` = hung in vector/ITCM setup, `B1` = booted but never saw ARM11 ready, `A9` = linked.

## Timeouts
`pxi11_start(ms)` and `pxi11_call(..., ms)` give up after `ms` of the ARM11 1 kHz tick *or* `ms * 4096` poll iterations (whichever first, so a dead timer cannot hang them) and return `PXI_ERR_TIMEOUT`; a remote fault byte returns `PXI_ERR_REMOTE`. The ARM9 never blocks on the ARM11 except while attaching; reply pushes give up after a bounded spin and count a drop.

## ARM9 fallback
The ARM9 loop polls the FIFO/ring every pass and only executes WFI after its IRQ timer tick has been observed advancing. So even if ARM9 vectors/IRQs do not work on hardware, ping/pong still works and "ARM9 TICKS" stays 0 (shown red).
