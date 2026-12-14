/* ARM11 side (M1): MMU+vectors, GIC, private timer, PXI. Shows a timer-driven counter and ping/pong status. */
#include <stdint.h>
#include "fb.h"
#include "hw/lcd.h"
#include "hw/mpcore.h"
#include "pxi.h"
#include "sys.h"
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

static void draw_bottom(const fb_t *fb)
{
    /* M0 checkerboard kept as a sanity pattern. */
    for (uint32_t x = 0; x < fb->width; x++)
        for (uint32_t y = 0; y < fb->height; y++) {
            uint32_t c = ((((x * 3277) >> 16) + ((y * 3277) >> 16)) & 1) ? 0xC0C0C0 : 0x303030;
            if (x < 2 || y < 2 || x >= fb->width - 2 || y >= fb->height - 2) c = 0xFFFFFF;
            fb_put(fb, x, y, c);
        }
}

#define BG 0x101030
static void line(uint32_t y, const char *label, const char *val, uint32_t color)
{
    char s[40]; uint32_t n = 0;
    for (const char *p = label; *p && n < 20; p++) s[n++] = *p;
    for (const char *p = val;   *p && n < 38; p++) s[n++] = *p;
    s[n] = 0;
    fb_rect(&top, 8, y, 384, 16, BG);
    text_draw(&top, 8, y, 2, color, s);
}

static const char *err_name(int rc)
{
    switch (rc) {
    case PXI_ERR_TIMEOUT: return "TIMEOUT";
    case PXI_ERR_FULL:    return "RING FULL";
    case PXI_ERR_REMOTE:  return "ARM9 FAULT";
    case PXI_ERR_PROTO:   return "BAD REPLY";
    case PXI_ERR_CORRUPT: return "RING CORRUPT";
    default:              return "ERROR";
    }
}

void arm11_main(void)
{
    if (fb_init(&top, (volatile uint32_t *)PDC0_BASE, SCREEN_TOP_W, SCREEN_H) == 0) {
        have_top = 1;
        fb_rect(&top, 0, 0, top.width, top.height, BG);
    }
    if (fb_init(&bot, (volatile uint32_t *)PDC1_BASE, SCREEN_BOT_W, SCREEN_H) == 0)
        draw_bottom(&bot);

    mmu_init();
    gic_init();
    arm11_timer_init();
    pxi_hw_init();
    __asm__ volatile("cpsie i");

    char b[12];
    if (have_top) text_draw(&top, 8, 8, 3, 0xFFFFFF, "TESSERA M1");

    line(120, "PXI: ", "WAITING FOR ARM9", 0xFFFF00);
    int rc = pxi11_start(1500);
    int link = (rc == PXI_OK);
    uint32_t pings = 0, pongs = 0, errs = 0;
    uint32_t a9_ticks = 0, a9_raw = 0;
    uint32_t last_ping = 0, last_ui = 0xFFFFFFFFu;
    int last_rc = rc;

    for (;;) {
        uint32_t now = arm11_ms;

        if (link && (uint32_t)(now - last_ping) >= 500) {      /* ping twice a second */
            last_ping = now;
            pxi_msg_t rep;
            uint32_t args[4] = { 0x1000u + pings, 0, 0, 0 };
            pings++;
            rc = pxi11_call(PXI_SVC_SYS, PXI_CMD_PING, args, &rep, 100);
            if (rc == PXI_OK && rep.args[0] == args[0] && rep.args[3] == PXI_PONG_MAGIC) {
                pongs++; a9_ticks = rep.args[1]; a9_raw = rep.args[2];
            } else {
                if (rc == PXI_OK) rc = PXI_ERR_PROTO;
                errs++;
            }
            last_rc = rc;
        } else if (!link && (uint32_t)(now - last_ping) >= 2000) {   /* retry handshake slowly */
            last_ping = now;
            rc = pxi11_start(500);
            link = (rc == PXI_OK);
            last_rc = rc;
        }

        if (have_top && (uint32_t)(now - last_ui) >= 100) {
            last_ui = now;
            line(40,  "ARM11 TICKS: ", fmt_u32(b, now), 0xFFFFFF);
            line(60,  "ARM11 UPTIME S: ", fmt_u32(b, arm11_sec), 0xFFFFFF);
            line(80,  "ARM9 TICKS: ", fmt_u32(b, a9_ticks), a9_ticks ? 0xFFFFFF : 0xFF8080);
            line(100, "ARM9 TIMER RAW: ", fmt_hex32(b, a9_raw), 0xA0A0A0);
            { char h[9]; fmt_hex32(h, pxi_sync_get()); line(226, "ARM9 SYNC BYTE: ", h + 6, 0xA0A0A0); }
            if (!link)                       line(120, "PXI: ", err_name(last_rc), 0xFF4040);
            else if (last_rc == PXI_OK)      line(120, "PXI: ", "LINK OK", 0x40FF40);
            else                             line(120, "PXI: ", err_name(last_rc), 0xFF4040);
            line(140, "PINGS: ", fmt_u32(b, pings), 0xFFFFFF);
            line(160, "PONGS: ", fmt_u32(b, pongs), 0xFFFFFF);
            line(180, "ERRORS: ", fmt_u32(b, errs), errs ? 0xFF8080 : 0xFFFFFF);
            fb_rect(&top, 8, 196, 384, 28, BG);
            if (link && last_rc == PXI_OK && pongs)
                text_draw(&top, 8, 196, 4, 0x40FF40, "PONG");
            else
                text_draw(&top, 8, 196, 4, 0x606060, "....");
        }

        if (now != 0) __asm__ volatile("wfi");     /* sleep until next IRQ once the timer is alive */
    }
}
