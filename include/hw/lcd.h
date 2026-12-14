/* LCD / PDC framebuffer registers (ARM11 physical addresses).
 * Source: 3dbrew "GPU/External Registers" (PDC0 = top @0x10400400,
 * PDC1 = bottom @0x10400500). Offsets 0x68/0x6C/0x70/0x78/0x90 as listed
 * there; also used by libctru gfx and GodMode9 screen init.
 * Tessera only READS these; it never reprograms the LCDs. */
#ifndef TESSERA_HW_LCD_H
#define TESSERA_HW_LCD_H
#include <stdint.h>

#define PDC0_BASE 0x10400400u   /* top screen    (400x240) */
#define PDC1_BASE 0x10400500u   /* bottom screen (320x240) */

#define PDC_FB_A_ADDR1  0x68u   /* framebuffer A first address  */
#define PDC_FB_A_ADDR2  0x6Cu   /* framebuffer A second (right eye / same) */
#define PDC_FB_FORMAT   0x70u   /* bits2:0 color format, see below */
#define PDC_FB_SELECT   0x78u   /* bit0 selects A/B */
#define PDC_FB_STRIDE   0x90u   /* bytes per column, multiple of 8 */

#define PDC_FMT_MASK    0x7u
#define PDC_FMT_RGBA8   0u
#define PDC_FMT_RGB8    1u
#define PDC_FMT_RGB565  2u
#define PDC_FMT_RGB5A1  3u
#define PDC_FMT_RGBA4   4u

#define SCREEN_TOP_W    400u
#define SCREEN_BOT_W    320u
#define SCREEN_H        240u

#define PDC_REG(base, off) (*(volatile uint32_t *)((base) + (off)))

#endif
