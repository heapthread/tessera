#include <stdint.h>
#include "kmon.h"
#include "fb.h"
#include "hw/hid.h"
#include "pxi.h"
#include "parse.h"
#include "plat.h"
#include "../ui/text.h"
#include "../kernel/ktest.h"
#include "../kernel/sched.h"
#include "../kernel/palloc.h"
#include "../kernel/vm.h"

extern volatile uint32_t arm11_ms;
extern uint32_t kinfo_pool_base;
#define BG 0x101030
#define BOT_BG 0x202020

static void cat(char *d, uint32_t cap, const char *s) { uint32_t n = 0; while (d[n]) n++; while (*s && n + 1 < cap) d[n++] = *s++; d[n] = 0; }
static void catu(char *d, uint32_t cap, uint32_t v) { char b[12]; fmt_u32(b, v); cat(d, cap, b); }

static void tl(const fb_t *f, uint32_t bg, uint32_t y, uint32_t scale, uint32_t color, const char *s)
{
    fb_rect(f, 4, y, f->width - 8, 7 * scale + 2, bg);
    text_draw(f, 4, y, scale, color, s);
}

void kmon_run(const fb_t *top, const fb_t *bot)
{
    fb_rect(top, 0, 0, top->width, top->height, BG);
    fb_rect(bot, 0, 0, bot->width, bot->height, BOT_BG);
    text_draw(top, 4, 2, 2, 0xFFFFFF, "TESSERA M4 KERNEL");
    uint32_t last = 0;
    uint32_t sw_held = 0;
    for (;;) {
        uint32_t now = arm11_ms;
        if (hid_pressed(HID_PAD) & KEY_START) { if (++sw_held > 2) break; } else sw_held = 0;
        if ((uint32_t)(now - last) >= 100) {
            last = now;
            char t[64];
            /* top: summary + results */
            t[0] = 0; cat(t, sizeof t, PLAT_NAME); cat(t, sizeof t, "  DCACHE "); cat(t, sizeof t, vm_dcache_on() ? "ON" : "OFF (SAFE MODE)");
            cat(t, sizeof t, "  PXI "); cat(t, sizeof t, pxi_stats.irqs ? "IRQ OK" : "NO IRQ");
            tl(top, BG, 20, 1, 0xC0C0FF, t);
            uint32_t np = 0, nf = 0, ns = 0, n = ktest_count, np_all = 0, seen_pass = 0, shown = 0;
            for (uint32_t i = 0; i < n && i < KT_MAX; i++) if (ktest_res[i].st == KT_PASS) np_all++;
            /* 20 rows fit: failures, skips and running tests always show, passes fill the rest, newest first (the oldest passes scroll off) */
            uint32_t budget = 20u > n - np_all ? 20u - (n - np_all) : 0u, hide_pass = np_all > budget ? np_all - budget : 0u;
            for (uint32_t i = 0; i < n && i < KT_MAX; i++) {
                const ktest_res_t *r = &ktest_res[i];
                uint32_t col = r->st == KT_PASS ? 0x40FF40 : r->st == KT_FAIL ? 0xFF4040 : r->st == KT_SKIP ? 0x909090 : 0xFFFF40;
                const char *tag = r->st == KT_PASS ? "PASS " : r->st == KT_FAIL ? "FAIL " : r->st == KT_SKIP ? "SKIP " : "RUN  ";
                if (r->st == KT_PASS) np++; else if (r->st == KT_FAIL) nf++; else if (r->st == KT_SKIP) ns++;
                if (r->st == KT_PASS && seen_pass++ < hide_pass) continue;
                if (shown >= 20) continue;
                t[0] = 0; cat(t, sizeof t, tag); cat(t, sizeof t, r->name); cat(t, sizeof t, " "); cat(t, sizeof t, r->info);
                tl(top, BG, 32 + 10 * shown, 1, col, t);
                shown++;
            }
            t[0] = 0;
            if (!ktest_done) { cat(t, sizeof t, "SELF-TEST RUNNING  PASS "); catu(t, sizeof t, np); cat(t, sizeof t, " FAIL "); catu(t, sizeof t, nf); }
            else if (ktest_done == 1) { cat(t, sizeof t, "ALL SELF-TESTS PASSED: "); catu(t, sizeof t, np); cat(t, sizeof t, " SKIP "); catu(t, sizeof t, ns); }
            else { cat(t, sizeof t, "SELF-TEST FAILURES: "); catu(t, sizeof t, nf); }
            tl(top, BG, 232 - 0, 1, ktest_done == 1 ? 0x40FF40 : ktest_done ? 0xFF4040 : 0xFFFF40, t);

            /* bottom: system state */
            tl(bot, BOT_BG, 6, 1, 0xFFFFFF, "KERNEL STATE (photograph this screen)");
            t[0] = 0; cat(t, sizeof t, "UPTIME MS "); catu(t, sizeof t, now); cat(t, sizeof t, "  SWITCHES "); catu(t, sizeof t, sched_switches());
            tl(bot, BOT_BG, 22, 1, 0xC0FFC0, t);
            t[0] = 0; cat(t, sizeof t, "USER FAULTS KILLED "); catu(t, sizeof t, sched_faults());
            cat(t, sizeof t, "  POOL FREE "); catu(t, sizeof t, pa_free_count()); cat(t, sizeof t, "/"); catu(t, sizeof t, pa_total());
            tl(bot, BOT_BG, 34, 1, 0xC0FFC0, t);
            t[0] = 0; cat(t, sizeof t, "PXI IRQS "); catu(t, sizeof t, pxi_stats.irqs); cat(t, sizeof t, " ERR "); catu(t, sizeof t, pxi_stats.fifo_errors);
            cat(t, sizeof t, " STALE "); catu(t, sizeof t, pxi_stats.stale);
            tl(bot, BOT_BG, 46, 1, 0xC0FFC0, t);
            t[0] = 0; cat(t, sizeof t, "POOL "); { char h[12]; fmt_hex32(h, kinfo_pool_base); cat(t, sizeof t, h); cat(t, sizeof t, " FB "); fmt_hex32(h, (uint32_t)(uintptr_t)top->base); cat(t, sizeof t, h); cat(t, sizeof t, " "); fmt_hex32(h, (uint32_t)(uintptr_t)bot->base); cat(t, sizeof t, h); }
            tl(bot, BOT_BG, 52, 1, 0xC0FFC0, t);
            tl(bot, BOT_BG, 62, 1, 0xFFFF80, "THREAD       ST PRIO MODE  CPU MS");
            uint32_t row = 0;
            for (uint32_t i = 0; i < MAX_THREADS && row < 15; i++) {
                tinfo_t ti;
                if (!sched_thread_info(i, &ti)) continue;
                static const char st[] = "?rRbsD";
                t[0] = 0; cat(t, sizeof t, ti.name);
                while (1) { uint32_t l = 0; while (t[l]) l++; if (l >= 13) break; t[l] = ' '; t[l + 1] = 0; }
                char c[2] = { st[ti.state < 6 ? ti.state : 0], 0 };
                cat(t, sizeof t, c); cat(t, sizeof t, "  "); catu(t, sizeof t, ti.prio); cat(t, sizeof t, "    ");
                cat(t, sizeof t, ti.user ? "USR   " : "SVC   "); catu(t, sizeof t, ti.cpu_ticks);
                tl(bot, BOT_BG, 74 + 10 * row, 1, ti.state == T_RUN ? 0xFFFFFF : 0xA0A0A0, t);
                row++;
            }
            tl(bot, BOT_BG, 228, 1, 0xA0A0FF, "PRESS START: HOME SCREEN");
        }
        thread_sleep(8);                 /* block instead of spinning in wfi, so lower-priority threads get the CPU */
    }
}
