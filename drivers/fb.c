#include "fb.h"
#include "hw/lcd.h"

int fb_init(fb_t *fb, volatile uint32_t *regs, uint32_t width, uint32_t height)
{
    uint32_t addr   = regs[PDC_FB_A_ADDR1 / 4];
    uint32_t format = regs[PDC_FB_FORMAT / 4] & PDC_FMT_MASK;
    uint32_t stride = regs[PDC_FB_STRIDE / 4];

    switch (format) {
    case PDC_FMT_RGBA8:  fb->bpp = 4; break;
    case PDC_FMT_RGB8:   fb->bpp = 3; break;
    case PDC_FMT_RGB565: fb->bpp = 2; break;
    default: return -1;
    }
    if (stride < height * fb->bpp || addr == 0)
        return -1;

    fb->base   = (uint8_t *)(uintptr_t)addr;
    fb->stride = stride;
    fb->format = format;
    fb->width  = width;
    fb->height = height;
    return 0;
}

void fb_put(const fb_t *fb, uint32_t x, uint32_t y, uint32_t rgb)
{
    uint8_t r = (rgb >> 16) & 0xFF, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;
    uint8_t *p = fb->base + x * fb->stride + (fb->height - 1 - y) * fb->bpp;

    switch (fb->format) {
    case PDC_FMT_RGBA8:   /* memory order A,B,G,R (little-endian 0xRRGGBBAA) */
        p[0] = 0xFF; p[1] = b; p[2] = g; p[3] = r; break;
    case PDC_FMT_RGB8:    /* memory order B,G,R */
        p[0] = b; p[1] = g; p[2] = r; break;
    case PDC_FMT_RGB565: {
        uint16_t v = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
        p[0] = v & 0xFF; p[1] = v >> 8; break;
    }
    }
}

void fb_fill(const fb_t *fb, uint32_t rgb)
{
    for (uint32_t x = 0; x < fb->width; x++)
        for (uint32_t y = 0; y < fb->height; y++)
            fb_put(fb, x, y, rgb);
}
