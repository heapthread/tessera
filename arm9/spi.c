/* ARM9 SPI bus 1 master + TSC (touchscreen / circle pad) access. Polled, every wait bounded. See include/hw/spi.h for sources. */
#include <stdint.h>
#include "hw/spi.h"
#include "svc.h"

#define B SPI_BUS1_BASE
#define SPIN 300000u

static int wait_fifo(void)
{
    for (uint32_t n = 0; n < SPIN; n++) if (!(SPI_FIFO_STATUS(B) & SPI_STATUS_BUSY)) return 1;
    return 0;
}
static int wait_done(void)
{
    for (uint32_t n = 0; n < SPIN; n++) if (!(SPI_FIFO_CNT(B) & SPI_CNT_START)) return 1;
    return 0;
}

static int spi_write(const uint8_t *d, uint32_t n, int deselect)
{
    int ok = 1;
    SPI_FIFO_BLKLEN(B) = n;
    SPI_FIFO_CNT(B) = SPI_CNT_BAUD_2MHZ | SPI_CNT_DEV(SPI_DEV_TSC) | SPI_CNT_WRITE | SPI_CNT_START;
    for (uint32_t i = 0; i < n && ok; i += 4) {
        uint32_t w = 0;
        for (uint32_t j = 0; j < 4 && i + j < n; j++) w |= (uint32_t)d[i + j] << (8 * j);
        ok = wait_fifo();
        if (ok) SPI_FIFO_DATA(B) = w;
    }
    if (ok) ok = wait_done();
    if (deselect || !ok) SPI_FIFO_DONE(B) = 0;
    return ok;
}

static int spi_read(uint8_t *d, uint32_t n)
{
    int ok = 1;
    SPI_FIFO_BLKLEN(B) = n;
    SPI_FIFO_CNT(B) = SPI_CNT_BAUD_2MHZ | SPI_CNT_DEV(SPI_DEV_TSC) | SPI_CNT_START;     /* direction = read */
    for (uint32_t i = 0; i < n && ok; i += 4) {
        ok = wait_fifo();
        if (!ok) break;
        uint32_t w = SPI_FIFO_DATA(B);
        for (uint32_t j = 0; j < 4 && i + j < n; j++) d[i + j] = (uint8_t)(w >> (8 * j));
    }
    if (ok) ok = wait_done();
    SPI_FIFO_DONE(B) = 0;
    return ok;
}

static int cur_page = -1;

static int page(uint8_t p)
{
    if (cur_page == p) return 1;
    uint8_t m[2] = { 0, p };
    if (!spi_write(m, 2, 1)) { cur_page = -1; return 0; }
    cur_page = p;
    return 1;
}

static int tsc_write(uint8_t pg, uint8_t reg, uint8_t v)
{
    uint8_t m[2] = { (uint8_t)(reg << 1), v };
    return page(pg) && spi_write(m, 2, 1);
}

static int tsc_read(uint8_t pg, uint8_t reg, uint8_t *buf, uint32_t n)
{
    uint8_t a = (uint8_t)((reg << 1) | 1u);
    if (!page(pg)) return 0;
    if (!spi_write(&a, 1, 0)) return 0;      /* chip stays selected into the read */
    return spi_read(buf, n);
}

static int codec_ready;

/* Touch + circle pad enable sequence: bank 0x67 writes with GBATEK defaults (== fastboot3DS with default calibration).
 * Writes only to the TSC touch/circle-pad control registers. UNVERIFIED on hardware; does not reset the codec or touch audio. */
int codec_init(void)
{
    static const uint8_t seq[][2] = {
        { 0x24, 0x98 }, { 0x26, 0x00 }, { 0x25, 0x43 }, { 0x24, 0x18 },
        { 0x17, 0x43 }, { 0x19, 0x69 }, { 0x1B, 0x80 }, { 0x27, 0x11 },
        { 0x26, 0xEC }, { 0x24, 0x18 }, { 0x25, 0x53 },
    };
    codec_ready = 0;
    cur_page = -1;
    CFG11_SPI_CNT |= CFG11_SPI_CNT_BUS1_NEW;     /* enable the new-style registers of bus 1 (see hw/spi.h) */
    for (uint32_t i = 0; i < sizeof seq / sizeof seq[0]; i++)
        if (!tsc_write(TSC_PAGE_CTRL, seq[i][0], seq[i][1])) return 0;
    codec_ready = 1;
    return 1;
}

/* Returns CODEC_OK, or CODEC_NOT_READY (init failed), CODEC_SPI_ERR, CODEC_NO_DATA (reg 0x26 bit1 set: no fresh data).
 * *r26 gets the status register value for on-screen diagnosis. */
int codec_read(uint8_t buf[52], uint8_t *r26)
{
    uint8_t s = 0xFF;
    *r26 = 0xFF;
    if (!codec_ready) return CODEC_NOT_READY;
    if (!tsc_read(TSC_PAGE_CTRL, 0x26, &s, 1)) return CODEC_SPI_ERR;
    *r26 = s;
    if (s & 2u) return CODEC_NO_DATA;
    if (!tsc_read(TSC_PAGE_DATA, 1, buf, 52)) return CODEC_SPI_ERR;
    return CODEC_OK;
}
