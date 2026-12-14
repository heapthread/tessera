/* I2C controller registers. Source: 3dbrew "I2C Registers" (WebFetch 2026-12-14): bus base addresses, CNT bit layout,
 * device table (device 0 = bus 1 / 0x4A MCU; device 3 = bus 2 / 0x4A MCU). The transaction sequence is the one used by
 * Luma3DS arm9/source/i2c.c (WebFetch 2026-12-14: 8 start attempts, ACK checks, error|stop on NACK).
 * DATA is 1 byte at +0, CNT is 1 byte at +1. UNVERIFIED on hardware (M2 not yet run on a real console). */
#ifndef TESSERA_HW_I2C_H
#define TESSERA_HW_I2C_H
#include <stdint.h>

#define I2C_BUS1_BASE 0x10161000u
#define I2C_BUS2_BASE 0x10144000u
#define I2C_BUS3_BASE 0x10148000u   /* HID/IR/EEPROM devices; not used by Tessera */

#define I2C_DATA(b) (*(volatile uint8_t *)((b) + 0u))
#define I2C_CNT(b)  (*(volatile uint8_t *)((b) + 1u))

#define I2C_CNT_STOP   (1u << 0)
#define I2C_CNT_START  (1u << 1)
#define I2C_CNT_ERROR  (1u << 2)   /* 3dbrew "pause"; written together with STOP after a NACK (as Luma does) */
#define I2C_CNT_ACK    (1u << 4)   /* read: 1 = device acked; when reading data, set = we ack the byte */
#define I2C_CNT_READ   (1u << 5)
#define I2C_CNT_IRQEN  (1u << 6)   /* never unmasked at the ARM9 IRQ controller: polled */
#define I2C_CNT_BUSY   (1u << 7)   /* "enable/start": set to go, hardware clears when done */

/* MCU device addresses (write address; read = |1). */
#define I2C_ADDR_MCU 0x4Au
#endif
