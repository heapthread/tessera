#ifndef TESSERA_ARM9_SVC_H
#define TESSERA_ARM9_SVC_H
#include <stdint.h>
#include "parse.h"
#define MCU_LED_BYTES_ MCU_LED_BYTES
enum { CODEC_OK = 0, CODEC_NOT_READY = 1, CODEC_SPI_ERR = 2, CODEC_NO_DATA = 3 };
int  i2c_read(uint32_t base, uint8_t addr, uint8_t reg, uint8_t *buf, uint32_t n);
int  i2c_write(uint32_t base, uint8_t addr, uint8_t reg, const uint8_t *buf, uint32_t n);
int  mcu_init(void);
uint32_t mcu_bus(void);
int  mcu_read(uint8_t reg, uint8_t *v);
int  mcu_write_led(const uint8_t pat[MCU_LED_BYTES]);
int  codec_init(void);
int  codec_read(uint8_t buf[52], uint8_t *r26);
#endif
