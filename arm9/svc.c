/* ARM9 PXI services: HID (buttons, SPI TSC) and MCU (I2C). Request/reply layout in include/pxi_proto.h and docs/input.md. */
#include <stdint.h>
#include "hw/hid.h"
#include "hw/mcu.h"
#include "pxi.h"
#include "svc.h"

static void fail(pxi_msg_t *r) { r->cmd = PXI_CMD_ERROR; r->len = 4; r->args[0] = (uint32_t)PXI_ERR_PROTO; }

static void hid_svc(const pxi_msg_t *q, pxi_msg_t *r)
{
    switch (q->cmd) {
    case HID_CMD_BUTTONS:
        r->len = 8;
        r->args[0] = hid_pressed(HID_PAD);
        r->args[1] = CFG11_SOCINFO;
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

static void mcu_svc(const pxi_msg_t *q, pxi_msg_t *r)
{
    switch (q->cmd) {
    case MCU_CMD_INIT:
        r->len = 4;
        mcu_init();
        r->args[0] = mcu_bus();
        break;
    case MCU_CMD_STATUS: {
        uint8_t pct = 0, fl = 0, ev = 0;
        uint32_t bad = 0;
        if (!mcu_read(MCU_REG_BATTERY_PCT, &pct)) bad |= 1;
        if (!mcu_read(MCU_REG_FLAGS, &fl))        bad |= 2;
        if (!mcu_read(MCU_REG_EVENTS, &ev))       bad |= 4;
        r->len = 8;
        r->args[0] = bad;
        r->args[1] = (uint32_t)pct | ((uint32_t)fl << 8) | ((uint32_t)ev << 16);
        break;
    }
    case MCU_CMD_LED: {
        uint8_t p[MCU_LED_BYTES];
        led_pattern_solid((uint8_t)q->args[0], (uint8_t)(q->args[0] >> 8), (uint8_t)(q->args[0] >> 16), p);
        r->len = 4;
        r->args[0] = (uint32_t)mcu_write_led(p);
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
    else fail(r);
}
