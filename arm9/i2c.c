/* ARM9 I2C master (polled). Used for MCU reads and the documented LED write only. Every wait is bounded. */
#include <stdint.h>
#include "hw/i2c.h"
#include "hw/mcu.h"
#include "svc.h"

#define SPIN 200000u

static int wait_idle(uint32_t b)
{
    for (uint32_t n = 0; n < SPIN; n++)
        if (!(I2C_CNT(b) & I2C_CNT_BUSY)) return 1;
    return 0;
}

static void abort_xfer(uint32_t b) { I2C_CNT(b) = I2C_CNT_ERROR | I2C_CNT_STOP; }

/* Select device + register (and re-address for reading). Retries the address phase up to 8 times (Luma3DS). */
static int start(uint32_t b, uint8_t addr, uint8_t reg, int read)
{
    int ok = 0;
    for (int i = 0; i < 8 && !ok; i++) {
        if (!wait_idle(b)) return 0;
        I2C_DATA(b) = addr;
        I2C_CNT(b) = I2C_CNT_BUSY | I2C_CNT_IRQEN | I2C_CNT_START;
        if (!wait_idle(b)) return 0;
        if (!(I2C_CNT(b) & I2C_CNT_ACK)) { abort_xfer(b); continue; }
        I2C_DATA(b) = reg;
        I2C_CNT(b) = I2C_CNT_BUSY | I2C_CNT_IRQEN;               /* direction = write */
        if (!wait_idle(b)) return 0;
        if (!(I2C_CNT(b) & I2C_CNT_ACK)) { abort_xfer(b); continue; }
        ok = 1;
    }
    if (!ok) return 0;
    if (read) {
        I2C_DATA(b) = (uint8_t)(addr | 1u);
        I2C_CNT(b) = I2C_CNT_BUSY | I2C_CNT_IRQEN | I2C_CNT_START;
        if (!wait_idle(b)) return 0;
        if (!(I2C_CNT(b) & I2C_CNT_ACK)) { abort_xfer(b); return 0; }
    }
    return 1;
}

int i2c_read(uint32_t b, uint8_t addr, uint8_t reg, uint8_t *buf, uint32_t n)
{
    if (!n || !start(b, addr, reg, 1)) return 0;
    while (--n) {
        I2C_CNT(b) = I2C_CNT_BUSY | I2C_CNT_IRQEN | I2C_CNT_READ | I2C_CNT_ACK;
        if (!wait_idle(b)) return 0;
        *buf++ = I2C_DATA(b);
    }
    I2C_CNT(b) = I2C_CNT_BUSY | I2C_CNT_IRQEN | I2C_CNT_READ | I2C_CNT_STOP;
    if (!wait_idle(b)) return 0;
    *buf = I2C_DATA(b);
    return 1;
}

int i2c_write(uint32_t b, uint8_t addr, uint8_t reg, const uint8_t *buf, uint32_t n)
{
    if (!n || !start(b, addr, reg, 0)) return 0;
    while (--n) {
        I2C_DATA(b) = *buf++;
        I2C_CNT(b) = I2C_CNT_BUSY | I2C_CNT_IRQEN;
        if (!wait_idle(b)) return 0;
        if (!(I2C_CNT(b) & I2C_CNT_ACK)) { abort_xfer(b); return 0; }
    }
    I2C_DATA(b) = *buf;
    I2C_CNT(b) = I2C_CNT_BUSY | I2C_CNT_IRQEN | I2C_CNT_STOP;
    if (!wait_idle(b)) return 0;
    if (!(I2C_CNT(b) & I2C_CNT_ACK)) { abort_xfer(b); return 0; }
    return 1;
}

/* ---- MCU access policy: the only functions the rest of the system may use. Compiled into both ARM9 and ARM11 images
 * (M2 hardware test showed ARM9 bus 1 reads zeros; which CPU/bus really reaches the MCU is decided at run time). ---- */
int mcu_read(uint32_t base, uint8_t reg, uint8_t *v)
{
    if (base != I2C_BUS1_BASE && base != I2C_BUS2_BASE) return 0;
    if (reg != MCU_REG_VERSION_HI && reg != MCU_REG_BATTERY_PCT && reg != MCU_REG_FLAGS && reg != MCU_REG_EVENTS) return 0;
    return i2c_read(base, I2C_ADDR_MCU, reg, v, 1);
}

/* Read-only probe of 0x00, 0x0B, 0x0F. d->cnt = raw I2C_CNT afterwards (diagnostics). Does NOT touch 0x10 (events). */
void mcu_probe(uint32_t base, mcu_diag_t *d)
{
    d->ok = 0; d->ver = d->pct = d->flags = 0;
    if (mcu_read(base, MCU_REG_VERSION_HI, &d->ver))   d->ok |= 1;
    if (mcu_read(base, MCU_REG_BATTERY_PCT, &d->pct))  d->ok |= 2;
    if (mcu_read(base, MCU_REG_FLAGS, &d->flags))      d->ok |= 4;
    d->cnt = I2C_CNT(base);
}

/* The one MCU write: notification LED pattern, register 0x2D, exactly 100 bytes. */
int mcu_write_led(uint32_t base, const uint8_t pat[MCU_LED_BYTES])
{
    if (base != I2C_BUS1_BASE && base != I2C_BUS2_BASE) return 0;
    return i2c_write(base, I2C_ADDR_MCU, MCU_REG_LED_PATTERN, pat, MCU_LED_BYTES);
}
