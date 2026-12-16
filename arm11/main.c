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
#include "hw/i2c.h"
#include "../arm9/svc.h"
#include "../ui/text.h"
#include "sdui.h"
#include "../gfx/gfx.h"

void gic_init(void);
void arm11_timer_init(void);
void arm11_timer_irq(void);
extern volatile uint32_t arm11_ms, arm11_sec;

static fb_t top, bot;
static int have_top;
/* M5: while the home screen runs, the visible buffer changes every frame; kpanic and the heartbeat must follow it. */
gfx_t *kgfx_top, *kgfx_bot;
volatile int gfx_home_active;
void screens_set_front(const fb_t *t, const fb_t *b) { top = *t; bot = *b; }

#include "../kernel/vm.h"
#include "../kernel/palloc.h"
#include "../kernel/sched.h"
#include "../kernel/ktest.h"
#include "plat.h"
#include "kmon.h"
#include "home.h"

volatile int pxi_link_up;

/* Progress bar on the top screen, bottom row: square n lit = stage n reached (0 fb, 1 pool test, 2 MMU on, 3 GIC, 4 timer, 5 PXI hw,
 * 6 sched init, 7 threads created, 8 IRQs on, 9 first thread runs, 10 first IRQ taken, 11 tick 1 ms, 12 tick 100 ms, 13 tick 1 s,
 * 14 app thread, 15 PXI attached; row 2 (yellow): 16+k = self-test k started, 30/31 = tick 250/500 ms; row 3 (red): 32 user fault
 * handled, 33 first syscall, 34 self-tests finished). Plain pixel writes, no dependency on the scheduler. */
void dbg_mark(uint32_t n)
{
    /* drawn right of centre on the top screen (the left half was found clipped on hardware) and on the bottom screen too */
    uint32_t row = n >> 4, k = n & 15u, y = 226 - 12 * row, col = row == 0 ? 0x20FF20 : row == 1 ? 0xFFFF20 : 0xFF2020;
    if (have_top) fb_rect(&top, 200 + 11 * k, y, 9, 9, col);
    if (bot.base) fb_rect(&bot, 100 + 13 * k, y, 10, 10, col);
}
uint32_t kinfo_pool_base;

/* Kernel panic: red top screen with what we know, PXI sync byte tells the ARM9 side. Never returns. */
void kpanic(const char *why, uint32_t a, uint32_t b, uint32_t c, const char *thread)
{
    pxi_sync_set((uint8_t)(PXI_ST_FAULT_BASE | 0xFu));
    if (kgfx_top) top = gfx_front_fb(kgfx_top);
    if (kgfx_bot) bot = gfx_front_fb(kgfx_bot);
    if (have_top) {
        char s[12];
        fb_rect(&top, 0, 0, top.width, top.height, 0xA00000);
        text_draw(&top, 8, 8, 2, 0xFFFFFF, "TESSERA KERNEL PANIC");
        text_draw(&top, 8, 36, 2, 0xFFFFFF, why);
        text_draw(&top, 8, 64, 2, 0xFFFFFF, "THREAD:"); text_draw(&top, 120, 64, 2, 0xFFFFFF, thread);
        text_draw(&top, 8, 90, 2, 0xFFFFFF, "PC:");     text_draw(&top, 56, 90, 2, 0xFFFFFF, fmt_hex32(s, a));
        text_draw(&top, 8, 116, 2, 0xFFFFFF, "ADDR:");  text_draw(&top, 80, 116, 2, 0xFFFFFF, fmt_hex32(s, b));
        text_draw(&top, 8, 142, 2, 0xFFFFFF, "STATUS:"); text_draw(&top, 120, 142, 2, 0xFFFFFF, fmt_hex32(s, c));
        text_draw(&top, 8, 180, 1, 0xFFC0C0, "PHOTOGRAPH THIS SCREEN. HOLD POWER TO TURN OFF.");
    }
    for (;;) __asm__ volatile("wfi");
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

static int call2(uint16_t svc, uint16_t cmd, uint32_t a0, uint32_t a1, pxi_msg_t *rep, uint32_t tmo)
{
    uint32_t args[4] = { a0, a1, 0, 0 };
    return pxi11_call(svc, cmd, args, rep, tmo);
}
static int call(uint16_t svc, uint16_t cmd, uint32_t a0, pxi_msg_t *rep, uint32_t tmo) { return call2(svc, cmd, a0, 0, rep, tmo); }

/* ---- MCU / codec path selection. M2 hardware test: ARM9 I2C bus 1 returned zeros and ARM9 SPI returned 0xFF, so every
 * (CPU, bus) combination is probed and the first plausible one is used. Probes are read-only. ---- */
enum { CPU_NONE = 0, CPU_A9 = 9, CPU_A11 = 11 };
typedef struct { int cpu; uint32_t bus; mcu_diag_t d; int rc; } mprobe_t;
static mprobe_t mp[4];                         /* A9.B1 A9.B2 A11.B1 A11.B2 */
static int mcu_cpu = CPU_NONE; static uint32_t mcu_busno;

static uint32_t base_of(uint32_t bus) { return bus == 2 ? I2C_BUS2_BASE : I2C_BUS1_BASE; }

static int mcu_plausible(const mprobe_t *p) { return p->d.ok == 7 && p->d.pct >= 1 && p->d.pct <= 100; }

static void mcu_probe_all(void)
{
    pxi_msg_t rep;
    for (int i = 0; i < 4; i++) {
        mp[i].cpu = (i < 2) ? CPU_A9 : CPU_A11;
        mp[i].bus = (i & 1) + 1;
        mp[i].rc = 0;
        if (mp[i].cpu == CPU_A9) {
            int rc = call(PXI_SVC_MCU, MCU_CMD_PROBE, mp[i].bus, &rep, 1500);
            mp[i].rc = rc;
            if (rc == PXI_OK) {
                mp[i].d.ok = rep.args[0] & 0xFFu; mp[i].d.ver = (rep.args[0] >> 8) & 0xFFu;
                mp[i].d.pct = (rep.args[0] >> 16) & 0xFFu; mp[i].d.flags = (rep.args[0] >> 24) & 0xFFu;
                mp[i].d.cnt = rep.args[1] & 0xFFu;
            } else { mp[i].d.ok = 0; mp[i].d.ver = mp[i].d.pct = mp[i].d.flags = mp[i].d.cnt = 0; }
        } else {
            mcu_probe(base_of(mp[i].bus), &mp[i].d);
        }
    }
    mcu_cpu = CPU_NONE;
    for (int i = 0; i < 4 && mcu_cpu == CPU_NONE; i++)
        if (mcu_plausible(&mp[i])) { mcu_cpu = mp[i].cpu; mcu_busno = mp[i].bus; }
}

/* status read: bad mask, pct, flags, events */
static int mcu_status(uint32_t *bad, uint32_t *pct, uint32_t *fl, uint32_t *ev)
{
    if (mcu_cpu == CPU_A11) {
        uint8_t p = 0, f = 0, e = 0; uint32_t b = 0, base = base_of(mcu_busno);
        if (!mcu_read(base, MCU_REG_BATTERY_PCT, &p)) b |= 1;
        if (!mcu_read(base, MCU_REG_FLAGS, &f)) b |= 2;
        if (!mcu_read(base, MCU_REG_EVENTS, &e)) b |= 4;
        *bad = b; *pct = p; *fl = f; *ev = e;
        return PXI_OK;
    }
    pxi_msg_t rep;
    int rc = call(PXI_SVC_MCU, MCU_CMD_STATUS, mcu_busno, &rep, 100);
    if (rc != PXI_OK) return rc;
    *bad = rep.args[0]; *pct = rep.args[1] & 0xFFu; *fl = (rep.args[1] >> 8) & 0xFFu; *ev = (rep.args[1] >> 16) & 0xFFu;
    return PXI_OK;
}

static int mcu_led(uint32_t rgb)
{
    if (mcu_cpu == CPU_A11) {
        uint8_t p[MCU_LED_BYTES];
        led_pattern_solid((uint8_t)rgb, (uint8_t)(rgb >> 8), (uint8_t)(rgb >> 16), p);
        return mcu_write_led(base_of(mcu_busno), p);
    }
    pxi_msg_t rep;
    int rc = call2(PXI_SVC_MCU, MCU_CMD_LED, rgb, mcu_busno, &rep, 300);
    return rc == PXI_OK && rep.args[0] == 1;
}

/* codec: which CPU owns it */
static int cdc_cpu = CPU_NONE;
static uint32_t cdc_diag[2];                   /* [0] A11, [1] A9: status | r26<<8 | init_ok<<16 */

static void codec_select(void)
{
    uint8_t buf[CDC_ADC_BYTES], r26 = 0xFF;
    pxi_msg_t rep;
    cdc_cpu = CPU_NONE;
    int ok = codec_init();
    int st = codec_read(buf, &r26);
    cdc_diag[0] = (uint32_t)st | ((uint32_t)r26 << 8) | ((uint32_t)ok << 16);
    if (ok && r26 != 0xFF && st != CODEC_SPI_ERR) { cdc_cpu = CPU_A11; return; }
    int rc = call(PXI_SVC_HID, HID_CMD_CODEC_INIT, 0, &rep, 1000);
    ok = (rc == PXI_OK && rep.args[0] == 1);
    rc = call(PXI_SVC_HID, HID_CMD_CODEC_READ, 0, &rep, 200);
    st = (rc == PXI_OK) ? (int)(rep.args[0] & 0xFFu) : 9;
    uint32_t r = (rc == PXI_OK) ? ((rep.args[0] >> 8) & 0xFFu) : 0xFFu;
    cdc_diag[1] = (uint32_t)st | (r << 8) | ((uint32_t)ok << 16);
    if (ok && r != 0xFF && st != CODEC_SPI_ERR && st != 9) cdc_cpu = CPU_A9;
}

/* returns PXI_OK if a reply was obtained; sets st/r26 and raw values when st == CODEC_OK */
static int codec_poll(uint32_t *st, uint32_t *r26, uint32_t *tx, uint32_t *ty, uint32_t *cx, uint32_t *cy)
{
    if (cdc_cpu == CPU_A11) {
        uint8_t buf[CDC_ADC_BYTES], r = 0xFF;
        int c = codec_read(buf, &r);
        *st = (uint32_t)c; *r26 = r;
        if (c == CODEC_OK) {
            cdc_adc_t a; int32_t x, y; uint16_t rx, ry;
            cdc_decode(buf, &a); cdc_cpad(&a, &x, &y, &rx, &ry);
            *tx = a.tx[0]; *ty = a.ty[0]; *cx = rx; *cy = ry;
        }
        return PXI_OK;
    }
    pxi_msg_t rep;
    int rc = call(PXI_SVC_HID, HID_CMD_CODEC_READ, 0, &rep, 50);
    if (rc != PXI_OK) return rc;
    *st = rep.args[0] & 0xFFu; *r26 = (rep.args[0] >> 8) & 0xFFu;
    if (*st == 0) { *tx = rep.args[1] & 0xFFFFu; *ty = rep.args[1] >> 16; *cx = rep.args[2] & 0xFFFFu; *cy = rep.args[2] >> 16; }
    return PXI_OK;
}

/* M6 home screen touch (opt-in from the menu): the codec path is chosen the first time; after that one read per frame */
int home_touch_start(void)
{
    if (cdc_cpu == CPU_NONE) codec_select();
    return cdc_cpu != CPU_NONE;
}
int home_touch_read(uint32_t *x, uint32_t *y)
{
    uint32_t st = 99, r26 = 0, tx = 0, ty = 0, cx = 0, cy = 0;
    touch_t t;
    if (cdc_cpu == CPU_NONE || codec_poll(&st, &r26, &tx, &ty, &cx, &cy) != PXI_OK || st != 0) return 0;
    touch_from_raw((uint16_t)tx, (uint16_t)ty, &t);
    *x = t.x; *y = t.y;
    return t.down;
}
uint32_t plat_keys(void) { return hid_pressed(HID_PAD); }

static void dline(uint32_t y, const char *s, uint32_t color)
{
    fb_rect(&bot, 8, y, 304, 10, BOT_BG);
    text_draw(&bot, 8, y, 1, color, s);
}
static void hex2(char *d, uint32_t v) { char h[9]; fmt_hex32(h, v); d[0] = h[6]; d[1] = h[7]; d[2] = 0; }

static void app_main(void *arg)
{
    (void)arg;
    dbg_mark(14);
    int have_bot = bot.base != 0;
    if (have_top) text_draw(&top, 8, 6, 3, 0xFFFFFF, "TESSERA M2");
    line(40, "PXI: ", "WAITING FOR ARM9", 0xFFFF00);
    int rc = pxi11_start(1500);
    int link = (rc == PXI_OK);
    uint32_t calls = 0, errs = 0;

    pxi_msg_t rep;
    uint32_t last_hid = 0, last_mcu = 0, last_retry = 0, last_ui = 0, last_diag = 0xFFFFFFFFu, last_sel = 0;
    uint32_t pressed = 0, prev_pressed = 0, socinfo = 0, hid_raw9 = 0xFFFF;
    uint32_t cdc_st = 99, cdc_r26 = 0, rtx = 0, rty = 0, rcx = 0, rcy = 0;
    touch_t tch = { 0, 0, 0, 0, 0 };
    int32_t cpx = 0, cpy = 0;
    uint32_t mcu_bad = 0, batt = 0, mflags = 0;
    mcu_state_t ms = { 0, 0, 0, 0 };
    int mcu_valid = 0, selected = 0;
    uint32_t n_power = 0, n_home = 0, n_long = 0, lid_events = 0;
    const char *last_ev = "NONE";
    uint32_t led_idx = 0; int led_set = 0, led_rc = 0;
    uint32_t rmin[4] = { 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF }, rmax[4] = { 0, 0, 0, 0 };   /* min/max raw: touchX touchY cpadX cpadY */
    int dirty = 1;
    uint32_t mk_x = 0, mk_y = 0; int mk_on = 0;

    if (link) {
        /* M3: default is the SD browser. Hold SELECT at boot for the M2 input/MCU diagnostic screen. */
        uint32_t k0 = hid_pressed(HID_PAD);
        rc = call(PXI_SVC_HID, HID_CMD_BUTTONS, 0, &rep, 200);
        if (rc == PXI_OK) k0 |= rep.args[0];
        pxi_link_up = 1;
        dbg_mark(15);
        if (!(k0 & KEY_SELECT) && have_top && have_bot) {
            kmon_run(&top, &bot);                    /* M4: kernel monitor + self-test results; START continues */
            if (!(k0 & KEY_R)) home_run(&top, &bot, !(k0 & KEY_L), !(k0 & KEY_DOWN));   /* M5 home screen; hold R at boot to skip it, L = copy present, DOWN = framebuffers strongly ordered */
            sdui_run(&top, &bot);                    /* M3 SD browser */
        }
        fb_rect(&top, 0, 0, top.width, top.height, BG);
        text_draw(&top, 8, 6, 3, 0xFFFFFF, "TESSERA M2");
        mcu_probe_all();
        codec_select();
        selected = 1; last_sel = arm11_ms;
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
            /* retry path selection every 3 s until both MCU and codec have a working path */
            if (selected && (mcu_cpu == CPU_NONE || cdc_cpu == CPU_NONE) && (uint32_t)(now - last_sel) >= 3000) {
                last_sel = now;
                if (mcu_cpu == CPU_NONE) mcu_probe_all();
                if (cdc_cpu == CPU_NONE) codec_select();
                last_diag = 0xFFFFFFFFu;
            }
            if ((uint32_t)(now - last_hid) >= 16) {
                last_hid = now;
                rc = call(PXI_SVC_HID, HID_CMD_BUTTONS, 0, &rep, 50);
                calls++;
                uint32_t raw11 = HID_PAD;                      /* ARM11 can read it too: shown for diagnosis */
                if (rc == PXI_OK) { pressed = rep.args[0]; socinfo = rep.args[1]; hid_raw9 = rep.args[2]; } else errs++;
                pressed |= hid_pressed((uint16_t)raw11);
                if (cdc_cpu != CPU_NONE) {
                    calls++;
                    if (codec_poll(&cdc_st, &cdc_r26, &rtx, &rty, &rcx, &rcy) == PXI_OK) {
                        if (cdc_st == 0) {
                            uint32_t rv[4] = { rtx & 0xFFFu, rty & 0xFFFu, rcx, rcy };
                            for (int k = 0; k < 4; k++) {
                                if (k < 2 && !(((rtx | rty) & 0xF000u) == 0 && rtx && rty)) continue;   /* ignore no-touch samples */
                                if (rv[k] < rmin[k]) rmin[k] = rv[k];
                                if (rv[k] > rmax[k]) rmax[k] = rv[k];
                            }
                            touch_from_raw((uint16_t)rtx, (uint16_t)rty, &tch);
                            cpad_from_raw((uint16_t)rcx, (uint16_t)rcy, &cpx, &cpy);
                        }
                    } else errs++;
                }
                uint32_t edge = pressed & ~prev_pressed;
                prev_pressed = pressed;
                if (edge && mcu_cpu != CPU_NONE && (edge & (KEY_A | KEY_B | KEY_X))) {
                    if (edge & KEY_A) led_idx = (led_idx + 1) % LED_COLOR_COUNT;
                    else if (edge & KEY_B) led_idx = (led_idx + LED_COLOR_COUNT - 1) % LED_COLOR_COUNT;
                    else led_idx = 0;
                    uint8_t r, g, b;
                    led_color(led_idx, &r, &g, &b);
                    calls++;
                    led_rc = mcu_led((uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16));
                    led_set = 1;
                }
                dirty = 1;
            }
            if (mcu_cpu != CPU_NONE && (uint32_t)(now - last_mcu) >= 200) {
                last_mcu = now;
                uint32_t ev;
                calls++;
                if (mcu_status(&mcu_bad, &batt, &mflags, &ev) == PXI_OK) {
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
            t[0] = 0; uint32_t n = 0;
            for (uint32_t k = 0; k < 12 && n < 30; k++) { t[n++] = (pressed & (1u << k)) ? key_glyph[k] : '.'; t[n++] = ' '; }
            t[n] = 0;
            line(62, "BTN ", t, pressed ? 0xFFFF40 : 0xA0A0A0);
            (void)key_names;
            if (cdc_cpu == CPU_NONE)       line(82, "CPAD: ", "NO CODEC PATH (SEE BOTTOM)", 0xFF8080);
            else if (cdc_st != 0) {
                t[0] = 0; cat(t, sizeof t, codec_name(cdc_st)); cat(t, sizeof t, " R26 "); fmt_hex32(b, cdc_r26); cat(t, sizeof t, b + 6);
                line(82, "CPAD: ", t, 0xFF8080);
            } else {
                t[0] = 0; cat(t, sizeof t, "X"); fmt_s32(b, cpx); cat(t, sizeof t, b);
                cat(t, sizeof t, " Y"); fmt_s32(b, cpy); cat(t, sizeof t, b);
                line(82, "CPAD: ", t, 0xFFFFFF);
            }
            if (cdc_cpu == CPU_NONE || cdc_st != 0)  line(102, "TOUCH: ", "NO DATA", 0xFF8080);
            else if (tch.down) {
                t[0] = 0; cat(t, sizeof t, "X "); fmt_u32(b, tch.x); cat(t, sizeof t, b);
                cat(t, sizeof t, " Y "); fmt_u32(b, tch.y); cat(t, sizeof t, b);
                line(102, "TOUCH: ", t, 0x40FF40);
            } else line(102, "TOUCH: ", "NONE", 0xA0A0A0);
            t[0] = 0; fmt_hex32(b, rtx); cat(t, sizeof t, b + 4);
            cat(t, sizeof t, " "); fmt_hex32(b, rty); cat(t, sizeof t, b + 4);
            cat(t, sizeof t, " "); fmt_hex32(b, rcx); cat(t, sizeof t, b + 4);
            cat(t, sizeof t, " "); fmt_hex32(b, rcy); cat(t, sizeof t, b + 4);
            line(122, "RAW ", t, 0x808080);
            if (mcu_cpu == CPU_NONE) line(142, "MCU: ", "NO PLAUSIBLE PATH (SEE BOTTOM)", 0xFF4040);
            else if (!mcu_valid) line(142, "MCU: ", "READ FAILED", 0xFF4040);
            else {
                line(142, "LID: ", ms.shell_open ? "OPEN" : "CLOSED", 0xFFFFFF);
                t[0] = 0; fmt_u32(b, ms.pct); cat(t, sizeof t, b); cat(t, sizeof t, "%");
                cat(t, sizeof t, ms.charging ? "  CHARGING" : "  NOT CHARGING");
                cat(t, sizeof t, ms.adapter ? "  AC" : "");
                line(162, "BATT: ", t, 0xFFFFFF);
            }
            t[0] = 0; cat(t, sizeof t, "FLAGS "); hex2(b, mflags); cat(t, sizeof t, b);
            cat(t, sizeof t, " EV "); fmt_u32(b, n_power); cat(t, sizeof t, b);
            cat(t, sizeof t, "/"); fmt_u32(b, n_home); cat(t, sizeof t, b);
            cat(t, sizeof t, "/"); fmt_u32(b, lid_events); cat(t, sizeof t, b);
            line(182, "MCU ", t, 0x808080);
            line(202, "LAST EVENT: ", last_ev, 0xC0C0FF);
            if (mcu_cpu == CPU_NONE) line(222, "LED: ", "UNAVAILABLE", 0xFF8080);
            else if (!led_set) line(222, "LED: ", "A NEXT  B PREV  X OFF", 0xA0A0A0);
            else {
                t[0] = 0; cat(t, sizeof t, led_color_name(led_idx)); cat(t, sizeof t, led_rc ? "" : "  WRITE FAILED");
                line(222, "LED: ", t, led_rc ? 0x40FF40 : 0xFF4040);
            }
            if (soc_is_new3ds((uint16_t)socinfo)) text_draw(&top, 300, 6, 2, 0xFFC040, "NEW 3DS");

            /* bottom screen: diagnostics (scale 1), refreshed at ~5 Hz */
            if (have_bot) {
                if (mk_on) marker(&bot, mk_x, mk_y, BOT_BG);
                mk_on = 0;
                if ((uint32_t)(now - last_diag) >= 200) {
                    last_diag = now;
                    dline(8, "DIAG (photograph this screen)", 0xFFFFFF);
                    for (int i = 0; i < 4; i++) {
                        t[0] = 0;
                        cat(t, sizeof t, mp[i].cpu == CPU_A9 ? "I2C A9 B" : "I2C A11 B"); cat(t, sizeof t, mp[i].bus == 2 ? "2" : "1");
                        if (mp[i].rc != PXI_OK) cat(t, sizeof t, " PXI ERR");
                        else {
                            cat(t, sizeof t, " ok"); hex2(b, mp[i].d.ok); cat(t, sizeof t, b);
                            cat(t, sizeof t, " v"); hex2(b, mp[i].d.ver); cat(t, sizeof t, b);
                            cat(t, sizeof t, " p"); hex2(b, mp[i].d.pct); cat(t, sizeof t, b);
                            cat(t, sizeof t, " f"); hex2(b, mp[i].d.flags); cat(t, sizeof t, b);
                            cat(t, sizeof t, " c"); hex2(b, mp[i].d.cnt); cat(t, sizeof t, b);
                        }
                        dline(24 + 12 * (uint32_t)i, t, 0xC0FFC0);
                    }
                    t[0] = 0; cat(t, sizeof t, "MCU USES: ");
                    cat(t, sizeof t, mcu_cpu == CPU_A9 ? "A9 B" : mcu_cpu == CPU_A11 ? "A11 B" : "NONE");
                    if (mcu_cpu) cat(t, sizeof t, mcu_busno == 2 ? "2" : "1");
                    dline(76, t, 0xFFFF80);
                    for (int i = 0; i < 2; i++) {
                        t[0] = 0; cat(t, sizeof t, i == 0 ? "CODEC A11 " : "CODEC A9  ");
                        cat(t, sizeof t, "st"); hex2(b, cdc_diag[i]); cat(t, sizeof t, b);
                        cat(t, sizeof t, " r26 "); hex2(b, cdc_diag[i] >> 8); cat(t, sizeof t, b);
                        cat(t, sizeof t, " init "); hex2(b, cdc_diag[i] >> 16); cat(t, sizeof t, b);
                        dline(92 + 12 * (uint32_t)i, t, 0xC0FFC0);
                    }
                    t[0] = 0; cat(t, sizeof t, "CODEC USES: ");
                    cat(t, sizeof t, cdc_cpu == CPU_A9 ? "A9" : cdc_cpu == CPU_A11 ? "A11" : "NONE");
                    dline(116, t, 0xFFFF80);
                    t[0] = 0; cat(t, sizeof t, "HID_PAD A9 "); fmt_hex32(b, hid_raw9); cat(t, sizeof t, b + 4);
                    cat(t, sizeof t, "  A11 "); fmt_hex32(b, HID_PAD); cat(t, sizeof t, b + 4);
                    cat(t, sizeof t, "  SOC "); hex2(b, socinfo); cat(t, sizeof t, b);
                    dline(132, t, 0xC0FFC0);
                    t[0] = 0; cat(t, sizeof t, "LAST PXI RC "); fmt_s32(b, rc); cat(t, sizeof t, b);
                    dline(148, t, 0xA0A0A0);
                    static const char *const nm[4] = { "TOUCH X ", "TOUCH Y ", "CPAD X ", "CPAD Y " };
                    for (int k = 0; k < 4; k++) {
                        t[0] = 0; cat(t, sizeof t, "RANGE "); cat(t, sizeof t, nm[k]);
                        if (rmin[k] > rmax[k]) cat(t, sizeof t, "-");
                        else { fmt_hex32(b, rmin[k]); cat(t, sizeof t, b + 5); cat(t, sizeof t, " .. "); fmt_hex32(b, rmax[k]); cat(t, sizeof t, b + 5); }
                        dline(164 + 12 * (uint32_t)k, t, 0xFFC080);
                    }
                }
                if (cdc_cpu != CPU_NONE && cdc_st == 0 && tch.down) { mk_x = tch.x; mk_y = tch.y; marker(&bot, mk_x, mk_y, 0x40FF40); mk_on = 1; }
            }
        }

        if (now != 0) __asm__ volatile("wfi");
    }
}

/* Heartbeat in the top-right corner: proves timer IRQ + scheduler are alive; shows seconds, self-tests started, PXI link state. */
static void hb_thread(void *arg)
{
    (void)arg;
    dbg_mark(9);
    for (;;) {
        char t[32], b[12]; t[0] = 0;
        cat(t, sizeof t, "HB "); fmt_u32(b, arm11_ms >> 8); cat(t, sizeof t, b);
        cat(t, sizeof t, " K"); fmt_u32(b, ktest_count); cat(t, sizeof t, b);
        cat(t, sizeof t, pxi_link_up ? " L1" : " L0");
        if (have_top && !gfx_home_active) { fb_rect(&top, 300, 0, 100, 9, BG); text_draw(&top, 302, 1, 1, 0x80FF80, t); }
        thread_sleep(250);
    }
}

/* ---- boot: framebuffers, MMU, interrupts, scheduler, then the old main flow as a thread ---- */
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

    dbg_mark(0);
    /* D-cache is OFF by default until it is proven on hardware (first M4 runs showed half the screen missing); hold A at boot to turn it on. */
    int dcache = !!(hid_pressed(HID_PAD) & KEY_A);

    /* The bootloader's framebuffers may sit anywhere in FCRAM (M4 first hardware run: the top framebuffer overlapped the old fixed
     * pool, whose cached pages hid half of the text). Choose the pool as the first 16 MiB window, 1 MiB aligned in FCRAM, that
     * keeps 1 MiB clear of both framebuffers. */
    uint32_t pool_base = 0;
    for (uint32_t cand = 0x21000000u; cand <= 0x27000000u - PLAT_POOL_BYTES; cand += 0x01000000u) {
        int clash = 0;
        const fb_t *f[2] = { &top, &bot };
        for (int k = 0; k < 2; k++) {
            if (!f[k]->base) continue;
            uint32_t s0 = (uint32_t)(uintptr_t)f[k]->base, e0 = s0 + f[k]->stride * f[k]->width;
            if (s0 < cand + PLAT_POOL_BYTES + 0x100000u && e0 + 0x100000u > cand) clash = 1;
        }
        if (!clash) { pool_base = cand; break; }
    }
    if (!pool_base) kpanic("NO FCRAM WINDOW FOR POOL", 0, 0, 0, "BOOT");
    kinfo_pool_base = pool_base;
    {   /* pattern test with the MMU off */
        volatile uint32_t *m = (volatile uint32_t *)pool_base;
        int ok = 1;
        for (uint32_t i = 0; i < 1024; i++) m[i] = 0xA5A50000u ^ (i * 0x9E37u);
        for (uint32_t i = 0; i < 1024; i++) if (m[i] != (0xA5A50000u ^ (i * 0x9E37u))) ok = 0;
        if (!ok) kpanic("FCRAM POOL NOT USABLE", pool_base, 0, 0, "BOOT");
    }

    /* framebuffers may live outside the standard regions: map the sections they are in (strongly ordered, as before) */
    if (have_top) { vm_map_section((uint32_t)(uintptr_t)top.base); vm_map_section((uint32_t)(uintptr_t)top.base + top.stride * top.width - 1u); }
    if (have_bot) { vm_map_section((uint32_t)(uintptr_t)bot.base); vm_map_section((uint32_t)(uintptr_t)bot.base + bot.stride * bot.width - 1u); }

    const vm_plat_t plat = {
        .sec = { { 0x10000000u, 128 }, { 0x18000000u, 6 }, { 0x20000000u, 128 } },   /* IO, VRAM, FCRAM (Old 3DS size) */
        .so_base = PLAT_SO_BASE, .so_end = PLAT_SO_END,
        .pool_base = pool_base, .pool_pages = PLAT_POOL_PAGES,
    };
    dbg_mark(1);
    vm_init(&plat, dcache);
    dbg_mark(2);
    gic_init();
    dbg_mark(3);
    arm11_timer_init();
    dbg_mark(4);
    pxi_hw_init();
    dbg_mark(5);
    pa_init(pool_base, PLAT_POOL_PAGES);
    sched_init();
    dbg_mark(6);
    kthread_create("app", app_main, 0, PRIO_NORMAL, 8, 1);        /* 32 KiB stack */
    kthread_create("hb", hb_thread, 0, 6, 2, 1);
    { extern volatile int ktest_skip_faults; ktest_skip_faults = !!(hid_pressed(HID_PAD) & KEY_Y); }   /* hold Y at boot: skip the user-fault tests */
    if (!(hid_pressed(HID_PAD) & KEY_X)) kthread_create("ktest", ktest_thread, 0, 5, 4, 1);   /* hold X at boot: no self-tests (isolation) */
    dbg_mark(7);
    sched_start();
    __asm__ volatile("cpsie i");
    dbg_mark(8);
    thread_yield();
    sched_idle_loop();
}
