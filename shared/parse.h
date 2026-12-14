/* Pure parsing/formatting logic with no hardware access, host-tested in tests/parse_test.c. */
#ifndef TESSERA_PARSE_H
#define TESSERA_PARSE_H
#include <stdint.h>

/* HID_PAD raw (active low) -> pressed mask (active high, bits 0..11). */
uint32_t hid_pressed(uint16_t raw);
int soc_is_new3ds(uint16_t socinfo);

/* TSC page FBh reg 1: 26 big-endian u16: touchX[5], touchY[5], cpadY[8], cpadX[8] (GBATEK order). */
#define CDC_ADC_BYTES 52u
typedef struct { uint16_t tx[5], ty[5], cy[8], cx[8]; } cdc_adc_t;
void cdc_decode(const uint8_t b[CDC_ADC_BYTES], cdc_adc_t *o);

typedef struct { int down; uint32_t x, y; uint16_t raw_x, raw_y; } touch_t;
/* UNVERIFIED: data = low 12 bits; "pressed" = top nibble of both X and Y raw words is zero and the values are non-zero. */
void cdc_touch(const cdc_adc_t *a, touch_t *t);
void touch_from_raw(uint16_t rx, uint16_t ry, touch_t *t);
/* Mean of 8 samples, 12 bit, then offset from 0x800. X negated ("X axis is inverted" in fastboot3DS). UNVERIFIED, uncalibrated. */
void cdc_cpad(const cdc_adc_t *a, int32_t *x, int32_t *y, uint16_t *raw_x, uint16_t *raw_y);
void cpad_from_raw(uint16_t rx, uint16_t ry, int32_t *x, int32_t *y);

typedef struct { uint8_t pct; int charging, adapter, shell_open; } mcu_state_t;
/* flags = reg 0x0F. Polarity of shell/charge bits is NOT documented: assumed 1 = open / charging. */
void mcu_decode_flags(uint8_t pct, uint8_t flags, mcu_state_t *s);

/* 100-byte notification LED pattern (3dbrew MCURTC:SetInfoLEDPattern): {delay, smoothing, loop_delay, blink}, R[32], G[32], B[32]. */
#define MCU_LED_BYTES 100u
void led_pattern_solid(uint8_t r, uint8_t g, uint8_t b, uint8_t out[MCU_LED_BYTES]);

/* Demo colour cycle. */
#define LED_COLOR_COUNT 8u
void led_color(uint32_t idx, uint8_t *r, uint8_t *g, uint8_t *b);
const char *led_color_name(uint32_t idx);
#endif
