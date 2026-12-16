#include "text.h"
#include "font5x7.h"

void fb_rect(const fb_t *fb, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb)
{
    if (x >= fb->width || y >= fb->height) return;
    if (w > fb->width - x) w = fb->width - x;
    if (h > fb->height - y) h = fb->height - y;
    fb_fill_rect(fb, (int32_t)x, (int32_t)y, (int32_t)w, (int32_t)h, rgb);
}

static int glyph_index(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    if (c >= 'A' && c <= 'Z') return 10 + (c - 'A');
    switch (c) {
    case ' ': return 36; case ':': return 37; case '.': return 38;
    case '-': return 39; case '!': return 40; case '/': return 41;
    case '+': return 43; case '%': return 44; case '<': return 45; case '>': return 46; case '^': return 47;
    default:  return 42;
    }
}

uint32_t text_draw(const fb_t *fb, uint32_t x, uint32_t y, uint32_t scale, uint32_t fg, const char *s)
{
    for (; *s; s++, x += 6 * scale) {
        const unsigned char *g = font5x7[glyph_index(*s)];
        for (uint32_t r = 0; r < 7; r++)
            for (uint32_t c = 0; c < 5; c++)
                if (g[r] & (0x10u >> c))
                    fb_rect(fb, x + c * scale, y + r * scale, scale, scale, fg);
    }
    return x;
}

char *fmt_u32(char *buf, uint32_t v)
{
    static const uint32_t p10[] = {1000000000u,100000000u,10000000u,1000000u,100000u,10000u,1000u,100u,10u,1u};
    char *o = buf;
    int started = 0;
    for (int i = 0; i < 10; i++) {
        char d = '0';
        while (v >= p10[i]) { v -= p10[i]; d++; }
        if (d != '0' || started || i == 9) { *o++ = d; started = 1; }
    }
    *o = 0;
    return buf;
}

char *fmt_hex32(char *buf, uint32_t v)
{
    for (int i = 0; i < 8; i++)
        buf[i] = "0123456789ABCDEF"[(v >> (28 - 4 * i)) & 15];
    buf[8] = 0;
    return buf;
}
