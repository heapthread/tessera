# Registers used (M0)

Rule: Tessera never writes a register that is not documented. M0 writes **no** hardware registers; it only reads these and writes pixels to the framebuffer they point at.

| Address (ARM11 phys) | Name | Access | Use | Source |
|---|---|---|---|---|
| 0x10400468 / 0x10400568 | PDC0/PDC1 framebuffer A address 1 | read | where to draw | 3dbrew GPU/External Registers |
| 0x10400470 / 0x10400570 | PDC0/PDC1 framebuffer format | read | bits 2:0 pixel format (0 RGBA8, 1 RGB8, 2 RGB565) | 3dbrew GPU/External Registers |
| 0x10400490 / 0x10400590 | PDC0/PDC1 framebuffer stride | read | bytes per column | 3dbrew GPU/External Registers |
| CP15 c0,c0,5 (MPIDR) | CPU ID | read | park cores 1..3 | ARM11 MPCore TRM |
| CP15 c7,c0,4 | Wait for interrupt | write | ARM9 idle loop | ARM946E-S TRM |

Assumptions to verify on hardware (not 3dbrew-confirmed here): Luma leaves the PDC block programmed with framebuffer A selected; the bottom-screen offsets mirror the top ones (3dbrew documents PDC1 at 0x10400500 with the same layout, but lists init values only for PDC0). The code refuses to draw if the format is unsupported or the stride/address looks implausible.

libctru (gfx) and GodMode9 use the same registers for screen setup; neither was consulted line-by-line for M0.

---

# Registers used (M1)

Rule unchanged: only documented registers are written. "Verified" below means confirmed on real hardware (nothing from M1 is yet; M1 is untested on hardware at the time of writing). "Source" lists where the fact came from. Pages marked (WebFetch) were read on 2026-12-14; 3dbrew's Memory_layout and Bootloader pages could not be fetched, so no fact below depends on them.

## ARM9

| Address | Name | Access | Use | Source | Status |
|---|---|---|---|---|---|
| 0x10001000 | IRQ_IE | RW | enable mask; Tessera enables bit 8 (TIMER_0) and bit 14 (PXI_NOT_EMPTY) | 3dbrew IRQ Registers (WebFetch) | unverified on HW |
| 0x10001004 | IRQ_IF | R/W1C | pending; write 1 to clear. Cleared fully at init, acked after service | 3dbrew IRQ Registers | unverified |
| 0x10003000 | TIMER_VAL(0) | RW u16 | start value written, current value read | 3dbrew TIMER (WebFetch) | unverified |
| 0x10003002 | TIMER_CNT(0) | RW u16 | bits1:0 prescaler (1 = F/64), bit6 IRQ en, bit7 start | 3dbrew TIMER | unverified |
| 0x10008000 | PXI_SYNC9 | RW | bits 8-15 = byte to ARM11, bits 0-7 = byte from ARM11. Bits 29/30/31 never written | 3dbrew PXI (WebFetch) | unverified |
| 0x10008004 | PXI_CNT9 | RW u16 | see include/hw/pxi.h | 3dbrew PXI | unverified |
| 0x10008008 / 0x1000800C | PXI_SEND9 / PXI_RECV9 | W / R | doorbell words | 3dbrew PXI | unverified |
| CP15 c9,c1,1 | ITCM region | RW | base 0, 32 KiB, enable (only if no base-0 region is already enabled) | ARM946E-S TRM | unverified: boot9/Luma state unknown |
| CP15 c1,c0,0 bits 18, 19, 13 | ITCM enable / load mode / high vectors | RW | ITCM on, low vectors | ARM946E-S TRM | unverified |
| CP15 c7,c10,1 / c7,c6,1 / c7,c10,4 | clean D line / invalidate D line / drain write buffer | W | ring handoff | ARM946E-S TRM | unverified |

Open question (ARM9 vectors): 3dbrew's Memory_layout page was unreachable, so the bootrom vector scheme is not used. Tessera instead puts its own vector table in ITCM at address 0 and selects low vectors through standard CP15 bits. Luma3DS's `installArm9Handlers` writes 8-byte veneers at 0x08000000, which hints at how boot9's vectors redirect, but the slot-to-exception mapping was not documented in what was read, so it is not relied on. If ITCM at 0 is not usable, the ARM9 stops at sync byte 0xB0 (see docs/pxi.md) and ARM11 shows that.

Timer reload: 3dbrew does not say whether the timer reloads from the written value on overflow. The code assumes DS-style reload; if not, only the tick *rate* changes (ARM9 TICKS still advances).

## ARM11 (MPCore private memory region, base 0x17E00000, derived)

| Address | Name | Use | Source | Status |
|---|---|---|---|---|
| 0x17E00100 .. 0x17E00110 | GIC CPU interface: CTLR, PMR, IAR(+0xC), EOIR(+0x10) | ack/EOI, priority mask 0xF0 | fastboot3DS interrupt.h (base+0x100), ARM GIC architecture | unverified |
| 0x17E01000 | GIC distributor CTLR | enable | fastboot3DS interrupt.h (base+0x1000), ARM GIC architecture | unverified |
| 0x17E01100 / 0x17E01180 / 0x17E01280 | ISENABLER / ICENABLER / ICPENDR | enable, disable-all, clear-pending at init | ARM GIC architecture | unverified |
| 0x17E01400 / 0x17E01800 / 0x17E01C00 | IPRIORITYR / ITARGETSR / ICFGR | priority 0x80 for all, shared IRQs -> CPU0, ID 0x53 level-sensitive 1-N | ARM GIC architecture; 3dbrew ARM11 Interrupts (hardware IDs >= 0x20 are shared; priority 0..0xF) | unverified: edge/level nature of the PXI line is a guess; the handler drains the FIFO so either works |
| 0x17E00600 / 604 / 608 / 60C | private timer LOAD / COUNTER / CONTROL / ISR | 1 ms auto-reload tick, IRQ 29 (0x1D); ISR is write-1-to-clear | GBATEK 3DS ARM11 Interrupts (0x17E00600 and IRQ 0x1D); ARM11 MPCore TRM (layout) | unverified |
| 0x10163000 | PXI_SYNC11 | as ARM9 side | 3dbrew PXI | unverified |
| 0x10163004 / 08 / 0C | PXI_CNT11 / SEND11 / RECV11 | as ARM9 side | 3dbrew PXI | unverified |
| IRQ 0x53 | PXI receive FIFO not empty | doorbell | 3dbrew ARM11 Interrupts; GBATEK | unverified |

Not used: IRQ 0x50/0x51 (PXI sync bits 29/30), IRQ 0x52 (send FIFO empty).

PERIPHCLK: the private timer counts at core clock / 2; Old 3DS core clock 268.111 MHz gives 134.056 MHz (`PTIMER_TICKS_PER_MS` = 134056). This number is from general 3DS knowledge, not a page fetched here, so treat "ARM11 TICKS" as *about* milliseconds until measured against a stopwatch on hardware.

CP15 used on ARM11: c1,c0,0 (SCTLR: M, C, I, V, XP), c2,c0,0 (TTBR0), c2,c0,2 (TTBCR), c3,c0,0 (DACR), c7,c7,0 / c7,c14,0 / c7,c10,1 / c7,c6,1 / c7,c10,4 / c7,c5,4 (cache and barrier ops), c8,c7,0 (TLB invalidate): ARM11 MPCore TRM / ARMv6 ARM ARM. Not hardware-verified yet.

## ARM11 MMU (new in M1)
Flat identity map of all 4 GiB as strongly-ordered sections (uncached), so MMIO and shared PXI memory need no cache care on this core. Exceptions: the 1 MiB section at 0x1FF00000 (AXIWRAM) is marked cacheable so the I-cache can speed up code (the D-cache stays off), and virtual page 0 maps Tessera's vector page (low vectors). fastboot3DS likewise runs the ARM11 with low vectors and its own page tables.
