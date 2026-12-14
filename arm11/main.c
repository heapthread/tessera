#include <stdint.h>
#include "fb.h"
#include "hw/lcd.h"

static void draw_top(const fb_t *fb)
{
    /* Horizontal colour bars + red/blue gradient strip, to expose
     * rotation/stride/channel-order mistakes on sight. */
    static const uint32_t bars[] = {
        0xFF0000, 0x00FF00, 0x0000FF, 0xFFFF00, 0x00FFFF, 0xFF00FF, 0xFFFFFF, 0x000000
    };
    for (uint32_t x = 0; x < fb->width; x++)
        for (uint32_t y = 0; y < fb->height; y++) {
            uint32_t c;
            if (y < 200)
                c = bars[(x * 1311) >> 16]       /* x/50, no libgcc divide */;
            else {
                uint32_t v = (x * 655) >> 10;   /* ~x*255/399 */
                c = (v << 16) | (255 - v);
            }
            fb_put(fb, x, y, c);
        }
}

static void draw_bottom(const fb_t *fb)
{
    /* 20px checkerboard, dark/light grey, with a 2px white border. */
    for (uint32_t x = 0; x < fb->width; x++)
        for (uint32_t y = 0; y < fb->height; y++) {
            uint32_t c = ((((x * 3277) >> 16) + ((y * 3277) >> 16)) & 1)  /* /20 */ ? 0xC0C0C0 : 0x303030;
            if (x < 2 || y < 2 || x >= fb->width - 2 || y >= fb->height - 2)
                c = 0xFFFFFF;
            fb_put(fb, x, y, c);
        }
}

void arm11_main(void)
{
    fb_t top, bot;
    if (fb_init(&top, (volatile uint32_t *)PDC0_BASE, SCREEN_TOP_W, SCREEN_H) == 0)
        draw_top(&top);
    if (fb_init(&bot, (volatile uint32_t *)PDC1_BASE, SCREEN_BOT_W, SCREEN_H) == 0)
        draw_bottom(&bot);
    for (;;)
        __asm__ volatile("wfi");
}
