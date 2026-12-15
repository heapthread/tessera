/* Host tests for shared/parse.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "parse.h"
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)

int main(void)
{
    CHECK(hid_pressed(0xFFFF) == 0);
    CHECK(hid_pressed(0xFFFE) == 1);                 /* A */
    CHECK(hid_pressed(0xF7FF) == (1u << 11));        /* Y */
    CHECK(hid_pressed(0xF000) == 0xFFF);
    CHECK(!soc_is_new3ds(1)); CHECK(soc_is_new3ds(3)); CHECK(soc_is_new3ds(7));

    uint8_t raw[CDC_ADC_BYTES];
    for (unsigned i = 0; i < 26; i++) { raw[2*i] = (uint8_t)(i >> 0); raw[2*i+1] = (uint8_t)(0x10 + i); }
    cdc_adc_t a; cdc_decode(raw, &a);
    CHECK(a.tx[0] == 0x0010); CHECK(a.tx[4] == 0x0414);
    CHECK(a.ty[0] == 0x0515); CHECK(a.cy[0] == 0x0A1A); CHECK(a.cx[7] == 0x1929);

    memset(raw, 0, sizeof raw);
    raw[0] = 0x08; raw[1] = 0x00;                    /* tx0 = 0x800 */
    raw[10] = 0x04; raw[11] = 0x00;                  /* ty0 = 0x400 */
    cdc_decode(raw, &a);
    touch_t t; cdc_touch(&a, &t);
    CHECK(t.down && t.x == 172 && t.y == 52);   /* (0x800-0xEA)*6229>>16, (0x400-0x104)*4490>>16 */
    raw[0] = 0x0F; raw[1] = 0x11; raw[10] = 0x0E; raw[11] = 0xB3; cdc_decode(raw, &a); cdc_touch(&a, &t); CHECK(t.x == 319 && t.y == 239);
    raw[0] = 0x00; raw[1] = 0x10; raw[10] = 0x01; raw[11] = 0x00; cdc_decode(raw, &a); cdc_touch(&a, &t); CHECK(t.x == 0 && t.y == 0);
    raw[0] = 0x08; raw[1] = 0x00; raw[10] = 0x04; raw[11] = 0x00; cdc_decode(raw, &a);
    raw[0] = 0x18; cdc_decode(raw, &a); cdc_touch(&a, &t); CHECK(!t.down);
    memset(raw, 0, sizeof raw); cdc_decode(raw, &a); cdc_touch(&a, &t); CHECK(!t.down);

    for (unsigned i = 0; i < 8; i++) { raw[2*(10+i)] = 0x0A; raw[2*(10+i)+1] = 0x00;   /* cy = 0xA00 */
                                       raw[2*(18+i)] = 0x06; raw[2*(18+i)+1] = 0x00; } /* cx = 0x600 */
    cdc_decode(raw, &a);
    int32_t cx, cy; uint16_t rx, ry; cdc_cpad(&a, &cx, &cy, &rx, &ry);
    CHECK(rx == 0x600 && ry == 0xA00 && cx == 0x7F9 - 0x600 && cy == 0xA00 - 0x82E);

    mcu_state_t s; mcu_decode_flags(250, 0x1A, &s);
    CHECK(s.pct == 100 && s.charging && s.adapter && s.shell_open);
    mcu_decode_flags(42, 0x00, &s);
    CHECK(s.pct == 42 && !s.charging && !s.adapter && !s.shell_open);

    uint8_t p[MCU_LED_BYTES]; led_pattern_solid(1, 2, 3, p);
    CHECK(sizeof p == 100);
    for (unsigned i = 0; i < 32; i++) { CHECK(p[4+i] == 1 && p[36+i] == 2 && p[68+i] == 3); }
    uint8_t r, g, b;
    for (unsigned i = 0; i < LED_COLOR_COUNT; i++) { led_color(i, &r, &g, &b); CHECK(led_color_name(i)); }
    led_color(0, &r, &g, &b); CHECK(!r && !g && !b);
    led_color(LED_COLOR_COUNT + 1, &r, &g, &b); CHECK(r == 255 && !g && !b);
    printf("parse_test OK\n");
    return 0;
}
