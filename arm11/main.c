/* ARM11 side (M2): MMU+vectors, GIC, private timer, PXI; polls ARM9 HID/MCU services and shows live input. */
#include <stdint.h>
#include "fb.h"
#include "hw/lcd.h"
#include "hw/mpcore.h"
#include "pxi.h"
#include "sys.h"
#include "parse.h"
#include "hw/hid.h"
#include "hw/mcu.h"
#include "../ui/text.h"

void mmu_init(void);
void gic_init(void);
void arm11_timer_init(void);
void arm11_timer_irq(void);
extern volatile uint32_t arm11_ms, arm11_sec;

static fb_t top, bot;
static int have_top;

void arm11_irq(void)
{
    for (;;) {
        uint32_t raw = GICC_IAR, id = raw & 0x3FFu;
        if (id >= 0x3FEu) break;                 /* 0x3FF = spurious */
        if (id == IRQ11_TIMER) arm11_timer_irq();
        else if (id == IRQ11_PXI_NE) pxi_irq();
        GICC_EOIR = raw;
    }
}

void arm11_fault(uint32_t type, uint32_t lr)
{
    pxi_sync_set((uint8_t)(PXI_ST_FAULT_BASE | (type & 0xF)));
    if (have_top) {
        char b[12];
        fb_rect(&top, 0, 0, top.width, top.height, 0xA00000);
        text_draw(&top, 8, 8, 3, 0xFFFFFF, "ARM11 EXCEPTION");
        text_draw(&top, 8, 48, 2, 0xFFFFFF, "TYPE:");
        text_draw(&top, 80, 48, 2, 0xFFFFFF, fmt_u32(b, type));
        text_draw(&top, 8, 72, 2, 0xFFFFFF, "LR:");
        text_draw(&top, 56, 72, 2, 0xFFFFFF, fmt_hex32(b, lr));
    }
    for (;;) { }
}

#define BG 0x101030
#define BOT_BG 0x202020

static void line(uint32_t y, const char *label, const char *val, uint32_t color)
{
    char s[40]; uint32_t n = 0;
    for (const char *p = label; *p && n < 20; p++) s[n++] = *p;
    for (const char *p = val;   *p && n < 33; p++) s[n++] = *p;
    s[n] = 0;
    fb_rect(&top, 8, y, 384, 16, BG);
    text_draw(&top, 8, y, 2, color, s);
}

/* signed decimal into buf (>= 12 bytes), no division */
static char *fmt_s32(char *buf, int32_t v)
{
    char t[12];
    if (v < 0) { buf[0] = '-'; fmt_u32(t, (uint32_t)(-v)); }
    else       { buf[0] = '+'; fmt_u32(t, (uint32_t)v); }
    uint32_t i = 0; while (t[i]) { buf[i + 1] = t[i]; i++; }
    buf[i + 1] = 0;
    return buf;
}

static void cat(char *d, uint32_t cap, const char *s)
{
    uint32_t n = 0; while (d[n]) n++;
    while (*s && n + 1 < cap) d[n++] = *s++;
    d[n] = 0;
}

static const char key_names[12] = { 'A', 'B', 'S', 'T', 'R', 'L', 'U', 'D', 'r', 'l', 'X', 'Y' };
/* A B Select Start dpad-Right Left Up Down R L X Y: letters shown as A B s t > < ^ v R L X Y */
static const char key_glyph[12] = { 'A', 'B', 's', 'S', '>', '<', '^', 'v', 'R', 'L', 'X', 'Y' };

static const char *err_name(int rc)
{
    switch (rc) {
    case PXI_OK:          return "OK";
    case PXI_ERR_TIMEOUT: return "TIMEOUT";
    case PXI_ERR_FULL:    return "RING FULL";
    case PXI_ERR_REMOTE:  return "ARM9 FAULT";
    case PXI_ERR_PROTO:   return "BAD REPLY";
    case PXI_ERR_CORRUPT: return "RING CORRUPT";
    default:              return "ERROR";
    }
}

static const char *codec_name(uint32_t st)
{
    switch (st) {
    case 0: return "OK";
    case 1: return "NOT READY";
    case 2: return "SPI ERROR";
    case 3: return "NO NEW DATA";
    default: return "?";
    }
}

static void marker(const fb_t *fb, uint32_t x, uint32_t y, uint32_t c)
{
    uint32_t x0 = x >= 5 ? x - 5 : 0, y0 = y >= 5 ? y - 5 : 0;
    fb_rect(fb, x0, y0, 11, 11, c);
}

static int call(uint16_t svc, uint16_t cmd, uint32_t a0, pxi_msg_t *rep, uint32_t tmo)
{
    uint32_t args[4] = { a0, 0, 0, 0 };
    return pxi11_call(svc, cmd, args, rep, tmo);
}

void arm11_main(void)
{
    if (fb_init(&top, (volatile uint32_t *)PDC0_BASE, SCREEN_TOP_W, SCREEN_H) == 0) {
        have_top = 1;
        fb_rect(&top, 0, 0, top.width, top.height, BG);
    }
    int have_bot = (fb_init(&bot, (volatile uint32_t *)PDC1_BASE, SCREEN_BOT_W, SCREEN_H) == 0);
    if (have_bot) {
        fb_rect(&bot, 0, 0, bot.width, bot.height, BOT_BG);
        fb_rect(&bot, 0, 0, bot.width, 2, 0xFFFFFF); fb_rect(&bot, 0, bot.height - 2, bot.width, 2, 0xFFFFFF);
        fb_rect(&bot, 0, 0, 2, bot.height, 0xFFFFFF); fb_rect(&bot, bot.width - 2, 0, 2, bot.height, 0xFFFFFF);
    }

    mmu_init();
    gic_init();
    arm11_timer_init();
    pxi_hw_init();
    __asm__ volatile("cpsie i");

    if (have_top) text_draw(&top, 8, 6, 3, 0xFFFFFF, "TESSERA M2");
    line(40, "PXI: ", "WAITING FOR ARM9", 0xFFFF00);
    int rc = pxi11_start(1500);
    int link = (rc == PXI_OK);
    uint32_t calls = 0, errs = 0;

    pxi_msg_t rep;
    int mcu_bus = -1, codec_ok = -1;           /* -1 = not tried yet */
    uint32_t last_hid = 0, last_mcu = 0, last_retry = 0, last_ui = 0;
    uint32_t pressed = 0, prev_pressed = 0, socinfo = 0;
    uint32_t cdc_st = 99, cdc_r26 = 0, rtx = 0, rty = 0, rcx = 0, rcy = 0;
    touch_t tch = { 0, 0, 0, 0, 0 };
    int32_t cpx = 0, cpy = 0;
    uint32_t mcu_bad = 0, batt = 0, mflags = 0;
    mcu_state_t ms = { 0, 0, 0, 0 };
    int mcu_valid = 0;
    uint32_t n_power = 0, n_home = 0, n_long = 0, lid_events = 0;
    const char *last_ev = "NONE";
    uint32_t led_idx = 0; int led_set = 0, led_rc = 0;
    int dirty = 1;
    uint32_t mk_x = 0, mk_y = 0; int mk_on = 0;

    if (link) {
        rc = call(PXI_SVC_MCU, MCU_CMD_INIT, 0, &rep, 3000);
        mcu_bus = (rc == PXI_OK) ? (int)rep.args[0] : 0;
        rc = call(PXI_SVC_HID, HID_CMD_CODEC_INIT, 0, &rep, 1000);
        codec_ok = (rc == PXI_OK && rep.args[0] == 1);
        dirty = 1;
    }

    for (;;) {
        uint32_t now = arm11_ms;

        if (!link) {
            if ((uint32_t)(now - last_retry) >= 2000) {
                last_retry = now;
                rc = pxi11_start(500);
                link = (rc == PXI_OK);
                dirty = 1;
            }
        } else {
            if ((uint32_t)(now - last_hid) >= 16) {
                last_hid = now;
                rc = call(PXI_SVC_HID, HID_CMD_BUTTONS, 0, &rep, 50);
                calls++;
                if (rc == PXI_OK) { pressed = rep.args[0]; socinfo = rep.args[1]; } else errs++;
                if (codec_ok == 1) {
                    rc = call(PXI_SVC_HID, HID_CMD_CODEC_READ, 0, &rep, 50);
                    calls++;
                    if (rc == PXI_OK) {
                        cdc_st = rep.args[0] & 0xFFu; cdc_r26 = (rep.args[0] >> 8) & 0xFFu;
                        if (cdc_st == 0) {
                            rtx = rep.args[1] & 0xFFFFu; rty = rep.args[1] >> 16;
                            rcx = rep.args[2] & 0xFFFFu; rcy = rep.args[2] >> 16;
                            touch_from_raw((uint16_t)rtx, (uint16_t)rty, &tch);
                            cpad_from_raw((uint16_t)rcx, (uint16_t)rcy, &cpx, &cpy);
                        }
                    } else errs++;
                }
                /* button edges -> LED (A next colour, B previous, X off) */
                uint32_t edge = pressed & ~prev_pressed;
                prev_pressed = pressed;
                if (edge && mcu_bus > 0 && (edge & (KEY_A | KEY_B | KEY_X))) {
                    if (edge & KEY_A) led_idx = (led_idx + 1) % LED_COLOR_COUNT;
                    else if (edge & KEY_B) led_idx = (led_idx + LED_COLOR_COUNT - 1) % LED_COLOR_COUNT;
                    else led_idx = 0;
                    uint8_t r, g, b;
                    led_color(led_idx, &r, &g, &b);
                    rc = call(PXI_SVC_MCU, MCU_CMD_LED, (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16), &rep, 200);
                    calls++;
                    led_rc = (rc == PXI_OK && rep.args[0] == 1);
                    led_set = 1;
                    if (rc != PXI_OK) errs++;
                }
                dirty = 1;
            }
            if (mcu_bus > 0 && (uint32_t)(now - last_mcu) >= 200) {
                last_mcu = now;
                rc = call(PXI_SVC_MCU, MCU_CMD_STATUS, 0, &rep, 100);
                calls++;
                if (rc == PXI_OK) {
                    mcu_bad = rep.args[0];
                    batt = rep.args[1] & 0xFFu; mflags = (rep.args[1] >> 8) & 0xFFu;
                    uint32_t ev = (rep.args[1] >> 16) & 0xFFu;
                    if (!(mcu_bad & 3u)) { mcu_decode_flags((uint8_t)batt, (uint8_t)mflags, &ms); mcu_valid = 1; }
                    if (!(mcu_bad & 4u)) {
                        if (ev & MCU_EV_POWER_PRESS) { n_power++; last_ev = "POWER BUTTON"; }
                        if (ev & MCU_EV_POWER_LONG)  { n_long++;  last_ev = "POWER LONG HOLD"; }
                        if (ev & MCU_EV_HOME_PRESS)  { n_home++;  last_ev = "HOME PRESS"; }
                        if (ev & MCU_EV_SHELL_CLOSE) { lid_events++; last_ev = "LID CLOSED"; }
                        if (ev & MCU_EV_SHELL_OPEN)  { lid_events++; last_ev = "LID OPENED"; }
                    }
                } else errs++;
                dirty = 1;
            }
        }

        if (have_top && dirty && (uint32_t)(now - last_ui) >= 33) {
            last_ui = now; dirty = 0;
            char b[24], t[48];
            if (!link) line(40, "PXI: ", err_name(rc), 0xFF4040);
            else {
                b[0] = 0; cat(b, sizeof b, "OK  CALLS "); fmt_u32(t, calls); cat(b, sizeof b, t);
                cat(b, sizeof b, " ERR "); fmt_u32(t, errs); cat(b, sizeof b, t);
                line(40, "PXI: ", b, errs ? 0xFFC040 : 0x40FF40);
            }
            /* buttons */
            t[0] = 0; uint32_t n = 0;
            for (uint32_t k = 0; k < 12 && n < 30; k++) { t[n++] = (pressed & (1u << k)) ? key_glyph[k] : '.'; t[n++] = ' '; }
            t[n] = 0;
            line(62, "BTN ", t, pressed ? 0xFFFF40 : 0xA0A0A0);
            (void)key_names;
            /* circle pad */
            if (codec_ok != 1)             line(82, "CPAD: ", codec_ok == 0 ? "INIT FAILED" : "...", 0xFF8080);
            else if (cdc_st != 0) {
                t[0] = 0; cat(t, sizeof t, codec_name(cdc_st)); cat(t, sizeof t, " R26 "); fmt_hex32(b, cdc_r26); cat(t, sizeof t, b + 6);
                line(82, "CPAD: ", t, 0xFF8080);
            }
            else {
                t[0] = 0; cat(t, sizeof t, "X"); fmt_s32(b, cpx); cat(t, sizeof t, b);
                cat(t, sizeof t, " Y"); fmt_s32(b, cpy); cat(t, sizeof t, b);
                line(82, "CPAD: ", t, 0xFFFFFF);
            }
            /* touch */
            if (codec_ok != 1 || cdc_st != 0)  line(102, "TOUCH: ", "NO DATA", 0xFF8080);
            else if (tch.down) {
                t[0] = 0; cat(t, sizeof t, "X "); fmt_u32(b, tch.x); cat(t, sizeof t, b);
                cat(t, sizeof t, " Y "); fmt_u32(b, tch.y); cat(t, sizeof t, b);
                line(102, "TOUCH: ", t, 0x40FF40);
            } else line(102, "TOUCH: ", "NONE", 0xA0A0A0);
            /* raw codec words, for verifying the (unverified) decode on hardware */
            t[0] = 0; fmt_hex32(b, rtx); cat(t, sizeof t, b + 4);
            cat(t, sizeof t, " "); fmt_hex32(b, rty); cat(t, sizeof t, b + 4);
            cat(t, sizeof t, " "); fmt_hex32(b, rcx); cat(t, sizeof t, b + 4);
            cat(t, sizeof t, " "); fmt_hex32(b, rcy); cat(t, sizeof t, b + 4);
            line(122, "RAW ", t, 0x808080);
            /* lid / battery */
            if (mcu_bus < 0) line(142, "LID: ", "...", 0xA0A0A0);
            else if (mcu_bus == 0) line(142, "MCU: ", "NOT FOUND", 0xFF4040);
            else if (!mcu_valid) line(142, "MCU: ", "READ FAILED", 0xFF4040);
            else {
                line(142, "LID: ", ms.shell_open ? "OPEN" : "CLOSED", 0xFFFFFF);
                t[0] = 0; fmt_u32(b, ms.pct); cat(t, sizeof t, b); cat(t, sizeof t, "%");
                cat(t, sizeof t, ms.charging ? "  CHARGING" : "  NOT CHARGING");
                cat(t, sizeof t, ms.adapter ? "  AC" : "");
                line(162, "BATT: ", t, 0xFFFFFF);
            }
            t[0] = 0; fmt_hex32(b, mflags); cat(t, sizeof t, "FLAGS "); cat(t, sizeof t, b + 6);
            cat(t, sizeof t, " EV "); fmt_u32(b, n_power); cat(t, sizeof t, b);
            cat(t, sizeof t, "/"); fmt_u32(b, n_home); cat(t, sizeof t, b);
            cat(t, sizeof t, "/"); fmt_u32(b, lid_events); cat(t, sizeof t, b);
            line(182, "MCU ", t, 0x808080);
            line(202, "LAST EVENT: ", last_ev, 0xC0C0FF);
            if (mcu_bus <= 0) line(222, "LED: ", "UNAVAILABLE", 0xFF8080);
            else if (!led_set) line(222, "LED: ", "A NEXT  B PREV  X OFF", 0xA0A0A0);
            else {
                t[0] = 0; cat(t, sizeof t, led_color_name(led_idx)); cat(t, sizeof t, led_rc ? "" : "  WRITE FAILED");
                line(222, "LED: ", t, led_rc ? 0x40FF40 : 0xFF4040);
            }
            if (have_bot) {
                if (mk_on) marker(&bot, mk_x, mk_y, BOT_BG);
                mk_on = 0;
                if (codec_ok == 1 && cdc_st == 0 && tch.down) { mk_x = tch.x; mk_y = tch.y; marker(&bot, mk_x, mk_y, 0x40FF40); mk_on = 1; }
            }
            /* New 3DS: ZL/ZR/C-Stick not implemented (stub), only reported */
            if (soc_is_new3ds((uint16_t)socinfo)) text_draw(&top, 300, 6, 2, 0xFFC040, "NEW 3DS");
        }

        if (now != 0) __asm__ volatile("wfi");
    }
}
