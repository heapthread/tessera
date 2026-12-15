/* ARM9 PXI services: HID (buttons, SPI TSC) and MCU (I2C). Request/reply layout in include/pxi_proto.h and docs/input.md. */
#include <stdint.h>
#include "hw/hid.h"
#include "hw/mcu.h"
#include "hw/i2c.h"
#include "pxi.h"
#include "svc.h"
#include "sd.h"
#include "ring.h"

static void fail(pxi_msg_t *r) { r->cmd = PXI_CMD_ERROR; r->len = 4; r->args[0] = (uint32_t)PXI_ERR_PROTO; }

static void hid_svc(const pxi_msg_t *q, pxi_msg_t *r)
{
    switch (q->cmd) {
    case HID_CMD_BUTTONS:
        r->len = 12;
        r->args[0] = hid_pressed(HID_PAD);
        r->args[1] = CFG11_SOCINFO;
        r->args[2] = HID_PAD;                  /* raw, for diagnostics */
        break;
    case HID_CMD_CODEC_INIT:
        r->len = 4;
        r->args[0] = (uint32_t)codec_init();
        break;
    case HID_CMD_CODEC_READ: {
        uint8_t buf[CDC_ADC_BYTES], r26;
        int st = codec_read(buf, &r26);
        r->len = 16;
        r->args[0] = (uint32_t)st | ((uint32_t)r26 << 8);
        if (st == CODEC_OK) {
            cdc_adc_t a; int32_t x, y; uint16_t rx, ry;
            cdc_decode(buf, &a);
            cdc_cpad(&a, &x, &y, &rx, &ry);
            r->args[1] = (uint32_t)a.tx[0] | ((uint32_t)a.ty[0] << 16);
            r->args[2] = (uint32_t)rx | ((uint32_t)ry << 16);
        }
        break;
    }
    default: fail(r);
    }
}

static uint32_t bus_base(uint32_t n) { return n == 2 ? I2C_BUS2_BASE : I2C_BUS1_BASE; }

static void mcu_svc(const pxi_msg_t *q, pxi_msg_t *r)
{
    switch (q->cmd) {
    case MCU_CMD_PROBE: {                /* args[0] = bus 1/2 */
        mcu_diag_t d;
        mcu_probe(bus_base(q->args[0]), &d);
        r->len = 8;
        r->args[0] = d.ok | ((uint32_t)d.ver << 8) | ((uint32_t)d.pct << 16) | ((uint32_t)d.flags << 24);
        r->args[1] = d.cnt;
        break;
    }
    case MCU_CMD_STATUS: {               /* args[0] = bus 1/2 */
        uint32_t base = bus_base(q->args[0]);
        uint8_t pct = 0, fl = 0, ev = 0;
        uint32_t bad = 0;
        if (!mcu_read(base, MCU_REG_BATTERY_PCT, &pct)) bad |= 1;
        if (!mcu_read(base, MCU_REG_FLAGS, &fl))        bad |= 2;
        if (!mcu_read(base, MCU_REG_EVENTS, &ev))       bad |= 4;
        r->len = 8;
        r->args[0] = bad;
        r->args[1] = (uint32_t)pct | ((uint32_t)fl << 8) | ((uint32_t)ev << 16);
        break;
    }
    case MCU_CMD_LED: {                  /* args[0] = rgb, args[1] = bus 1/2 */
        uint8_t p[MCU_LED_BYTES];
        led_pattern_solid((uint8_t)q->args[0], (uint8_t)(q->args[0] >> 8), (uint8_t)(q->args[0] >> 16), p);
        r->len = 4;
        r->args[0] = (uint32_t)mcu_write_led(bus_base(q->args[1]), p);
        break;
    }
    default: fail(r);
    }
}

static void sd_svc(const pxi_msg_t *q, pxi_msg_t *r)
{
    sd_info_t i;
    switch (q->cmd) {
    case SD_CMD_INIT: {
        int rc = sd_init();
        sd_info(&i);
        r->len = 16;
        r->args[0] = (uint32_t)(rc & 0xFF) | (i.stage << 8) | (i.mode << 16) | (i.name5 << 24);
        r->args[1] = i.sectors;
        r->args[2] = i.flags | (i.rca << 16);
        r->args[3] = i.name4;
        break;
    }
    case SD_CMD_READ: {
        uint32_t n = q->args[1];
        if (!n || n > SD_BUF_SECTORS) { fail(r); break; }
        static uint32_t stage[SD_BUF_SECTORS * 128] __attribute__((aligned(32)));   /* ARM9-private RAM: the SD transfer never writes AXIWRAM directly */
        int rc = sd_read(q->args[0], n, stage);
        if (rc == 0) {
            volatile uint32_t *dst = (volatile uint32_t *)SD_BUF_BASE;
            for (uint32_t k = 0; k < n * 128; k++) dst[k] = stage[k];
            ring_hook_clean((const void *)SD_BUF_BASE, n << 9);
        }
        r->len = 12;
        r->args[0] = (uint32_t)rc;
        sd_last(&r->args[1], &r->args[2]);
        break;
    }
    case SD_CMD_DIAG:
        sd_info(&i);
        r->len = 16;
        r->args[0] = i.status_now;
        r->args[1] = (i.retries & 0xFFu) | ((i.reinits & 0xFFu) << 8) | ((i.combo & 0xFFu) << 16) | ((i.vfy & 0xFFu) << 24);
        r->args[2] = i.clkctl | (i.opt << 16); r->args[3] = i.datactl | (i.d32irq << 16);
        break;
    case SD_CMD_DUMP:
        r->len = 16;
        sd_dump(q->args[0], q->args[1], r->args);
        break;
    case SD_CMD_FAILLOG2: {
        sd_faillog2_t f;
        sd_faillog2(&f);
        r->len = 16;
        r->args[0] = f.lba; r->args[1] = f.where | (f.blk << 8) | (f.n << 16); r->args[2] = f.clk_opt; r->args[3] = f.cnt;
        break;
    }
    case SD_CMD_FAILLOG: {
        sd_faillog_t f;
        sd_faillog(&f);
        r->len = 16;
        r->args[0] = f.valid | (f.rc << 8) | (f.idle << 16);
        r->args[1] = f.status; r->args[2] = f.errd; r->args[3] = f.d32dctl;
        break;
    }
    case SD_CMD_MODELOG: {
        sd_modelog_t m;
        sd_modelog(q->args[0], &m);
        r->len = 16;
        r->args[0] = m.step | (m.rc << 8) | (m.pass << 16) | (m.mode << 24) | (m.clk << 26) | (m.settle << 31);   /* clk code is 1 or 4: fits 5 bits */
        r->args[1] = m.status; r->args[2] = m.errd; r->args[3] = m.d32dctl;
        break;
    }
    default: fail(r);
    }
}

/* Returns 1 if handled. SYS ping stays in main.c. */
void arm9_svc_handle(const pxi_msg_t *q, pxi_msg_t *r)
{
    if (q->service == PXI_SVC_HID) hid_svc(q, r);
    else if (q->service == PXI_SVC_MCU) mcu_svc(q, r);
    else if (q->service == PXI_SVC_SD) sd_svc(q, r);
    else fail(r);
}
