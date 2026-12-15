# SD card + FAT32 (M3, read-only)

**Status: UNTESTED on hardware.** FAT32 logic is host-tested (tests/fat_test.c, real image from mkfs.fat + mtools: MBR, LFN, subdirs, 3 MB multi-cluster file, random-offset reads). The SD controller driver cannot be tested off-device and several register details are inferred, see below.

## Architecture
- **ARM9** owns the SD/MMC controller (0x10006000, port 0 = SD). `arm9/sdmmc.c`, PXI service 3 (`include/pxi_proto.h`): `INIT`, `READ(lba, n<=32)`, `DIAG`.
- Data path: ARM9 reads into a 16 KiB buffer at `0x1FFE1000` (AXIWRAM, below the ARM11 stacks), cleans its cache, replies; ARM11 copies it out. ARM11 D-cache is off, so no cache care there.
- **ARM11** runs `shared/fat.c` (FAT32 reader, no division, no malloc) over a "read N sectors" callback and the browser UI `arm11/sdui.c`.
- **Read-only.** There is no write path. Rule for when one is added: every SD write is wrapped by the notification LED (MCU 0x2D, via the existing MCU service) and the on-screen indicator. Reads already light the on-screen "SD" box (top right, red while the card is being read).
- **NAND is never touched**: the driver only writes port-select 0.

## Hardware facts used, and where they come from
| Fact | Source |
|---|---|
| Base 0x10006000, CMD 0x00, PORTSEL 0x02 (0 = SD, 1 = NAND), ARG 0x04, STOP 0x08, BLKCOUNT 0x0A, RESP 0x0C.., STATUS 0x1C, CLKCTL 0x24, BLKLEN 0x26, OPT 0x28, FIFO 0x30, RESET 0xE0, HCLK 67.03 MHz | 3dbrew EMMC Registers |
| STATUS0 bit5 = card inserted (asserts ~250 ms after enable) | 3dbrew EMMC Registers |
| CMD bit layout, IRQ_STATUS bits (0 resp end, 2 data end, 16-22 errors, 24 RX ready, 30 busy), clock one-hot divider + bit8 enable, OPT bit15 (1 = 1-bit), reset value 0x40EE, STOP bit8 auto CMD12, DATA_CTL 0xD8 bit1, DATA32 block at 0x100 (IRQ/len/count/FIFO 0x10C), soft reset | DSiBrew SD/MMC/SDIO Registers (3dbrew says the 3DS interface is "very similar") |
| SD protocol (CMD0/8/55/ACMD41/2/3/9/7/ACMD6/16/17/18/12, R1 error mask, CSD v1/v2 capacity) | SD Physical Layer simplified spec |

## Assumptions the hardware test will confirm or refute
`sd_init()` tries alternatives in order and **reports which one worked** (bottom screen, `mode` byte):
1. **Response type field**: first "auto" (0), then explicit codes R1=4, R1b=5, R2=6, R3=7, none=3 (Linux TMIO values). `mode` bit4 set = explicit.
2. **Bus**: 4-bit first, then 1-bit. `mode` bit5 set = 1-bit.
3. **Data FIFO**: `mode` low nibble 0 = DATA_CTL 0x02 + 32-bit FIFO, 1 = DATA_CTL 0x22 + 32-bit FIFO (0x22 is from memory of other homebrew; bit5 is undocumented on the pages above), 2 = 16-bit FIFO.
4. Clock: HCLK/256 (262 kHz) for identification, then HCLK/4 (16.8 MHz) for transfers.
5. STATUS bit7 polarity (write protect) unknown: shown raw as "WP BIT7". Needed before any write support.
6. R2 (CSD/CID) registers hold bits 127:8 (CRC byte stripped); capacity and card name are decoded on that assumption.

If init fails, the bottom screen shows the failing **stage** (1 no card, 2 CMD0, 3 CMD8, 4 ACMD41, 5 CMD2, 6 CMD3, 7 CMD9, 8 CMD7, 9 ACMD6, 10 CMD16), last STATUS word and error-detail register, and the live controller registers.

## FAT32 and exFAT
512-byte sectors only; MBR (FAT32 type 0x0B/0x0C, exFAT type 0x07 verified by the "EXFAT   " boot signature) or superfloppy; FAT12/16/NTFS are reported as "NOT FAT32/EXFAT".
exFAT (read-only, `shared/fat.c`): main boot sector fields, 32-bit FAT chains, the NoFatChain (contiguous file/dir) flag, directory entry sets (0x85 File, 0xC0 Stream Extension, 0xC1 File Name) with SetChecksum verification (damaged sets are skipped), ValidDataLength (bytes past it read as zero), multi-cluster directories. Not done: the upcase table is not loaded (name lookup folds ASCII case only; non-ASCII names show `?`), the allocation bitmap is ignored (not needed for reading; it will be needed for writes), no boot-region checksum/backup check.
Host test: `tests/mkimg_exfat.sh` builds an image with the real mkfs.exfat and exfat-fuse (needs root, /dev/fuse, loop); `make check` skips it where unavailable. The test image has a 300-entry directory spanning several clusters, a fragmented 5 MB file (FAT chain) and a contiguous 3 MB file. Long file names are read (non-ASCII shown as `?`). The font has no lowercase, so names display upper-case.

## Browser controls
Up/Down (hold repeats), L/R page, A open directory / view file, B parent directory (or back from file view), START re-init the card. Hold **SELECT at boot** to get the M2 input/MCU diagnostic screen instead.
File view: size, hex dump of the first 32 bytes, CRC32 of the first 8 MB, time and KB/s. Compare the CRC32 with the same file on a PC.

## Bug found on hardware (2026-12-15): ARM11 unaligned loads
The ARM11 runs with SCTLR.U = 0 (set up in `arm11/mmu.c`, v5-style alignment), so an unaligned `ldr` rotates the word instead of loading across the boundary. GCC for `-mcpu=mpcore` (ARMv6K) merges the byte loads in `le32()` into one unaligned `ldr` when it can, so the MBR start LBA at offset 454 (2 mod 4) read as 0xFFFF8000 instead of 0x00008000 (the two bytes before it, FF FF, were rotated in). That one bad address made the mount read fail and looked like an SD data-path fault for several builds. Fix: the ARM11 is built with `-mno-unaligned-access`. Lesson: any ARM11 failure involving odd-aligned multi-byte fields should be checked against this first.
The SD controller findings that remain true: 16-bit FIFO at HCLK/8 passes the stress test; the 32-bit FIFO modes returned inconsistent data in the test. Reads are currently double-read and compared (verified reads); this halves throughput and can be reverted once the 32-bit mode is understood.
