/* MCU registers (read-only use + the documented notification LED write).
 * Source: 3dbrew "I2C Registers" device 3 table (WebFetch 2026-12-14); LED format from 3dbrew "MCURTC:SetInfoLEDPattern".
 * Tessera policy: reads of 0x0B, 0x0F, 0x10 (and 0x00 version, used as presence probe) plus write of 0x2D. Nothing else. */
#ifndef TESSERA_HW_MCU_H
#define TESSERA_HW_MCU_H

#define MCU_REG_VERSION_HI 0x00u  /* ro, probe only */
#define MCU_REG_BATTERY_PCT 0x0Bu /* ro, battery percentage (3dbrew). Exact range (0..100) assumed */
#define MCU_REG_FLAGS      0x0Fu  /* ro: bit1 shell state, bit3 adapter, bit4 battery charge state (3dbrew; polarity NOT documented) */
#define MCU_REG_EVENTS     0x10u  /* ro "special HID status": reading returns changes since last read and consumes them */
#define MCU_REG_LED_PATTERN 0x2Du /* wo, 100 bytes (partial writes allowed) */

#define MCU_FLAG_SHELL   (1u << 1)
#define MCU_FLAG_ADAPTER (1u << 3)
#define MCU_FLAG_CHARGE  (1u << 4)

#define MCU_EV_POWER_PRESS (1u << 0)
#define MCU_EV_POWER_LONG  (1u << 1)
#define MCU_EV_HOME_PRESS  (1u << 2)
#define MCU_EV_HOME_REL    (1u << 3)
#define MCU_EV_WIFI_SW     (1u << 4)  /* "wifi slider enabled" */
#define MCU_EV_SHELL_CLOSE (1u << 5)
#define MCU_EV_SHELL_OPEN  (1u << 6)

/* Never written by Tessera (listed so nobody adds them casually): 0x20 power control, 0x22 LCD/backlight, 0x24 watchdog, 0x3F periph power. */
#endif
