#include "gfx.h"
#include "hw/lcd.h"

#define PDC_B_ADDR1 0x94u   /* 3dbrew GPU/External_Registers: framebuffer B first/second address (top screen right eye) */
#define PDC_B_ADDR2 0x98u

static inline uint32_t div255(uint32_t v) { v += 128; return (v + (v >> 8)) >> 8; }
static inline int32_t imin(int32_t a, int32_t b) { return a < b ? a : b; }
static inline int32_t imax(int32_t a, int32_t b) { return a > b ? a : b; }

uint32_t gfx_mix(uint32_t c0, uint32_t c1, uint32_t a)
{
    uint32_t ia = 255 - a, r, g, b;
    r = div255(((c0 >> 16) & 255) * ia + ((c1 >> 16) & 255) * a);
    g = div255(((c0 >> 8) & 255) * ia + ((c1 >> 8) & 255) * a);
    b = div255((c0 & 255) * ia + (c1 & 255) * a);
    return (r << 16) | (g << 8) | b;
}

uint32_t gfx_pack(const fb_t *fb, uint32_t rgb) { return fb_pack(fb, rgb); }

/* ---- raw pixel access (target fb, already clipped coordinates) ---- */
static inline uint8_t *pptr(const fb_t *fb, int32_t x, int32_t y)
{
    return fb->base + (uint32_t)x * fb->stride + (fb->height - 1u - (uint32_t)y) * fb->bpp;
}
static inline uint32_t rd_rgb(const fb_t *fb, const uint8_t *p)
{
    switch (fb->format) {
    case PDC_FMT_RGBA8: return ((uint32_t)p[3] << 16) | ((uint32_t)p[2] << 8) | p[1];
    case PDC_FMT_RGB8:  return ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | p[0];
    default: {
        uint32_t v = (uint32_t)p[0] | ((uint32_t)p[1] << 8);
        uint32_t r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
        r = (r << 3) | (r >> 2); g = (g << 2) | (g >> 4); b = (b << 3) | (b >> 2);
        return (r << 16) | (g << 8) | b;
    }
    }
}
static inline void wr_rgb(const fb_t *fb, uint8_t *p, uint32_t rgb)
{
    uint8_t r = (uint8_t)(rgb >> 16), g = (uint8_t)(rgb >> 8), b = (uint8_t)rgb;
    switch (fb->format) {
    case PDC_FMT_RGBA8: p[0] = 0xFF; p[1] = b; p[2] = g; p[3] = r; break;
    case PDC_FMT_RGB8:  p[0] = b; p[1] = g; p[2] = r; break;
    default: { uint32_t v = ((uint32_t)(r >> 3) << 11) | ((uint32_t)(g >> 2) << 5) | (b >> 3); p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
    }
}

/* ---- setup ---- */
static void reset_clip(gfx_t *g) { g->cx0 = 0; g->cy0 = 0; g->cx1 = (int32_t)g->fb.width; g->cy1 = (int32_t)g->fb.height; }
void gfx_noclip(gfx_t *g) { reset_clip(g); }

void gfx_init_single(gfx_t *g, const fb_t *fb)
{
    *g = (gfx_t){ 0 };
    g->fb = *fb;
    g->mode = "SINGLE";
    reset_clip(g);
}

static void copy_words(uint8_t *dst, const uint8_t *src, uint32_t n)
{
    uint32_t *d = (uint32_t *)dst; const uint32_t *s = (const uint32_t *)src;
    for (n >>= 2; n >= 4; n -= 4) { uint32_t a = s[0], b = s[1], c = s[2], e = s[3]; d[0] = a; d[1] = b; d[2] = c; d[3] = e; d += 4; s += 4; }
    while (n--) *d++ = *s++;
}

void gfx_init_double(gfx_t *g, const fb_t *front, volatile uint32_t *pdc, int is_top, uint8_t *spare, int allow_hwflip)
{
    *g = (gfx_t){ 0 };
    g->fb = *front;
    g->pdc = pdc;
    g->is_top = is_top;
    uint32_t bytes = front->stride * front->width;
    int hw = allow_hwflip && pdc;
    if (hw) {
        uint32_t a1 = pdc[PDC_FB_A_ADDR1 / 4], a2 = pdc[PDC_FB_A_ADDR2 / 4], sel = pdc[PDC_FB_SELECT / 4] & 1u;
        /* only flip if the slot the hardware shows is the buffer we think is on screen, and the right-eye slots (top) agree */
        if ((sel ? a2 : a1) != (uint32_t)(uintptr_t)front->base) hw = 0;
        if (is_top) {
            uint32_t b1 = pdc[PDC_B_ADDR1 / 4], b2 = pdc[PDC_B_ADDR2 / 4];
            if (b1 == a1 && b2 == a2) g->mirror_b = 1; else hw = 0;
        }
    }
    g->hwflip = hw;
    g->mode = hw ? "HW FLIP" : "COPY";
    g->buf[0] = front->base;
    g->buf[1] = spare;
    g->shown = 0;
    if (hw) g->shown = (int)(pdc[PDC_FB_SELECT / 4] & 1u);   /* slot index that is displayed; buf[] is indexed by slot */
    if (hw) { g->buf[g->shown] = front->base; g->buf[1 - g->shown] = spare; }
    copy_words(spare, front->base, bytes);          /* the draw target starts as a copy of what is on screen */
    g->fb.base = spare;
    reset_clip(g);
}

void gfx_set_hwflip(gfx_t *g, int allow_hwflip)
{
    if (!g->buf[1]) return;
    gfx_begin(g);
    fb_t f = gfx_front_fb(g);
    uint8_t *spare = g->hwflip ? g->buf[1 - g->shown] : g->buf[1];
    volatile uint32_t *pdc = g->pdc;
    int top = g->is_top;
    gfx_init_double(g, &f, pdc, top, spare, allow_hwflip);
}

void gfx_begin(gfx_t *g)
{
    if (!g->hwflip) return;
    while ((int32_t)(gfx_ms() - g->wait_until) < 0) gfx_sleep_ms(1);
}

static inline void drain(void)
{
#ifdef __arm__
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 4" :: "r"(0) : "memory");   /* drain the write buffer: pixels must be in VRAM before the LCD is told to use them */
#endif
}

static void copy_rect(gfx_t *g, const gfx_rect_t *r)
{
    int32_t x0 = imax(r->x, 0), x1 = imin(r->x + r->w, (int32_t)g->fb.width), y0 = imax(r->y, 0), y1 = imin(r->y + r->h, (int32_t)g->fb.height);
    if (x0 >= x1 || y0 >= y1) return;
    /* a column's rows y0..y1-1 are the bytes [(H-y1)*bpp, (H-y0)*bpp); widen to whole words (neighbouring rows hold identical data) */
    uint32_t o0 = (g->fb.height - (uint32_t)y1) * g->fb.bpp & ~3u, o1 = ((g->fb.height - (uint32_t)y0) * g->fb.bpp + 3u) & ~3u;
    if (o1 > g->fb.stride) o1 = g->fb.stride;
    for (int32_t x = x0; x < x1; x++)
        copy_words(g->buf[0] + (uint32_t)x * g->fb.stride + o0, g->buf[1] + (uint32_t)x * g->fb.stride + o0, o1 - o0);
}

void gfx_present_rects(gfx_t *g, const gfx_rect_t *r, int n)
{
    if (!g->buf[1] || g->hwflip) { gfx_present(g); return; }
    g->frames++;
    for (int i = 0; i < n; i++) copy_rect(g, &r[i]);
    drain();
}

void gfx_present(gfx_t *g)
{
    g->frames++;
    if (!g->buf[1]) return;                           /* single-buffer target: drawing is already visible */
    uint32_t bytes = g->fb.stride * g->fb.width;
    if (!g->hwflip) {
        if (g->buf[0] && g->buf[1]) copy_words(g->buf[0], g->buf[1], bytes);   /* draw target is buf[1], screen is buf[0] */
        drain();
        return;
    }
    int back = 1 - g->shown;                          /* slot being drawn into */
    uint32_t addr = (uint32_t)(uintptr_t)g->buf[back];
    volatile uint32_t *p = g->pdc;
    drain();
    p[(back ? PDC_FB_A_ADDR2 : PDC_FB_A_ADDR1) / 4] = addr;
    if (g->mirror_b) p[(back ? PDC_B_ADDR2 : PDC_B_ADDR1) / 4] = addr;
    p[PDC_FB_SELECT / 4] = (uint32_t)back;            /* takes effect at the next vertical blank */
    g->shown = back;
    g->fb.base = g->buf[1 - back];                    /* next frame is drawn into the buffer that was on screen */
    g->wait_until = gfx_ms() + 19u;                   /* one 60 Hz frame plus margin before the old front is free */
}

fb_t gfx_front_fb(const gfx_t *g)
{
    fb_t f = g->fb;
    if (g->buf[0] && g->buf[1]) f.base = g->hwflip ? g->buf[g->shown] : g->buf[0];
    return f;
}

/* ---- clip ---- */
void gfx_clip(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t h)
{
    g->cx0 = imax(0, x); g->cy0 = imax(0, y);
    g->cx1 = imin((int32_t)g->fb.width, x + w); g->cy1 = imin((int32_t)g->fb.height, y + h);
}

/* ---- primitives ---- */
void gfx_pixel(gfx_t *g, int32_t x, int32_t y, uint32_t rgb)
{
    if (x < g->cx0 || y < g->cy0 || x >= g->cx1 || y >= g->cy1) return;
    wr_rgb(&g->fb, pptr(&g->fb, x, y), rgb);
}
uint32_t gfx_getpixel(const gfx_t *g, int32_t x, int32_t y)
{
    if (x < 0 || y < 0 || x >= (int32_t)g->fb.width || y >= (int32_t)g->fb.height) return 0;
    return rd_rgb(&g->fb, pptr(&g->fb, x, y));
}

void gfx_fill(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb)
{
    int32_t x1 = imin(x + w, g->cx1), y1 = imin(y + h, g->cy1);
    x = imax(x, g->cx0); y = imax(y, g->cy0);
    if (x >= x1 || y >= y1) return;
    fb_fill_rect(&g->fb, x, y, x1 - x, y1 - y, rgb);
}
void gfx_clear(gfx_t *g, uint32_t rgb) { fb_fill_rect(&g->fb, 0, 0, (int32_t)g->fb.width, (int32_t)g->fb.height, rgb); }
void gfx_hline(gfx_t *g, int32_t x, int32_t y, int32_t w, uint32_t rgb) { gfx_fill(g, x, y, w, 1, rgb); }
void gfx_vline(gfx_t *g, int32_t x, int32_t y, int32_t h, uint32_t rgb) { gfx_fill(g, x, y, 1, h, rgb); }
void gfx_frame(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb)
{
    if (w < 1 || h < 1) return;
    gfx_fill(g, x, y, w, 1, rgb); gfx_fill(g, x, y + h - 1, w, 1, rgb);
    gfx_fill(g, x, y + 1, 1, h - 2, rgb); gfx_fill(g, x + w - 1, y + 1, 1, h - 2, rgb);
}

void gfx_fill_alpha(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb, uint32_t a)
{
    if (a >= 255) { gfx_fill(g, x, y, w, h, rgb); return; }
    if (a == 0) return;
    int32_t x1 = imin(x + w, g->cx1), y1 = imin(y + h, g->cy1);
    x = imax(x, g->cx0); y = imax(y, g->cy0);
    uint32_t ia = 255 - a, sr = ((rgb >> 16) & 255) * a, sg = ((rgb >> 8) & 255) * a, sb = (rgb & 255) * a;
    for (int32_t i = x; i < x1; i++) {
        uint8_t *p = pptr(&g->fb, i, y);
        for (int32_t j = y; j < y1; j++, p -= g->fb.bpp) {
            uint32_t c = rd_rgb(&g->fb, p);
            uint32_t r = div255(((c >> 16) & 255) * ia + sr), gg = div255(((c >> 8) & 255) * ia + sg), b = div255((c & 255) * ia + sb);
            wr_rgb(&g->fb, p, (r << 16) | (gg << 8) | b);
        }
    }
}

void gfx_vgradient(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t top, uint32_t bottom)
{
    if (h <= 0) return;
    int32_t x0 = imax(x, g->cx0), x1 = imin(x + w, g->cx1), y0 = imax(y, g->cy0), y1 = imin(y + h, g->cy1);
    if (x0 >= x1 || y0 >= y1 || y1 - y0 > 256) return;
    uint32_t r0 = (top >> 16) & 255, g0 = (top >> 8) & 255, b0 = top & 255;
    int32_t dr = (int32_t)((bottom >> 16) & 255) - (int32_t)r0, dg = (int32_t)((bottom >> 8) & 255) - (int32_t)g0, db = (int32_t)(bottom & 255) - (int32_t)b0;
    uint32_t inv = 0, rem = 65536u, hh = (uint32_t)h;       /* 65536 / h by bit-serial division (no divide instruction) */
    for (int bit = 16; bit >= 0; bit--) { if ((hh << bit) <= rem) { rem -= hh << bit; inv |= 1u << bit; } }
    /* native colour per row, stored bottom row first = increasing memory address within a column */
    uint32_t rowc[256];
    int32_t n = y1 - y0;
    for (int32_t j = y0; j < y1; j++) {
        int32_t t = (int32_t)((uint32_t)(j - y) * inv);
        int32_t r = (int32_t)r0 + (int32_t)(((int64_t)dr * t) >> 16), gg = (int32_t)g0 + (int32_t)(((int64_t)dg * t) >> 16), b = (int32_t)b0 + (int32_t)(((int64_t)db * t) >> 16);
        rowc[y1 - 1 - j] = fb_pack(&g->fb, ((uint32_t)r << 16) | ((uint32_t)gg << 8) | (uint32_t)b);
    }
    const fb_t *f = &g->fb;
    int al4 = (((uintptr_t)f->base | f->stride) & 3u) == 0;
    for (int32_t i = x0; i < x1; i++) {
        uint8_t *p = f->base + (uint32_t)i * f->stride + (f->height - (uint32_t)y1) * f->bpp;
        if (f->bpp == 4 && al4) { uint32_t *w4 = (uint32_t *)p; for (int32_t k = 0; k < n; k++) w4[k] = rowc[k]; }
        else if (f->bpp == 2) { uint16_t *w2 = (uint16_t *)p; for (int32_t k = 0; k < n; k++) w2[k] = (uint16_t)rowc[k]; }
        else for (int32_t k = 0; k < n; k++, p += f->bpp) {
            uint32_t v = rowc[k];
            if (f->bpp == 4) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
            else { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); }
        }
    }
}

static int32_t isqrt_i(int32_t v) { int32_t r = 0; while ((r + 1) * (r + 1) <= v) r++; return r; }

void gfx_disc(gfx_t *g, int32_t cx, int32_t cy, int32_t r, uint32_t rgb)
{
    for (int32_t dy = -r; dy <= r; dy++) {
        int32_t hw = isqrt_i(r * r + r - dy * dy);          /* +r: slightly rounder at small radii */
        gfx_fill(g, cx - hw, cy + dy, 2 * hw + 1, 1, rgb);
    }
}

/* corner inset for row dy (0 = outermost row) of radius r */
static int32_t corner_inset(int32_t r, int32_t dy)
{
    int32_t d = r - dy;                    /* distance from the arc centre row */
    int32_t hw = isqrt_i(r * r + r - d * d);
    return r - hw > 0 ? r - hw : 0;
}
void gfx_round_fill(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t rgb)
{
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    if (r <= 0) { gfx_fill(g, x, y, w, h, rgb); return; }
    for (int32_t j = 0; j < r; j++) {
        int32_t in = corner_inset(r, j);
        gfx_fill(g, x + in, y + j, w - 2 * in, 1, rgb);
        gfx_fill(g, x + in, y + h - 1 - j, w - 2 * in, 1, rgb);
    }
    gfx_fill(g, x, y + r, w, h - 2 * r, rgb);
}
void gfx_round_frame(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t rgb)
{
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    if (r <= 1) { gfx_frame(g, x, y, w, h, rgb); return; }
    for (int32_t j = 0; j < r; j++) {
        int32_t o = corner_inset(r, j);
        int32_t yt = y + j, yb = y + h - 1 - j;
        if (j == 0) { gfx_fill(g, x + o, yt, w - 2 * o, 1, rgb); gfx_fill(g, x + o, yb, w - 2 * o, 1, rgb); continue; }
        int32_t in = 1 + corner_inset(r - 1, j - 1);          /* inner edge: the same shape one pixel smaller */
        if (in <= o) in = o + 1;
        gfx_fill(g, x + o, yt, in - o, 1, rgb); gfx_fill(g, x + w - in, yt, in - o, 1, rgb);
        gfx_fill(g, x + o, yb, in - o, 1, rgb); gfx_fill(g, x + w - in, yb, in - o, 1, rgb);
    }
    gfx_fill(g, x, y + r, 1, h - 2 * r, rgb); gfx_fill(g, x + w - 1, y + r, 1, h - 2 * r, rgb);
}

void gfx_blit_argb(gfx_t *g, int32_t x, int32_t y, const uint32_t *src, int32_t w, int32_t h)
{
    for (int32_t j = 0; j < h; j++) {
        int32_t py = y + j;
        if (py < g->cy0 || py >= g->cy1) continue;
        for (int32_t i = 0; i < w; i++) {
            int32_t px = x + i;
            if (px < g->cx0 || px >= g->cx1) continue;
            uint32_t s = src[j * w + i], a = s >> 24;
            if (!a) continue;
            uint8_t *p = pptr(&g->fb, px, py);
            wr_rgb(&g->fb, p, a == 255 ? (s & 0xFFFFFFu) : gfx_mix(rd_rgb(&g->fb, p), s & 0xFFFFFFu, a));
        }
    }
}

void gfx_blit_mask1(gfx_t *g, int32_t x, int32_t y, const uint8_t *bits, int32_t w, int32_t h, uint32_t rgb)
{
    int32_t rb = (w + 7) >> 3;
    for (int32_t j = 0; j < h; j++)
        for (int32_t i = 0; i < w; i++)
            if (bits[j * rb + (i >> 3)] & (0x80u >> (i & 7))) gfx_pixel(g, x + i, y + j, rgb);
}

/* ---- text ---- */
static const gfx_glyph_t *glyph(const gfx_font_t *f, unsigned char c)
{
    if (c < 32 || c > 126) c = '?';
    return &f->gl[c - f->first];
}

int32_t gfx_text_width(const gfx_font_t *f, const char *s)
{
    int32_t w = 0;
    for (; *s; s++) w += glyph(f, (unsigned char)*s)->adv;
    return w;
}

int32_t gfx_text(gfx_t *g, const gfx_font_t *f, int32_t x, int32_t y, uint32_t rgb, const char *s)
{
    int32_t base = y + f->ascent;
    for (; *s; s++) {
        const gfx_glyph_t *gl = glyph(f, (unsigned char)*s);
        int32_t gx = x + gl->xo, gy = base + gl->yo;
        if (gl->w && gx < g->cx1 && gx + gl->w > g->cx0 && gy < g->cy1 && gy + gl->h > g->cy0) {
            const unsigned char *src = f->px + gl->off;
            for (int32_t j = 0; j < gl->h; j++) {
                int32_t py = gy + j;
                if (py < g->cy0 || py >= g->cy1) { src += gl->w; continue; }
                for (int32_t i = 0; i < gl->w; i++) {
                    uint32_t a = *src++;
                    int32_t px = gx + i;
                    if (!a || px < g->cx0 || px >= g->cx1) continue;
                    uint8_t *p = pptr(&g->fb, px, py);
                    wr_rgb(&g->fb, p, a >= 250 ? rgb : gfx_mix(rd_rgb(&g->fb, p), rgb, a));
                }
            }
        }
        x += gl->adv;
    }
    return x;
}

void gfx_text_fit(gfx_t *g, const gfx_font_t *f, int32_t x, int32_t y, int32_t maxw, uint32_t rgb, const char *s)
{
    if (gfx_text_width(f, s) <= maxw) { gfx_text(g, f, x, y, rgb, s); return; }
    int32_t dots = gfx_text_width(f, "..."), w = 0;
    char buf[96]; int n = 0;
    for (; *s && n < (int)sizeof buf - 4; s++) {
        int32_t a = glyph(f, (unsigned char)*s)->adv;
        if (w + a + dots > maxw) break;
        buf[n++] = *s; w += a;
    }
    buf[n++] = '.'; buf[n++] = '.'; buf[n++] = '.'; buf[n] = 0;
    gfx_text(g, f, x, y, rgb, buf);
}
void gfx_text_center(gfx_t *g, const gfx_font_t *f, int32_t x, int32_t y, int32_t w, uint32_t rgb, const char *s)
{
    gfx_text(g, f, x + (w - gfx_text_width(f, s)) / 2, y, rgb, s);
}
void gfx_text_right(gfx_t *g, const gfx_font_t *f, int32_t xr, int32_t y, uint32_t rgb, const char *s)
{
    gfx_text(g, f, xr - gfx_text_width(f, s), y, rgb, s);
}
