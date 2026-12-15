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

---

# Registers used (M2): HID, SPI codec, I2C/MCU

Sources fetched 2026-12-14 (WebFetch): 3dbrew "I2C Registers", "HID Registers", "CONFIG11 Registers", "MCURTC:SetInfoLEDPattern"; GBATEK "3DS SPI Devices / SPI Registers / TSC Register Summary"; raw source of Luma3DS `arm9/source/i2c.c` and fastboot3DS `arm11/hardware/{codec,hid}.c`. Nothing here is verified on hardware yet; every row is "unverified" until the user reports. Where a source is silent the table says so; those items are only *displayed raw*, never acted on.

**Write policy.** Writes in M2 are exactly: I2C writes to MCU register 0x2D (100-byte notification LED pattern), I2C address/register selection bytes needed to read, the 11 TSC page-0x67 init writes below, TSC page-select writes, and SPI/I2C controller registers. **No** MCU 0x20 (power), 0x22 (LCD/backlight), 0x24 (watchdog), 0x3F writes; `mcu_read()` only accepts 0x0B/0x0F/0x10 (and 0x00 as a presence probe in `mcu_init`). Enforced in `arm9/i2c.c`.

| Address / reg | Name | Access | Use | Source | Status |
|---|---|---|---|---|---|
| 0x10146000 (u16) | HID_PAD | R | buttons, bit=1 means NOT pressed, bits 0-11 = A B Select Start Right Left Up Down R L X Y | 3dbrew HID Registers | unverified; CPU access not stated by 3dbrew, read from ARM9 (boot9 uses it) |
| 0x10140FFC (u16) | CFG11_SOCINFO | R | bit1 or bit2 set = New 3DS | 3dbrew CONFIG11 Registers | unverified |
| 0x10161000 / 0x10144000 | I2C bus 1 / bus 2: DATA (+0), CNT (+1) | RW | MCU transport. MCU = device 0 (bus 1, 0x4A) or device 3 (bus 2, 0x4A); bus 1 tried first (it is Luma3DS's ARM9 MCU entry), bus 2 as fallback | 3dbrew I2C Registers; Luma3DS i2c.c | unverified |
| I2C_CNT bits | stop 0, start 1, error/pause 2, ack 4, read 5, irq 6, busy 7 | | sequence: addr+START, reg, (addr\|1 + START for reads), data with ACK, last byte with STOP; NACK -> ERROR\|STOP, retry address phase up to 8x | 3dbrew; Luma3DS i2c.c | unverified |
| MCU 0x00 | version high | R | presence probe only | 3dbrew I2C Registers | unverified |
| MCU 0x0B | battery percentage | R | BATT % (range 0..100 assumed, clamped) | 3dbrew | unverified |
| MCU 0x0F | flags | R | bit1 ShellState, bit3 AdapterState, bit4 BatteryChargeState. **Polarity not documented**: assumed 1 = lid open / adapter present / charging. Screen also shows the raw flags byte | 3dbrew | unverified; if LID shows inverted on hardware, flip in `mcu_decode_flags` |
| MCU 0x10 | special HID status / events | R (consumes) | bit0 power press, bit1 power long press, bit2 home press, bit3 home release, bit4 wifi switch, bit5 shell closed, bit6 shell opened; "reads 0 if nothing changed" | 3dbrew | unverified. Events are only read, never acted on |
| MCU 0x2D | notification LED pattern | W, 100 B | `{delay, smoothing, loop_delay, blink}` + R[32] + G[32] + B[32]; partial writes allowed; all 32 steps equal = solid colour | 3dbrew I2C Registers + MCURTC:SetInfoLEDPattern | unverified; 3dbrew gives inconsistent loop_delay max (0xFE/0xFF), harmless for a solid colour |
| 0x10142000 + 0x800..0x810 | SPI bus 1 FIFO_CNT/DONE/BLKLEN/DATA/STATUS | RW | TSC at device 0. CNT: baud bits0-2 (2 = 2 MHz), device bits6-7, write bit13, start/busy bit15. Chip stays selected until DONE=0 | GBATEK 3DS SPI Registers/Devices | unverified. STATUS bit0 = busy is from fastboot3DS (memory), GBATEK page fetched does not say |
| TSC page select | write {0x00, page} | W | | fastboot3DS codec.c | unverified |
| TSC reg write / read | {reg<<1, val} / {reg<<1\|1} then read | | | fastboot3DS codec.c | unverified |
| TSC 0x67:0x24,26,25,24,17,19,1B,27,26,24,25 | touch/circle-pad enable | W | values 98,00,43,18,43,69,80,11,EC,18,53 (default calibration; the 17/19/1B/27 values are the GBATEK defaults tied to HWCAL, and fastboot3DS computes the same layout from its fallback calibration) | GBATEK TSC Register Summary; fastboot3DS codec.c order | unverified. We do not reset the codec nor touch audio pages |
| TSC 0x67:0x26 | data-ready | R | bit1 clear = fresh sample | fastboot3DS `CODEC_getRawAdcData` | unverified |
| TSC 0xFB:0x01 | ADC data | R, 52 B | 26 big-endian u16: touchX[5], touchY[5], cpadY[8], cpadX[8] | GBATEK summary (counts/order); fastboot3DS (bswap16) | unverified |

**Unknown / guessed, shown raw on screen (the `RAW` line):** the bit layout inside each 16-bit ADC word. Tessera masks 12 bits, treats a non-zero top nibble in touch X/Y as "no touch" (guess), uses 0x800 as circle pad centre with X negated (fastboot3DS comment "X axis is inverted"), scales touch with *320>>12 and *240>>12 (fastboot3DS commented code). No calibration (HWCAL) is read. New 3DS ZL/ZR/C-Stick (IR/I2C device 17 on bus 3) are NOT implemented: the demo only shows "NEW 3DS" when SOCINFO says so.

**Caveat (power button):** Tessera never writes MCU power registers. Forced power-off by holding the power button is done by the MCU itself (hardware behaviour assumed from normal console use with payloads like GodMode9); not verified for Tessera yet, see README.

## M2 fix 2 (after second hardware photo)
Photo 2: MCU works on I2C **bus 2** (device 3, 0x4A) from the ARM9 (battery 0x33 = 51 %, flags 0xE2, lid events seen); I2C bus 1 returns different (wrong-looking) values and is no longer chosen. Buttons work. SPI codec reads returned 0xFF on both CPUs.

New register: **CFG11_SPI_CNT 0x101401C0 (u16)**, bit1 enables the new-style SPI register block at 0x10142800 (our bus). Source: 3dbrew CONFIG11 Registers; fastboot3DS `NSPI_init` writes 7. Tessera ORs in bit 1 only, in `codec_init`. SPI clock changed from 2 MHz to 4 MHz (fastboot3DS device table: device 3 = bus 1, cs 0, 4 MHz). Note: 3dbrew numbers the buses 0x10142000 = bus 0; GBATEK calls it bus 1; same hardware block. Unverified until the next photo.

## M2 calibration from hardware (2026-12-15, one Old 3DS XL)
Measured with the on-screen RANGE readout: circle pad idle X 0x7F8..0x7FA, Y 0x82D..0x82F; rim X 0x24F..0xDCC, Y 0x24D..0xDF9 (so the 12-bit decode and the X/Y word order are consistent; full travel is about +-1470 around centre). Touch (stylus on the four corners) X 0x0EA..0xF11, Y 0x104..0xEB3. `shared/parse.c` now uses centre (0x7F9, 0x82E) and maps touch linearly to 320x240 with those extremes (approximate: corners were hit by hand; no HWCAL). Still unconfirmed: circle pad axis *signs* (X is negated per fastboot3DS comment).
