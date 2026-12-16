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

uint32_t fb_pack(const fb_t *fb, uint32_t rgb)
{
    uint32_t r = (rgb >> 16) & 0xFF, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;
    switch (fb->format) {
    case PDC_FMT_RGBA8:  return (r << 24) | (g << 16) | (b << 8) | 0xFFu;       /* little-endian word of bytes A,B,G,R */
    case PDC_FMT_RGB8:   return rgb & 0xFFFFFFu;                                  /* bytes B,G,R are written individually */
    default:             return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
    }
}

/* Fills a run of n pixels starting at p (memory order = increasing byte address). */
static void fill_run(uint8_t *p, uint32_t n, uint32_t bpp, uint32_t v)
{
    if (bpp == 4) {
        if (((uintptr_t)p & 3u) == 0) { uint32_t *w = (uint32_t *)p; while (n--) *w++ = v; }
        else while (n--) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); p += 4; }
    } else if (bpp == 2) {
        uint16_t *h = (uint16_t *)p;
        if (((uintptr_t)h & 2u) && n) { *h++ = (uint16_t)v; n--; }
        uint32_t *w = (uint32_t *)h, vv = (v & 0xFFFFu) | (v << 16);
        for (; n >= 2; n -= 2) *w++ = vv;
        if (n) *(uint16_t *)w = (uint16_t)v;
    } else {
        uint8_t b0 = (uint8_t)v, b1 = (uint8_t)(v >> 8), b2 = (uint8_t)(v >> 16);   /* B,G,R */
        while (n && ((uintptr_t)p & 3u)) { p[0] = b0; p[1] = b1; p[2] = b2; p += 3; n--; }
        uint32_t w0 = b0 | ((uint32_t)b1 << 8) | ((uint32_t)b2 << 16) | ((uint32_t)b0 << 24),     /* 4 pixels = 3 words */
                 w1 = b1 | ((uint32_t)b2 << 8) | ((uint32_t)b0 << 16) | ((uint32_t)b1 << 24),
                 w2 = b2 | ((uint32_t)b0 << 8) | ((uint32_t)b1 << 16) | ((uint32_t)b2 << 24);
        uint32_t *w = (uint32_t *)p;
        for (; n >= 4; n -= 4) { w[0] = w0; w[1] = w1; w[2] = w2; w += 3; }
        p = (uint8_t *)w;
        while (n--) { p[0] = b0; p[1] = b1; p[2] = b2; p += 3; }
    }
}

void fb_fill_rect(const fb_t *fb, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb)
{
    int32_t x1 = x + w, y1 = y + h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x1 > (int32_t)fb->width) x1 = (int32_t)fb->width;
    if (y1 > (int32_t)fb->height) y1 = (int32_t)fb->height;
    if (x >= x1 || y >= y1) return;
    uint32_t v = fb_pack(fb, rgb), n = (uint32_t)(y1 - y);
    uint8_t *col = fb->base + (uint32_t)x * fb->stride + (fb->height - (uint32_t)y1) * fb->bpp;
    for (int32_t i = x; i < x1; i++, col += fb->stride)
        fill_run(col, n, fb->bpp, v);
}
