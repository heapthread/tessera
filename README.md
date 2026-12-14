# Tessera

A from-scratch bare-metal OS for the Nintendo 3DS (Old 3DS first). Boots as an SD-card `.firm` through Luma3DS or fastboot3DS. It never writes NAND.

Status: **Milestone 1**: interrupts, timers and the ARM9<->ARM11 PXI link (M0 boot skeleton verified on hardware). The top screen shows live counters and ping/pong status.

## Build

Needs `arm-none-eabi-gcc` (apt `gcc-arm-none-eabi`, or devkitARM with `make PREFIX=arm-none-eabi-`) and Python 3. There are no other dependencies; `tools/mkfirm.py` is the FIRM packager.

    make          # produces build/tessera.firm
    make check    # validates the FIRM (magic, hashes, entrypoints) and runs the host framebuffer test

## Test on real hardware (the primary test)

1. Copy `build/tessera.firm` to `/luma/payloads/` on the SD card (any name).
2. Boot while holding **Start** to open Luma's payload menu, choose it, press A.
3. Expect on the **top screen**, dark blue background, within about a second:
   - `TESSERA M1` heading.
   - `ARM11 TICKS` counting up (about 1000 per second; the rate depends on an unverified clock constant), and `ARM11 UPTIME S` counting seconds.
   - `ARM9 TICKS` counting up (refreshed twice a second with each ping; white means ARM9 IRQs work, red 0 means they do not).
   - `PXI: LINK OK` in green, `PINGS`/`PONGS` increasing together (two per second), `ERRORS: 0`, and a big green **PONG**.
   - `ARM9 SYNC BYTE: A9` on the last line.
   The bottom screen keeps the M0 grey checkerboard.
4. Failure indications (please report what you see):
   - `PXI: TIMEOUT` + sync byte `B0`: the ARM9 hung while installing vectors in ITCM (ARM9 vector assumption wrong).
   - sync byte `B1` or `00` with TIMEOUT: ARM9 never saw the ARM11 ready flag.
   - `ARM9 TICKS: 0` in red but PONG still works: ARM9 IRQs not firing; link and polling fine.
   - Red screen `ARM11 EXCEPTION`: type 1 undef, 3 prefetch abort, 4 data abort, plus the faulting LR; photograph it.
   - ARM11 TICKS stuck at 0: GIC/private timer assumption wrong.
5. Power off with the power button held. The SD card is not written and the NAND is untouched.

## Layout and design notes

PXI design and register sources: `docs/pxi.md`, `docs/registers.md`. `make check` also runs a host test of the ring buffer (`tests/ring_test.c`, two threads, 2 M messages).

## Azahar

Azahar is an HLE emulator and does not boot raw `.firm` images (there is no boot ROM or firmlaunch), so this milestone could not be smoke-tested there and was not. What was verified: the build, the FIRM structure and hashes (`make check`), and the framebuffer addressing in a host test. Hardware is the real test until we have an LLE path. This is an open question for the next milestone.

## Layout

`boot/` entry stubs and vectors · `arm9/` `arm11/` per-CPU code and linker scripts · `drivers/` framebuffer, PXI, cache ops · `include/hw/` register and memory definitions · `tools/` FIRM packager and checker · `docs/` register and memory-map notes (with sources) · `shared/` ring buffer, `ui/` text, `kernel/` reserved.
