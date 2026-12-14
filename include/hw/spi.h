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

#define SPI_REG(b, off) (*(volatile uint32_t *)((b) + (off)))
#define SPI_FIFO_CNT(b)    SPI_REG(b, 0x800u)
#define SPI_FIFO_DONE(b)   SPI_REG(b, 0x804u)
#define SPI_FIFO_BLKLEN(b) SPI_REG(b, 0x808u)
#define SPI_FIFO_DATA(b)   SPI_REG(b, 0x80Cu)
#define SPI_FIFO_STATUS(b) SPI_REG(b, 0x810u)

#define SPI_CNT_BAUD_2MHZ  2u            /* bits 0-2: 0=512K 1=1M 2=2M 3=4M 4=8M. Slow on purpose. */
#define SPI_CNT_DEV(n)     ((uint32_t)(n) << 6)
#define SPI_CNT_WRITE      (1u << 13)
#define SPI_CNT_START      (1u << 15)    /* also busy flag */
#define SPI_STATUS_BUSY    (1u << 0)

#define SPI_DEV_TSC 0u                   /* bus 1 device 0 */

/* TSC pages/registers used (values are GBATEK "3DS TSC Register Summary" defaults == fastboot3DS init with default calibration). */
#define TSC_PAGE_CTRL 0x67u
#define TSC_PAGE_DATA 0xFBu
#endif
