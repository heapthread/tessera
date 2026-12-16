#ifndef TESSERA_GFX_H
#define TESSERA_GFX_H
/* Tessera graphics layer (M5). Drawing is done on a gfx_t: a target framebuffer (column-major, rotated, any of the
 * three 3DS pixel formats), a clip rectangle, and optionally a pair of buffers for double buffering.
 *
 * Colours are 0xRRGGBB everywhere. No division and no unaligned accesses (ARM11 build rules). */
#include <stdint.h>
#include "fb.h"

typedef struct { uint16_t off; uint8_t w, h; int8_t xo, yo; uint8_t adv; } gfx_glyph_t;
typedef struct {
    const gfx_glyph_t *gl;     /* ASCII first .. first+94 */
    const unsigned char *px;   /* 8-bit coverage, row-major per glyph */
    uint8_t first, height, ascent;
} gfx_font_t;
extern const gfx_font_t gfx_font_small, gfx_font_normal, gfx_font_title;

typedef struct gfx {
    fb_t fb;                   /* current draw target */
    int32_t cx0, cy0, cx1, cy1;/* clip rectangle [cx0,cx1) x [cy0,cy1) */
    /* double / triple buffering */
    uint8_t *buf[3];           /* buf[0] starts as the screen's own buffer; copy mode uses buf[0] = screen, buf[1] = draw target */
    int nbuf;                  /* 2 or 3 */
    int disp;                  /* buffer on screen (hw flip) */
    int pend;                  /* buffer whose flip has been requested but not yet applied, or -1 */
    int di;                    /* index of the current draw target */
    int slot;                  /* PDC register slot (0 = 0x68, 1 = 0x6C) that is on screen */
    int hwflip;                /* 1: present() flips PDC registers; 0: present() copies to the front buffer */
    volatile uint32_t *pdc;    /* PDC register block (NULL on the host) */
    int is_top;
    int method;                /* how flips are confirmed: 0 timed (18 ms), 1 PDC bit 4 (displayed buffer), 3 VCount wrap; see gfx.c */
    uint32_t vc_last, vmax, vline;   /* VCount bookkeeping; vmax / vline (V interrupt timing) are diagnostics */
    int probe_code;            /* result of the probe (gfx.c), for diagnostics */
    uint32_t fallbacks;        /* times a polled indicator stopped working and timing took over */
    int mirror_b;              /* top screen: also program the right-eye (B) slots */
    uint32_t pend_ready;       /* gfx_ms() value from which the pending flip counts as applied */
    uint32_t frames;
    int replace;               /* 1: gfx_present does not wait for the previous flip; it replaces a pending one (use for the screen that is not the pacing screen) */
    int use_bg; uint32_t text_bg;
    uint32_t gr_top, gr_bot, gr_inv; int32_t gr_y0;   /* gfx_text_grad(): background is a vertical gradient, text blends against its colour at the line centre */   /* gfx_text_bg(): text is blended against this colour instead of reading the screen (fast; only valid on flat backgrounds) */
    const char *mode;          /* "HW FLIP", "COPY" or "SINGLE" for on-screen diagnostics */
} gfx_t;

/* Platform hooks (arm11 provides real ones; the host test provides fakes). */
uint32_t gfx_ms(void);
uint32_t gfx_us(void);                         /* microsecond clock, provided by the platform; only used for profiling */
#define GFX_PROF_N 5                           /* 0 fill, 1 gradient, 2 round/disc, 3 text, 4 blit */
extern uint32_t gfx_prof_us[GFX_PROF_N];
extern int gfx_opt_fasttext, gfx_opt_settle2;   /* experiments, default off */
void gfx_sleep_ms(uint32_t ms);

/* --- setup ---------------------------------------------------------------------------------------------------- */
/* Wrap an existing fb_t without double buffering (draws straight to the screen). */
void gfx_init_single(gfx_t *g, const fb_t *fb);
/* Double (spare1 = NULL) or triple buffer for the screen currently described by fb/pdc. spare0/spare1 are buffers of
 * fb->stride*fb->width bytes (VRAM). allow_hwflip=0 forces the copy path. Falls back to copy when hardware flipping looks unsafe.
 * Triple buffering lets drawing overlap the wait for the previous flip. */
void gfx_init_double(gfx_t *g, const fb_t *front, volatile uint32_t *pdc, int is_top, uint8_t *spare0, uint8_t *spare1, int allow_hwflip);
/* Switch an already double-buffered screen between hardware flip and copy presentation at run time. */
void gfx_set_hwflip(gfx_t *g, int allow_hwflip);
/* Selects a draw target that is safe to write (waits for a free buffer if there is none). Call before drawing each frame;
 * the target's content is from an earlier frame (g->di tells which buffer: see home screen for damage tracking). */
void gfx_begin(gfx_t *g);
extern int gfx_vsync_allowed;   /* default 1: gfx_init_double probes the VBlank flag; set 0 before init to stay timed */
extern void (*gfx_pdc_write_hook)(volatile uint32_t *regs, uint32_t off, uint32_t val);   /* tests only */
void gfx_set_vsync(gfx_t *g, int on);   /* on: probe the VCount wrap / bit 4 and use whichever behaves; off: timed */
/* Waits until the last flip has been applied, so gfx_front_fb() is exact. */
void gfx_sync(gfx_t *g);
/* Makes the drawn frame visible. */
void gfx_present(gfx_t *g);
typedef struct { int32_t x, y, w, h; } gfx_rect_t;
/* Same, but in COPY mode only the given rectangles are copied to the screen (everything else is already there). With HW FLIP the
 * whole buffer is flipped, so the caller must have brought the draw target fully up to date (see home screen: damage of the
 * last two frames). */
void gfx_present_rects(gfx_t *g, const gfx_rect_t *r, int n);
/* The buffer that is on screen now, as an fb_t (for legacy drawing code that writes the screen directly). */
fb_t gfx_front_fb(const gfx_t *g);

/* Damage tracking for multi-buffered drawing. Each frame the caller records the rectangles it changed; for the buffer it is
 * about to draw into, gfx_dmg_collect() returns everything that changed since that buffer was last drawn (full screen if
 * that is too long ago or too many rectangles). Draw "clip to rect, draw whole scene" for each returned rectangle. */
#define GFX_DMG_FRAMES 8
#define GFX_DMG_RECTS  8
#define GFX_DMG_OUT    16
typedef struct {
    gfx_rect_t r[GFX_DMG_FRAMES][GFX_DMG_RECTS];
    int n[GFX_DMG_FRAMES];
    uint32_t frame, gen[3];
    int32_t full_w, full_h;
} gfx_dmg_t;
void gfx_dmg_init(gfx_dmg_t *d, int32_t w, int32_t h);
int  gfx_dmg_collect(gfx_dmg_t *d, int buf, const gfx_rect_t *cur, int n_cur, gfx_rect_t *out);   /* returns count, <= GFX_DMG_OUT */

/* --- state ---------------------------------------------------------------------------------------------------- */
void gfx_clip(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t h);   /* intersect with the full screen */
void gfx_noclip(gfx_t *g);
uint32_t gfx_pack(const fb_t *fb, uint32_t rgb);           /* RGB -> native pixel value */

/* --- primitives ----------------------------------------------------------------------------------------------- */
void gfx_clear(gfx_t *g, uint32_t rgb);
void gfx_fill(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb);
void gfx_fill_alpha(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb, uint32_t a);   /* a 0..255 */
void gfx_vgradient(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t top, uint32_t bottom);
void gfx_hline(gfx_t *g, int32_t x, int32_t y, int32_t w, uint32_t rgb);
void gfx_vline(gfx_t *g, int32_t x, int32_t y, int32_t h, uint32_t rgb);
void gfx_frame(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb);              /* 1 px outline */
void gfx_round_fill(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t rgb);
void gfx_round_frame(gfx_t *g, int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t rgb);
void gfx_disc(gfx_t *g, int32_t cx, int32_t cy, int32_t r, uint32_t rgb);
void gfx_pixel(gfx_t *g, int32_t x, int32_t y, uint32_t rgb);
uint32_t gfx_getpixel(const gfx_t *g, int32_t x, int32_t y);                                   /* 0xRRGGBB */
uint32_t gfx_mix(uint32_t c0, uint32_t c1, uint32_t a);                                        /* a=0 -> c0, 255 -> c1 */

/* Image blit: src is w*h 32-bit 0xAARRGGBB pixels (alpha 0 skipped, 255 copied, else blended). */
void gfx_blit_argb(gfx_t *g, int32_t x, int32_t y, const uint32_t *src, int32_t w, int32_t h);
/* 1-bit mask (row-major, MSB first, rows padded to bytes) drawn in one colour: icons. */
void gfx_blit_mask1(gfx_t *g, int32_t x, int32_t y, const uint8_t *bits, int32_t w, int32_t h, uint32_t rgb);

/* Antialiased text normally reads each edge pixel back from the screen (slow on VRAM). On a flat background tell gfx the colour and
 * it blends against that instead and never reads. gfx_text_bg_off() returns to read-back. */
void gfx_text_bg(gfx_t *g, uint32_t rgb);
void gfx_text_bg_off(gfx_t *g);
/* Text over a vertical gradient drawn with gfx_vgradient(g, 0, y0, w, h, top, bottom): blends against the gradient colour at the line
 * centre (error: a few colour levels across one line) instead of reading VRAM. Ends with gfx_text_bg_off. */
void gfx_text_grad(gfx_t *g, uint32_t top, uint32_t bottom, int32_t y0, int32_t h);

/* --- text ----------------------------------------------------------------------------------------------------- */
/* (x,y) is the top-left of the line box. Returns the x after the last glyph. Characters outside ASCII 32..126 show '?'. */
int32_t gfx_text(gfx_t *g, const gfx_font_t *f, int32_t x, int32_t y, uint32_t rgb, const char *s);
int32_t gfx_text_width(const gfx_font_t *f, const char *s);
/* Draws with "..." if it does not fit in maxw. */
void gfx_text_fit(gfx_t *g, const gfx_font_t *f, int32_t x, int32_t y, int32_t maxw, uint32_t rgb, const char *s);
void gfx_text_center(gfx_t *g, const gfx_font_t *f, int32_t x, int32_t y, int32_t w, uint32_t rgb, const char *s);
void gfx_text_right(gfx_t *g, const gfx_font_t *f, int32_t xr, int32_t y, uint32_t rgb, const char *s);

#endif
