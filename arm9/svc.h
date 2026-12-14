#ifndef TESSERA_ARM9_SVC_H
#define TESSERA_ARM9_SVC_H
/* Hardware access layer shared by the ARM9 (served over PXI) and ARM11 (used directly when the ARM9 path does not reach the device). */
#include <stdint.h>
#include "parse.h"
enum { CODEC_OK = 0, CODEC_NOT_READY = 1, CODEC_SPI_ERR = 2, CODEC_NO_DATA = 3 };
typedef struct { uint8_t ok, ver, pct, flags, cnt; } mcu_diag_t;   /* ok: bit0 reg0 read, bit1 reg0B, bit2 reg0F */
int  i2c_read(uint32_t base, uint8_t addr, uint8_t reg, uint8_t *buf, uint32_t n);
int  i2c_write(uint32_t base, uint8_t addr, uint8_t reg, const uint8_t *buf, uint32_t n);
int  mcu_read(uint32_t base, uint8_t reg, uint8_t *v);
void mcu_probe(uint32_t base, mcu_diag_t *d);
int  mcu_write_led(uint32_t base, const uint8_t pat[MCU_LED_BYTES]);
int  codec_init(void);
int  codec_read(uint8_t buf[52], uint8_t *r26);
#endif
