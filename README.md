# Tessera

A from-scratch bare-metal OS for the Nintendo 3DS (Old 3DS first). Boots as an SD-card `.firm` through Luma3DS or fastboot3DS. It never writes NAND.

Status: **Milestone 4 (MMU + preemptive scheduler) built, untested on hardware**; see `docs/kernel.md` and the M4 test steps below. Previously: **Milestone 2**: input and MCU (buttons, circle pad, touch, lid, battery, notification LED). M0 and M1 are verified on hardware; **M2 is untested on hardware**.

## Build

Needs `arm-none-eabi-gcc` (apt `gcc-arm-none-eabi`, or devkitARM with `make PREFIX=arm-none-eabi-`) and Python 3. There are no other dependencies; `tools/mkfirm.py` is the FIRM packager.

    make          # produces build/tessera.firm
    make check    # validates the FIRM (magic, hashes, entrypoints) and runs the host tests (framebuffer, ring, parsing)

## Test on real hardware (the primary test)

M2 on a real Old 3DS, with the lid open:

1. Copy `build/tessera.firm` to `/luma/payloads/`, boot holding **Start**, pick it, press A.
2. **Top screen** (dark blue) shows, updating live:
   - `PXI: OK CALLS n ERR 0` in green (errors should stay 0).
   - `BTN`: a glyph for each held button: `A B s(elect) S(tart) > < ^ v R L X Y`, dots when released. Press each one.
   - `CPAD: X+n Y+n`: move the circle pad. Expect values within a few units of 0 at rest and about +-1470 at the rim (measured on one console); X positive to the right and Y positive up only if my axis-sign guess is right.
   - `TOUCH: X n Y n` (green) while you press the bottom screen, `NONE` otherwise; the **bottom screen** draws a green square where it thinks you touch (grey background, white border).
   - `RAW`: four hex words (touch X, touch Y, circle pad X, circle pad Y). **Please photograph this line** with the pad centred, pad pushed to each corner, and while touching each screen corner: the decode of the codec words is the least certain part of M2.
   - `LID: OPEN` and `BATT: nn% CHARGING/NOT CHARGING AC`. Close the lid slowly (the console will not sleep, since Tessera does not use the sleep path) and reopen: `LAST EVENT` shows `LID CLOSED`/`LID OPENED`; the `MCU FLAGS xx` byte is the raw MCU register 0x0F. Plug and unplug the charger.
   - `LAST EVENT`: `POWER BUTTON` for a short press of the power button (it must NOT turn the console off on a short press; if it does, tell me).
   - `LED`: press **A** to step the notification LED through OFF, RED, GREEN, BLUE, YELLOW, CYAN, MAGENTA, WHITE; **B** steps back; **X** turns it off. The LED is the one near the Wi-Fi/charge indicators, and the screen line names the colour.
3. Failure indications (report what you see):
   - `PXI` not OK: see the M1 notes in `docs/pxi.md`.
   - `MCU: NOT FOUND` / `READ FAILED`: I2C bus assumption wrong (bus 1 then bus 2 are tried); buttons still work.
   - `CPAD: NOT READY` / `SPI ERROR` / `NO NEW DATA R26 xx`: TSC/SPI path (or its init without a codec reset) is wrong; send me the R26 value. Buttons and MCU are independent of this.
   - `LED: ... WRITE FAILED`: I2C write to MCU 0x2D rejected.
   - Red `ARM11 EXCEPTION` screen: photograph it. A frozen screen with `PXI` stuck: tell me the last thing you pressed.
4. **Power off:** hold the power button (about 4+ seconds). Tessera never writes MCU power registers, so the MCU must power the console off by itself. This is the thing I am least able to verify: please try it once early (right after boot) and tell me if the console did NOT shut off; in that case remove the battery/hold longer and report it. The SD card is not written and the NAND is untouched.

The **bottom screen** shows a DIAG block (I2C probe of each CPU/bus, codec status per CPU, raw HID_PAD, SOC info). Please photograph both screens. See `docs/input.md` "Path selection".

The M1 checks (`docs/pxi.md`) still apply to the link itself.

## Layout and design notes

PXI design and register sources: `docs/pxi.md`, `docs/registers.md`; input/MCU services: `docs/input.md` (M2 register table with sources and what is unverified is at the end of `docs/registers.md`). `make check` also runs host tests of the ring buffer (`tests/ring_test.c`) and of the HID/codec/MCU/LED parsing (`tests/parse_test.c`).

## Azahar

Azahar is an HLE emulator and does not boot raw `.firm` images (there is no boot ROM or firmlaunch), so this milestone could not be smoke-tested there and was not. What was verified: the build, the FIRM structure and hashes (`make check`), and the framebuffer addressing in a host test. Hardware is the real test until we have an LLE path. This is an open question for the next milestone.

## Layout

`boot/` entry stubs and vectors · `arm9/` `arm11/` per-CPU code and linker scripts · `drivers/` framebuffer, PXI, cache ops · `include/hw/` register and memory definitions · `tools/` FIRM packager and checker · `docs/` register and memory-map notes (with sources) · `shared/` ring buffer and input parsing, `ui/` text, `kernel/` reserved.

## M4 hardware test (kernel)

Build: `make`, copy `build/tessera.firm` to `/luma/payloads/`, boot holding Start as before.
- Default screen is the kernel monitor. **Top:** self-test list; each line PASS (green), FAIL (red), SKIP; last line says `ALL SELF-TESTS PASSED` when done (takes about 5 s). **Bottom:** uptime, context switches, user faults killed, free pool pages, PXI counters, thread table.
- Photograph both screens after the top line turns green or red. A red `TESSERA KERNEL PANIC` screen: photograph it (message, thread, pc, address, status).
- Press START for the M3 SD browser (it now runs as a thread; check it still lists files). Hold SELECT at boot to skip the monitor (old M2 screen).
- Hold **B** at boot for safe mode (D-cache off). If the default boot fails and safe mode works, the D-cache is the culprit.
- Kernel self-test without hardware: `make qemu-test`.
