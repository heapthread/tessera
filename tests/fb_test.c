/* Host test: verifies fb.c pixel addressing/format handling against a fake PDC. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "fb.h"
#include "hw/lcd.h"

int main(void)
{
    static uint8_t mem[400 * 240 * 4];
    uint32_t regs[0x100 / 4] = {0};
    /* host pointers are 64-bit: fake the address through a local copy of fb_t */
    fb_t fb;
    regs[PDC_FB_A_ADDR1 / 4] = 1;                       /* non-zero placeholder */
    regs[PDC_FB_FORMAT / 4]  = PDC_FMT_RGB8;
    regs[PDC_FB_STRIDE / 4]  = 240 * 3;
    assert(fb_init(&fb, regs, 400, 240) == 0);
    assert(fb.bpp == 3);
    fb.base = mem;
    fb_put(&fb, 0, 0, 0x112233);                        /* top-left -> last pixel of column 0 */
    assert(mem[239 * 3 + 0] == 0x33 && mem[239 * 3 + 1] == 0x22 && mem[239 * 3 + 2] == 0x11);
    fb_put(&fb, 399, 239, 0xAABBCC);                    /* bottom-right -> first pixel, last column */
    assert(mem[399 * 720] == 0xCC);
    regs[PDC_FB_FORMAT / 4] = PDC_FMT_RGBA4;
    assert(fb_init(&fb, regs, 400, 240) == -1);         /* unsupported format rejected */
    regs[PDC_FB_FORMAT / 4] = PDC_FMT_RGB565;
    regs[PDC_FB_STRIDE / 4] = 240 * 2;
    assert(fb_init(&fb, regs, 400, 240) == 0);
    fb.base = mem; fb_put(&fb, 0, 239, 0xFF0000);       /* y=239 -> offset 0 */
    assert(mem[0] == 0x00 && mem[1] == 0xF8);
    puts("fb_test ok");
    return 0;
}
