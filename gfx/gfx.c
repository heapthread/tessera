#include "gfx.h"
#include "hw/lcd.h"

#define PDC_B_ADDR1 0x94u   /* 3dbrew GPU/External_Registers: framebuffer B first/second address (top screen right eye) */
#define PDC_B_ADDR2 0x98u
#define PDC_VCOUNT  0x54u        /* 3dbrew: vertical beam position counter (read only here) */
#define PDC_VIRQ    0x40u        /* 3dbrew: V interrupt timing (read for diagnostics only) */

int gfx_vsync_allowed = 1;
int gfx_opt_fasttext = 0;   /* 1: text565 fast path (0cc54dd), default off = 2fb64e1 behaviour */
int gfx_opt_settle2 = 1;    /* 1: VCount settle accepts one refresh as done (0cc54dd) */

/* ---- per-primitive profiling: time spent inside the outermost primitive call, by kind (microseconds, see gfx_us) ---- */
uint32_t gfx_prof_us[GFX_PROF_N];
static int prof_depth;
typedef struct { uint32_t t; int k, outer; } prof_t;
static prof_t prof_start(int k) { prof_t p; p.k = k; p.outer = prof_depth++ == 0; p.t = p.outer ? gfx_us() : 0; return p; }
static void prof_end(prof_t *p) { prof_depth--; if (p->outer) gfx_prof_us[p->k] += gfx_us() - p->t; }
#define PROF(k) prof_t _pf __attribute__((cleanup(prof_end))) = prof_start(k)

void (*gfx_pdc_write_hook)(volatile uint32_t *regs, uint32_t off, uint32_t val);   /* host test: models write-1-to-clear */
static void pdc_write(volatile uint32_t *regs, uint32_t off, uint32_t v)
{
    if (gfx_pdc_write_hook) gfx_pdc_write_hook(regs, off, v); else regs[off / 4] = v;
}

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

static inline void drain(void)
{
#ifdef __arm__
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 4" :: "r"(0) : "memory");   /* drain the write buffer: pixels must be in VRAM before the LCD is told to use them */
#endif
}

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

void gfx_init_double(gfx_t *g, const fb_t *front, volatile uint32_t *pdc, int is_top, uint8_t *spare0, uint8_t *spare1, int allow_hwflip)
{
    *g = (gfx_t){ 0 };
    g->fb = *front;
    g->pdc = pdc;
    g->is_top = is_top;
    uint32_t bytes = front->stride * front->width;
    int hw = allow_hwflip && pdc;
    uint32_t sel = 0;
    if (hw) {
        uint32_t a1 = pdc[PDC_FB_A_ADDR1 / 4], a2 = pdc[PDC_FB_A_ADDR2 / 4];
        sel = pdc[PDC_FB_SELECT / 4] & 1u;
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
    g->buf[1] = spare0;
    g->buf[2] = spare1;
    g->nbuf = (hw && spare1) ? 3 : 2;
    g->disp = 0; g->pend = -1; g->di = 1;
    g->slot = hw ? (int)sel : 0;
    copy_words(spare0, front->base, bytes);          /* every draw target starts as a copy of what is on screen */
    if (g->nbuf == 3) copy_words(spare1, front->base, bytes);
    g->fb.base = spare0;
    reset_clip(g);
    if (hw && gfx_vsync_allowed) gfx_set_vsync(g, 1);
}

/* Ways to learn that a flip has really happened (3dbrew GPU/External_Registers; read-only polling, no interrupt, no register configuration):
 *   method 3: PDC VCount (0x54), the vertical beam counter. It counts up once per refresh and wraps; a wrap seen after the flip request
 *             means the vblank at the end of the cycle has passed, so the old buffer is no longer scanned out;
 *   method 1: PDC 0x78 bit 4 "currently displaying framebuffer" follows `select` at the next vblank.
 * Each is verified before it is trusted; otherwise flips are confirmed by timing (18 ms).
 * probe_code: 40 method 3 ok; 10 method 1 ok; otherwise <v><b>: v = 41 counter constant, 42 never wrapped, 43 period not 12..22 ms,
 * b = 11 bit4 != current slot, 12 no change after flip, 13 no change on flip back (e.g. 4112); 30 = probing off. */
static int bit4(const gfx_t *g) { return (int)((g->pdc[PDC_FB_SELECT / 4] >> 4) & 1u); }

static int wait_bit4(const gfx_t *g, int want, uint32_t *at)
{
    uint32_t t0 = gfx_ms();
    while (bit4(g) != want) {
        if ((uint32_t)(gfx_ms() - t0) > 45u) return 0;
        gfx_sleep_ms(0);
    }
    *at = gfx_ms();
    return 1;
}

static int probe_bit4(gfx_t *g)
{
    volatile uint32_t *p = g->pdc;
    int cur = g->slot, other = cur ^ 1;
    if (bit4(g) != cur) return 11;
    uint32_t addr = p[(cur ? PDC_FB_A_ADDR2 : PDC_FB_A_ADDR1) / 4], t;
    pdc_write(p, other ? PDC_FB_A_ADDR2 : PDC_FB_A_ADDR1, addr);               /* same picture in both slots: the test flip is invisible */
    if (g->mirror_b) pdc_write(p, other ? PDC_B_ADDR2 : PDC_B_ADDR1, addr);
    drain();
    pdc_write(p, PDC_FB_SELECT, (uint32_t)other);
    int ok = wait_bit4(g, other, &t);
    pdc_write(p, PDC_FB_SELECT, (uint32_t)cur);
    if (!ok) { uint32_t t2; wait_bit4(g, cur, &t2); return 12; }
    if (!wait_bit4(g, cur, &t)) return 13;
    return 10;
}

static int probe_vcount(gfx_t *g)
{
    volatile uint32_t *p = g->pdc;
    uint32_t t0 = gfx_ms(), last = p[PDC_VCOUNT / 4] & 0xFFFFu, vmax = last, wraps = 0, tw[2] = { 0, 0 }, changes = 0;
    while ((uint32_t)(gfx_ms() - t0) < 70u && wraps < 2) {
        uint32_t v = p[PDC_VCOUNT / 4] & 0xFFFFu;
        if (v != last) changes++;
        if (v < last) { tw[wraps++] = gfx_ms(); }
        if (v > vmax) vmax = v;
        last = v;
        gfx_sleep_ms(0);
    }
    g->vmax = vmax;
    g->vline = p[PDC_VIRQ / 4] & 0xFFFFu;
    if (changes < 4) return 41;
    if (wraps < 2) return 42;
    uint32_t d = tw[1] - tw[0];
    return d >= 12u && d <= 22u ? 40 : 43;
}

void gfx_set_vsync(gfx_t *g, int on)
{
    gfx_sync(g);
    g->method = 0;
    if (!(on && g->hwflip && g->pdc)) { g->probe_code = 30; return; }
    int cv = probe_vcount(g);
    if (cv == 40) { g->method = 3; g->probe_code = 40; return; }
    int cb = probe_bit4(g);
    if (cb == 10) { g->method = 1; g->probe_code = 10; return; }
    g->probe_code = cv * 100 + cb;
}

/* A pending flip has been applied once the LCD has passed a vblank after our register write. All methods mean the old front
 * buffer is no longer being read; the timed fallback assumes one refresh plus margin. */
static void settle(gfx_t *g)
{
    if (g->pend < 0) return;
    int done;
    if (g->method == 3) {
        uint32_t v = g->pdc[PDC_VCOUNT / 4] & 0xFFFFu;
        done = v < g->vc_last;                           /* the counter wrapped since the request */
        if (!gfx_opt_settle2) {
            g->vc_last = v;
            if (!done && (int32_t)(gfx_ms() - g->pend_ready) >= 60) { g->method = 0; g->fallbacks++; done = 1; }
        } else if (!done && (int32_t)(gfx_ms() - g->pend_ready) >= 0) {   /* a slow frame can skip over the wrap: after one refresh it has certainly happened */
            done = 1;                                    /* a counter that really stands still degrades to the 18 ms timed wait by itself */
        }
        if (gfx_opt_settle2) g->vc_last = v;
    } else if (g->method == 1) {
        done = bit4(g) == (g->slot ^ 1);
        if (!done && (int32_t)(gfx_ms() - g->pend_ready) >= 60) { g->method = 0; g->fallbacks++; done = 1; }
    } else done = (int32_t)(gfx_ms() - g->pend_ready) >= 0;
    if (done) { g->disp = g->pend; g->slot ^= 1; g->pend = -1; }
}

void gfx_sync(gfx_t *g)
{
    if (!g->hwflip) return;
    for (settle(g); g->pend >= 0; settle(g))
        gfx_sleep_ms(g->method == 3 ? 0 : 1);            /* VCount: only yield (sleep 0) so a wrap is seen within microseconds, not a 1-2 ms tick */
}

void gfx_set_hwflip(gfx_t *g, int allow_hwflip)
{
    if (!g->buf[1]) return;
    gfx_sync(g);
    fb_t f = gfx_front_fb(g);
    uint8_t *s0, *s1 = 0;
    if (g->hwflip) {
        int k1 = g->disp + 1, k2 = g->disp + 2;
        if (k1 >= g->nbuf) k1 -= g->nbuf;
        if (k2 >= g->nbuf) k2 -= g->nbuf;
        s0 = g->buf[k1];
        if (g->nbuf == 3) s1 = g->buf[k2];
    } else { s0 = g->buf[1]; s1 = g->buf[2]; }
    volatile uint32_t *pdc = g->pdc;
    int top = g->is_top, rep = g->replace;
    gfx_init_double(g, &f, pdc, top, s0, s1, allow_hwflip);
    g->replace = rep;
}

void gfx_begin(gfx_t *g)
{
    if (!g->hwflip) return;
    for (;;) {
        settle(g);
        for (int i = 0; i < g->nbuf; i++) {              /* a buffer that is neither on screen nor waiting to be */
            int k = g->di + i; if (k >= g->nbuf) k -= g->nbuf;
            if (k != g->disp && k != g->pend) { g->di = k; g->fb.base = g->buf[k]; return; }
        }
        gfx_sleep_ms(1);                                  /* double buffering: the old front is still being scanned out */
    }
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
        copy_words(g->buf[0], g->buf[1], bytes);      /* draw target is buf[1], screen is buf[0] */
        drain();
        return;
    }
    if (g->replace) settle(g);                        /* the newest frame wins: a pending flip that was not applied yet is simply replaced (its buffer becomes free) */
    else gfx_sync(g);                                 /* never replace a flip the hardware may not have applied yet */
    int back = g->slot ^ 1;                           /* register slot that is not on screen */
    uint32_t addr = (uint32_t)(uintptr_t)g->buf[g->di];
    volatile uint32_t *p = g->pdc;
    drain();
    pdc_write(p, back ? PDC_FB_A_ADDR2 : PDC_FB_A_ADDR1, addr);
    if (g->mirror_b) pdc_write(p, back ? PDC_B_ADDR2 : PDC_B_ADDR1, addr);
    drain();
    /* select takes effect at the next vertical blank */
    pdc_write(p, PDC_FB_SELECT, (uint32_t)back);
    g->vc_last = p[PDC_VCOUNT / 4] & 0xFFFFu;
    g->pend = g->di;
    g->pend_ready = gfx_ms() + 18u;                   /* timed fallback: one refresh (16.7 ms) plus a millisecond of timer granularity */
}

fb_t gfx_front_fb(const gfx_t *g)
{
    fb_t f = g->fb;
    if (g->buf[1]) f.base = g->hwflip ? g->buf[g->disp] : g->buf[0];
    return f;
}

/* ---- damage tracking ---- */
void gfx_dmg_init(gfx_dmg_t *d, int32_t w, int32_t h) { *d = (gfx_dmg_t){ 0 }; d->full_w = w; d->full_h = h; }

static int64_t rarea(const gfx_rect_t *r) { return (int64_t)r->w * r->h; }
static int contains(const gfx_rect_t *a, const gfx_rect_t *b) { return b->x >= a->x && b->y >= a->y && b->x + b->w <= a->x + a->w && b->y + b->h <= a->y + a->h; }

/* The same area is often damaged in several of the frames a buffer missed (an animation): draw it once. Rectangles that lie inside
 * another are dropped, and two rectangles whose bounding box is no bigger than both together are replaced by it. */
static int merge_rects(gfx_rect_t *r, int n)
{
    for (int again = 1; again;) {
        again = 0;
        for (int i = 0; i < n && !again; i++)
            for (int j = i + 1; j < n && !again; j++) {
                gfx_rect_t u;
                int32_t x0 = imin(r[i].x, r[j].x), y0 = imin(r[i].y, r[j].y);
                u = (gfx_rect_t){ x0, y0, imax(r[i].x + r[i].w, r[j].x + r[j].w) - x0, imax(r[i].y + r[i].h, r[j].y + r[j].h) - y0 };
                if (contains(&r[i], &r[j]) || rarea(&u) <= rarea(&r[i]) + rarea(&r[j])) {
                    r[i] = contains(&r[i], &r[j]) ? r[i] : u;
                    r[j] = r[--n];
                    again = 1;
                }
            }
    }
    return n;
}

int gfx_dmg_collect(gfx_dmg_t *d, int buf, const gfx_rect_t *cur, int n_cur, gfx_rect_t *out)
{
    uint32_t f = ++d->frame, slot = f & (GFX_DMG_FRAMES - 1u);
    if (n_cur > GFX_DMG_RECTS) n_cur = GFX_DMG_RECTS;
    for (int i = 0; i < n_cur; i++) d->r[slot][i] = cur[i];
    d->n[slot] = n_cur;
    uint32_t gen = d->gen[buf];
    d->gen[buf] = f;
    int n = 0, full = f - gen >= GFX_DMG_FRAMES;
    for (uint32_t k = gen + 1; !full && k <= f; k++) {
        uint32_t s = k & (GFX_DMG_FRAMES - 1u);
        for (int i = 0; i < d->n[s]; i++) {
            if (n == GFX_DMG_OUT) { full = 1; break; }
            out[n++] = d->r[s][i];
        }
    }
    if (full) { out[0] = (gfx_rect_t){ 0, 0, d->full_w, d->full_h }; return 1; }
    return merge_rects(out, n);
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
    PROF(0);
    int32_t x1 = imin(x + w, g->cx1), y1 = imin(y + h, g->cy1);
    x = imax(x, g->cx0); y = imax(y, g->cy0);
    if (x >= x1 || y >= y1) return;
    fb_fill_rect(&g->fb, x, y, x1 - x, y1 - y, rgb);
}
void gfx_clear(gfx_t *g, uint32_t rgb) {
    PROF(0); fb_fill_rect(&g->fb, 0, 0, (int32_t)g->fb.width, (int32_t)g->fb.height, rgb); }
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
    PROF(0);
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
    PROF(1);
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
        else if (f->bpp == 2) {
            int32_t k = 0;
            if (((uintptr_t)p & 2u) && n) { *(uint16_t *)p = (uint16_t)rowc[0]; k = 1; }
            uint32_t *w4 = (uint32_t *)(p + 2 * k);
            for (; k + 1 < n; k += 2) *w4++ = (rowc[k] & 0xFFFFu) | (rowc[k + 1] << 16);       /* two pixels per store */
            if (k < n) *(uint16_t *)w4 = (uint16_t)rowc[k];
        } else if (f->bpp == 3 && al4) {
            int32_t k = 0;
            while (k < n && ((uintptr_t)p & 3u)) { uint32_t v = rowc[k++]; p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p += 3; }
            uint32_t *w4 = (uint32_t *)p;
            for (; k + 3 < n; k += 4) {                                                          /* four pixels = three words */
                uint32_t c0 = rowc[k] & 0xFFFFFFu, c1 = rowc[k + 1] & 0xFFFFFFu, c2 = rowc[k + 2] & 0xFFFFFFu, c3 = rowc[k + 3] & 0xFFFFFFu;
                w4[0] = c0 | (c1 << 24); w4[1] = (c1 >> 8) | (c2 << 16); w4[2] = (c2 >> 16) | (c3 << 8); w4 += 3;
            }
            p = (uint8_t *)w4;
            for (; k < n; k++, p += 3) { uint32_t v = rowc[k]; p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); }
        }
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
    PROF(2);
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
    PROF(2);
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
    PROF(2);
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
    PROF(4);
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
    PROF(4);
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

void gfx_text_bg(gfx_t *g, uint32_t rgb) { g->use_bg = 1; g->text_bg = rgb; }
void gfx_text_bg_off(gfx_t *g) { g->use_bg = 0; }
void gfx_text_grad(gfx_t *g, uint32_t top, uint32_t bottom, int32_t y0, int32_t h)
{
    uint32_t inv = 0, rem = 255u << 16, hh = (uint32_t)(h > 0 ? h : 1);        /* 255 * 65536 / h by bit-serial division */
    for (int bit = 23; bit >= 0; bit--) { if ((hh << bit) <= rem) { rem -= hh << bit; inv |= 1u << bit; } }
    g->use_bg = 2; g->gr_top = top; g->gr_bot = bottom; g->gr_inv = inv; g->gr_y0 = y0;
}

/* RGB565 text on a flat known background (gfx_text_bg): no VRAM reads, no per-pixel format switch, 5-bit alpha blend of the packed
 * colours (green split from red/blue with the 0x07E0F81F mask), halfword stores down each column (a column is contiguous in memory). */
static int32_t text565(gfx_t *g, const gfx_font_t *f, int32_t x, int32_t base, uint32_t rgb, const char *s)
{
    const uint32_t M = 0x07E0F81Fu;
    uint32_t fg = fb_pack(&g->fb, rgb), bg = fb_pack(&g->fb, g->text_bg);
    uint32_t FG = (fg | fg << 16) & M, BG = (bg | bg << 16) & M;
    for (; *s; s++) {
        const gfx_glyph_t *gl = glyph(f, (unsigned char)*s);
        int32_t gx = x + gl->xo, gy = base + gl->yo;
        if (gl->w && gx < g->cx1 && gx + gl->w > g->cx0 && gy < g->cy1 && gy + gl->h > g->cy0) {
            int32_t j0 = g->cy0 > gy ? g->cy0 - gy : 0, j1 = gy + gl->h > g->cy1 ? g->cy1 - gy : gl->h;
            for (int32_t i = 0; i < gl->w; i++) {
                int32_t px = gx + i;
                if (px < g->cx0 || px >= g->cx1) continue;
                const unsigned char *src = f->px + gl->off + (uint32_t)j0 * gl->w + i;
                volatile uint16_t *d = (volatile uint16_t *)(void *)(g->fb.base + (uint32_t)px * g->fb.stride + (g->fb.height - 1u - (uint32_t)(gy + j0)) * 2u);
                for (int32_t j = j0; j < j1; j++, src += gl->w, d--) {
                    uint32_t a = *src;
                    if (!a) continue;
                    if (a >= 250) { *d = (uint16_t)fg; continue; }
                    uint32_t r = (BG + (((FG - BG) * (a >> 3)) >> 5)) & M;
                    *d = (uint16_t)(r | r >> 16);
                }
            }
        }
        x += gl->adv;
    }
    return x;
}

int32_t gfx_text(gfx_t *g, const gfx_font_t *f, int32_t x, int32_t y, uint32_t rgb, const char *s)
{
    PROF(3);
    int32_t base = y + f->ascent;
    if (g->use_bg == 2) {
        int32_t yc = y + f->height / 2 - g->gr_y0; if (yc < 0) yc = 0;
        uint32_t a = ((uint32_t)yc * g->gr_inv) >> 16; if (a > 255) a = 255;
        g->text_bg = gfx_mix(g->gr_top, g->gr_bot, a);
    }
    if (gfx_opt_fasttext && g->use_bg && g->fb.format == PDC_FMT_RGB565) return text565(g, f, x, base, rgb, s);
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
                    wr_rgb(&g->fb, p, a >= 250 ? rgb : gfx_mix(g->use_bg ? g->text_bg : rd_rgb(&g->fb, p), rgb, a));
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
