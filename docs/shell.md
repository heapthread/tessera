# M6: launcher shell and ELF app loader

## What the user sees
Home menu, first item **Apps & games** (build id on the title bar, `M6`). The Apps page lists, in this order:
1. **Tessera apps**: the built-in `Hello (built-in)` (embedded in the firmware, so there is always something to run) and every `/tessera/apps/NAME.elf` on the SD card.
2. **Homebrew**: `/3ds/NAME.3dsx` and `/3ds/DIR/NAME.3dsx` (one level). Name and 24x24 icon come from the SMDH embedded in the 3DSX (English short description); files without one are listed by file name.
3. **Installed titles**: `/Nintendo 3DS/<id0>/<id1>/title/00040000|00040002/<id>/content`. Only the title ID is known: the title's name and icon are inside the encrypted ExeFS, which needs the console's keys (not available to a bare-metal OS without reading console-unique data). Titles without a `content` folder are skipped.

Top screen: details of the selected entry, plus run status and the app's output. Bottom screen: the list (icon, name, kind and size). D-pad up/down select, L/R jump 5, **A** launches, **Y** rescans, **B** goes back, or stops a running app. A game or homebrew entry cannot be started yet: A returns to the home menu and shows "<name>: launching is not available yet" for 5 seconds (the locked spec for this milestone).
The red **SD READ** badge in the title bar shows card activity (everything here is read-only; any future SD write must also drive the LED via MCU 0x2D).
**Touch** is an opt-in menu item (`Touch: off/on`, default off, nothing is touched until it is switched on): tap a row to select it, tap the selected row to open/launch it, tap the title bar for back. It uses the old M2 codec code (`home_touch_start/read` in `arm11/main.c`), one codec read per frame while enabled.

## Code map
| File | Role |
|---|---|
| `shared/elf.[ch]` | ELF32 validation + relocation (pure, host-tested by `tests/elf_test.c`) |
| `kernel/app.[ch]` | loader/runner: `app_run()`, `app_stop()`; `kernel/appout.c` app output ring |
| `kernel/vm.c` | `vm_user_ok()` (pointer validation against the real page table), `vm_code_sync()`; `VM_U_RO` page type |
| `kernel/syscall.c` | new calls `SYS_WRITE`, `SYS_KEYS` |
| `kernel/sched.c` | `thread_kill()`, `thread_join_info()` |
| `apps/` | app SDK (`tessera.h`), linker script, `hello.c` (built in), `testapp.c` (kernel self-test) |
| `shared/apps.[ch]` | SD scanner (pure, host-tested by `tests/apps_test.c` on a real FAT32 image) |
| `arm11/sdfs.[ch]` | SD init + mount for the shell (over the ARM9 SD service) |
| `arm11/launcher.[ch]` | worker threads (`scan`, `launch`) and the view model |
| `gfx/home_view.c`, `arm11/home.c` | Apps page drawing and input (same damage-rectangle path as the other pages) |

## App format
Apps are **position independent ELF** (ET_DYN), 32-bit little endian, EM_ARM, EABI5, soft float, ARM state. `make apps` builds `build/apps/*.elf` with `-fPIE` and `apps/app.ld`. The loader accepts only:
- 1..6 `PT_LOAD` segments; none may be writable and executable; no two may share a 4 KiB page (the linker script gives text R+X, rodata+relocs R, data+bss R+W, each page aligned); total footprint at most 4 MiB; entry inside an executable segment;
- a dynamic section with only `DT_REL` entries of type `R_ARM_RELATIVE` whose targets lie in writable segments (anything else, including `DT_NEEDED`, `DT_JMPREL`, `INIT_ARRAY`, TLS and `PT_INTERP`, is refused with a named error);
- no libc, no division (there is no libgcc), no unaligned access.
The image is read into page-pool memory at any free address (relocation makes the base irrelevant, so several apps could be resident later), bss and gaps are zeroed, code caches are synced, then each page gets its protection: text user RX, rodata user RO, data user RW (never executable), gaps kernel-only. The app runs as a user thread (priority 4, 16 KiB stack with a guard page, entry `_start(arg)`; the return value of `app_main` is the exit code). When it exits, faults or is stopped, its pages are wiped, made kernel-only again and freed (self-test: zero pages leaked).

## System calls (`apps/tessera.h`)
`svc #0`, number in r7, arguments r0..r3, result r0: `EXIT(code)`, `YIELD`, `SLEEP(ms)`, `TICKS`, `PUTC`, `GETID`, **`WRITE(ptr,len<=256)`** (app output, shown on the Apps page and kept in a 2 KiB ring), **`KEYS`** (pressed-button mask). `WRITE` validates the buffer with `vm_user_ok`: every page of `[ptr, ptr+len)` must be mapped and user readable per the actual page table descriptors, wrap-around is rejected. Anything else returns `0xFFFFFFFF`.

## Safety model, honestly
- Apps cannot touch the kernel, MMIO, other kernel threads' stacks or unmapped memory: they fault, only the app dies, the shell reports kind/address and goes on (QEMU-tested: write own text, write own rodata, NULL, jump to kernel).
- **There are still no per-process address spaces**: all user-accessible pages are visible to every user thread, so apps are isolated from the kernel, not from each other. One app runs at a time (`APP_R_BUSY`), which is what makes this fine for now.
- A runaway app is stopped with B (`thread_kill`: user threads are only ever READY/RUNNING/SLEEPING, never blocked inside the kernel, so the kill is safe). It runs at the same priority as the UI, so a spinning app slows the UI (10 ms slices) but cannot freeze it.
- No new register pokes: the shell uses only existing, hardware-verified paths (SD service over PXI, HID_PAD, M2 codec for the opt-in touch).

## Tests
`make check`: `elf_test` (good ELFs relocate exactly by the base; 30+ hostile or malformed mutations are each refused with the right code; app output ring), `apps_test` (real FAT32 image: nested/ignored files, SMDH name + icon untiling, title IDs, sorting), QEMU kernel tests (relocation + exit code, pointer checks with 7 cases, 4 fault kinds contained, stop/kill, 6 bad ELFs, built-in hello output and zero page leak) and a QEMU launcher test (no SD: list, launch, busy, output). The Apps page renders identically on host and ARM11 (hash), and damage-rectangle drawing equals a full redraw on both screens. Known flaky test: `WAKE LATENCY UNDER LOAD` fails now and then on a loaded QEMU host (timing only, also before M6).

## Not done / next
Launching `.3dsx` and titles; per-process address spaces; more syscalls (graphics for apps, file access); app icons for Tessera apps (a small header or a section in the ELF could carry name + icon); exFAT upcase table; image headroom: the ARM11 image uses about 340 KB of the 384 KB region, so big new BSS arrays should come from the page pool.
