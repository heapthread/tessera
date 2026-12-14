# Tessera

A from-scratch bare-metal OS for the Nintendo 3DS (Old 3DS first). Boots as an SD-card `.firm` through Luma3DS or fastboot3DS. It never writes NAND.

Status: **Milestone 0**: boot skeleton. It fills the top screen with colour bars and a gradient and the bottom screen with a checkerboard.

## Build

Needs `arm-none-eabi-gcc` (apt `gcc-arm-none-eabi`, or devkitARM with `make PREFIX=arm-none-eabi-`) and Python 3. There are no other dependencies; `tools/mkfirm.py` is the FIRM packager.

    make          # produces build/tessera.firm
    make check    # validates the FIRM (magic, hashes, entrypoints) and runs the host framebuffer test

## Test on real hardware (the primary test)

1. Copy `build/tessera.firm` to `/luma/payloads/` on the SD card (any name, e.g. `tessera.firm`).
2. Boot while holding **Start** to open Luma's payload menu, choose it, and press A.
3. Expect colour bars (red, green, blue, yellow, cyan, magenta, white, black) over a blue-to-red gradient on the top screen, and a grey checkerboard with a white border on the bottom screen. Wrong colours or a rotated image mean the framebuffer format handling is wrong; please report what you see.
4. Power off with the power button held. The SD card is not written and the NAND is untouched.

## Azahar

Azahar is an HLE emulator and does not boot raw `.firm` images (there is no boot ROM or firmlaunch), so this milestone could not be smoke-tested there and was not. What was verified: the build, the FIRM structure and hashes (`make check`), and the framebuffer addressing in a host test. Hardware is the real test until we have an LLE path. This is an open question for the next milestone.

## Layout

`boot/` entry stubs · `arm9/` `arm11/` per-CPU code and linker scripts · `drivers/` framebuffer · `include/hw/` register and memory definitions · `tools/` FIRM packager and checker · `docs/` register and memory-map notes (with sources) · `kernel/ shared/ ui/` reserved for later milestones.
