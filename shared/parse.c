#include "parse.h"

uint32_t hid_pressed(uint16_t raw) { return (uint32_t)(~raw) & 0xFFFu; }
int soc_is_new3ds(uint16_t s) { return (s & 6u) != 0; }

void cdc_decode(const uint8_t b[CDC_ADC_BYTES], cdc_adc_t *o)
{
    uint16_t *dst[26];
    uint32_t n = 0;
    for (uint32_t i = 0; i < 5; i++) dst[n++] = &o->tx[i];
    for (uint32_t i = 0; i < 5; i++) dst[n++] = &o->ty[i];
    for (uint32_t i = 0; i < 8; i++) dst[n++] = &o->cy[i];
    for (uint32_t i = 0; i < 8; i++) dst[n++] = &o->cx[i];
    for (uint32_t i = 0; i < 26; i++) *dst[i] = (uint16_t)((b[2 * i] << 8) | b[2 * i + 1]);
}

void touch_from_raw(uint16_t rx, uint16_t ry, touch_t *t)
{
    t->raw_x = rx; t->raw_y = ry;
    t->down = !((rx | ry) & 0xF000u) && rx && ry;
    uint32_t x = rx & 0xFFFu, y = ry & 0xFFFu;
    t->x = (x * 320u) >> 12;      /* scaling as in fastboot3DS hid.c (commented-out code): *320/4096, *240/4096 */
    t->y = (y * 240u) >> 12;
}
void cdc_touch(const cdc_adc_t *a, touch_t *t) { touch_from_raw(a->tx[0], a->ty[0], t); }

void cpad_from_raw(uint16_t rx, uint16_t ry, int32_t *x, int32_t *y)
{
    *x = 0x800 - (int32_t)(rx & 0xFFFu);
    *y = (int32_t)(ry & 0xFFFu) - 0x800;
}
void cdc_cpad(const cdc_adc_t *a, int32_t *x, int32_t *y, uint16_t *raw_x, uint16_t *raw_y)
{
    uint32_t sx = 0, sy = 0;
    for (uint32_t i = 0; i < 8; i++) { sx += a->cx[i] & 0xFFFu; sy += a->cy[i] & 0xFFFu; }
    *raw_x = (uint16_t)(sx >> 3); *raw_y = (uint16_t)(sy >> 3);
    cpad_from_raw(*raw_x, *raw_y, x, y);
}

void mcu_decode_flags(uint8_t pct, uint8_t f, mcu_state_t *s)
{
    s->pct = pct > 100 ? 100 : pct;
    s->charging = !!(f & (1u << 4));
    s->adapter = !!(f & (1u << 3));
    s->shell_open = !!(f & (1u << 1));
}

void led_pattern_solid(uint8_t r, uint8_t g, uint8_t b, uint8_t out[MCU_LED_BYTES])
{
    out[0] = 0x10;   /* delay per step: 1 s (1/16 s units); irrelevant, all steps equal */
    out[1] = 0x00;   /* smoothing */
    out[2] = 0xFF;   /* loop delay 0xFF = play once, holds last (identical) step */
    out[3] = 0x00;   /* blink speed (unused without smoothing) */
    for (uint32_t i = 0; i < 32; i++) { out[4 + i] = r; out[36 + i] = g; out[68 + i] = b; }
}

static const struct { const char *n; uint8_t r, g, b; } cols[LED_COLOR_COUNT] = {
    { "OFF", 0, 0, 0 }, { "RED", 255, 0, 0 }, { "GREEN", 0, 255, 0 }, { "BLUE", 0, 0, 255 },
    { "YELLOW", 255, 160, 0 }, { "CYAN", 0, 200, 255 }, { "MAGENTA", 255, 0, 200 }, { "WHITE", 255, 255, 255 },
};
void led_color(uint32_t i, uint8_t *r, uint8_t *g, uint8_t *b)
{ i %= LED_COLOR_COUNT; *r = cols[i].r; *g = cols[i].g; *b = cols[i].b; }
const char *led_color_name(uint32_t i) { return cols[i % LED_COLOR_COUNT].n; }
