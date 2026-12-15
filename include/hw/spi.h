/* SPI controller + CODEC/TSC (touchscreen, circle pad). Sources:
 *  - GBATEK "3DS SPI Registers" (WebFetch 2026-12-14): bus bases, FIFO register offsets, CNT bits, transfer procedure.
 *  - GBATEK "3DS SPI Devices": bus 1 device 0 = 3DS TSC.  GBATEK "3DS TSC Register Summary": page 67h/FBh values.
 *  - fastboot3DS arm11/hardware/codec.c (WebFetch): bank select = write {0,bank}; read = {reg<<1|1}; write = {reg<<1,val};
 *    init values and the "0x26 bit1 clear -> read page FBh reg 1" data-ready check; data is big-endian 16-bit words.
 * SPI_FIFO_STATUS bit 0 = busy is from fastboot3DS memory (nspi), not from the GBATEK page fetched: UNVERIFIED. */
#ifndef TESSERA_HW_SPI_H
#define TESSERA_HW_SPI_H
#include <stdint.h>

#define SPI_BUS1_BASE 0x10142000u

/* CFG11_SPI_CNT (3dbrew CONFIG11 Registers, 2026-12-15): bit0 enables the new-style SPI regs at 0x10160800, bit1 at 0x10142800,
 * bit2 at 0x10143800; when a bit is 0 the bus answers only through the old DS-style registers. fastboot3DS spi.c (raw, 2026-12-15)
 * writes 7 ("switch all 3 buses to the new interface") before any SPI access. M2 hardware photo: without this, reads returned 0xFF.
 * Tessera only ORs in bit 1 (its bus). Accessible from ARM11 (config11 block). */
#define CFG11_SPI_CNT (*(volatile uint16_t *)0x101401C0u)
#define CFG11_SPI_CNT_BUS1_NEW (1u << 1)

#define SPI_REG(b, off) (*(volatile uint32_t *)((b) + (off)))
#define SPI_FIFO_CNT(b)    SPI_REG(b, 0x800u)
#define SPI_FIFO_DONE(b)   SPI_REG(b, 0x804u)
#define SPI_FIFO_BLKLEN(b) SPI_REG(b, 0x808u)
#define SPI_FIFO_DATA(b)   SPI_REG(b, 0x80Cu)
#define SPI_FIFO_STATUS(b) SPI_REG(b, 0x810u)

#define SPI_CNT_BAUD_2MHZ  3u            /* name kept: value 3 = 4 MHz, the clock fastboot3DS uses for the codec (spiDevTable dev 3: bus 1, cs 0, 4 MHz) */
#define SPI_CNT_DEV(n)     ((uint32_t)(n) << 6)
#define SPI_CNT_WRITE      (1u << 13)
#define SPI_CNT_START      (1u << 15)    /* also busy flag */
#define SPI_STATUS_BUSY    (1u << 0)

#define SPI_DEV_TSC 0u                   /* bus 1 device 0 */

/* TSC pages/registers used (values are GBATEK "3DS TSC Register Summary" defaults == fastboot3DS init with default calibration). */
#define TSC_PAGE_CTRL 0x67u
#define TSC_PAGE_DATA 0xFBu
#endif
