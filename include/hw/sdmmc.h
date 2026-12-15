/* SD/MMC controller registers (ARM9 side), base 0x10006000. Port 0 = SD card, port 1 = NAND: Tessera NEVER selects port 1.
 * Sources: 3dbrew "EMMC Registers" (base, offsets 0x00-0x30, 0xE0, port select 0 = SD / 1 = NAND, STATUS0 bits 3/4/5,
 * HCLK 67.027964 MHz) and DSiBrew "SD/MMC/SDIO Registers" (same Toshiba controller; bit layouts, DATA32 block at +0x100,
 * DATA_CTL 0xD8, soft reset 0xE0, clock divider encoding, reset value of CARD_OPTION 0x40EE).
 * The 3DS page documents only part of the layout; the rest is taken from the DSi page on the grounds that 3dbrew says the
 * interfaces are very similar. Every such assumption is listed in docs/sd.md and shown on screen when it fails. */
#ifndef TESSERA_HW_SDMMC_H
#define TESSERA_HW_SDMMC_H
#include <stdint.h>

#define SDMMC_BASE 0x10006000u
#define SD16(o) (*(volatile uint16_t *)(SDMMC_BASE + (o)))
#define SD32(o) (*(volatile uint32_t *)(SDMMC_BASE + (o)))

#define SD_CMD        0x00u   /* 16: index[5:0], type[7:6] (0x40 = application command), response[10:8], data 0x800, read 0x1000, multi 0x2000 */
#define SD_PORTSEL    0x02u   /* 16: bit0 slot, 0 = SD card */
#define SD_ARG        0x04u   /* 32 */
#define SD_STOP       0x08u   /* 16: bit8 = auto CMD12 after the block count */
#define SD_BLKCOUNT   0x0Au   /* 16 */
#define SD_RESP       0x0Cu   /* 4 x 32: RESP0..3 */
#define SD_STATUS     0x1Cu   /* 32 = STATUS0 | STATUS1<<16; clear a flag by writing 0 to it */
#define SD_IRMASK     0x20u   /* 32: 1 = masked */
#define SD_CLKCTL     0x24u   /* 16: bit8 clock enable, [7:0] one-hot divider (0 = /2, 1 = /4, 0x40 = /256) */
#define SD_BLKLEN     0x26u   /* 16 */
#define SD_OPT        0x28u   /* 16: bit15 1 = 1-bit bus, [7:4] data timeout; reset value 0x40EE */
#define SD_ERRDETAIL  0x2Cu   /* 32 */
#define SD_FIFO16     0x30u   /* 16 */
#define SD_DATACTL    0xD8u   /* 16: bit1 = 32-bit FIFO mode */
#define SD_RESET      0xE0u   /* 16: bit0 low = reset, high = run */
#define SD_D32IRQ     0x100u  /* 16: bit1 32-bit mode, bit8 RX flag, bit10 flush, bit11/12 enable RX/busy */
#define SD_D32BLKLEN  0x104u  /* 16 */
#define SD_D32BLKCNT  0x108u  /* 16 */
#define SD_FIFO32     0x10Cu  /* 32 */

/* SD_STATUS bits */
#define SDST_RESPEND  (1u << 0)
#define SDST_DATAEND  (1u << 2)
#define SDST_INSERTED (1u << 5)     /* STATUS0 bit5: card present (3dbrew) */
#define SDST_NOWP     (1u << 7)     /* STATUS0 bit7: 1 = not write protected (DSiBrew; polarity unverified) */
#define SDST_ERRMASK  0x007F0000u   /* STATUS1 bits 0-6: index/CRC/end-bit/timeout/overflow/underflow errors */
#define SDST_RXRDY    (1u << 24)
#define SDST_TXRQ     (1u << 25)
#define SDST_BUSY     (1u << 30)
#define SDST_ILLEGAL  (1u << 31)

/* Response type field of SD_CMD (bits 10:8) */
#define SDR_AUTO 0x000u
#define SDR_NONE 0x300u
#define SDR_R1   0x400u
#define SDR_R1B  0x500u
#define SDR_R2   0x600u
#define SDR_R3   0x700u

#endif
