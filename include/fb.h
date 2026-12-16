#ifndef TESSERA_FB_H
#define TESSERA_FB_H
#include <stdint.h>

/* Describes one screen's framebuffer as currently programmed by the
 * bootloader (Luma3DS). Framebuffers are column-major, rotated: pixel
 * (x,y) lives at base + x*stride + (height-1-y)*bytes_per_pixel. */
typedef struct {
    uint8_t *base;
    uint32_t stride;   /* bytes between columns */
    uint32_t bpp;      /* bytes per pixel: 4, 3 or 2 */
    uint32_t format;   /* PDC_FMT_* */
    uint32_t width, height;
} fb_t;

/* Returns 0 on success, -1 if the programmed format is unsupported
 * or the address/stride is implausible. regs points at the PDC block. */
int  fb_init(fb_t *fb, volatile uint32_t *regs, uint32_t width, uint32_t height);
void fb_put(const fb_t *fb, uint32_t x, uint32_t y, uint32_t rgb);
void fb_fill(const fb_t *fb, uint32_t rgb);
/* Fast clipped rectangle fill (column runs, word stores). Same colours as fb_put. */
void fb_fill_rect(const fb_t *fb, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb);
/* RGB -> native pixel value (RGBA8: 0xRRGGBBFF word, RGB8: 0xRRGGBB, RGB565). */
uint32_t fb_pack(const fb_t *fb, uint32_t rgb);

#endif
