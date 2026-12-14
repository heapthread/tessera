/* Source: 3dbrew "HID Registers" (WebFetch 2026-12-14): HID_PAD at 0x10146000, 16 bit, bit set = NOT pressed. Bits 0..11 below.
 * CFG11_SOCINFO: 3dbrew "CONFIG11 Registers": 0x10140FFC, bit0 CTR, bit1 LGR1, bit2 LGR2 (bit1 or bit2 set = New 3DS). */
#ifndef TESSERA_HW_HID_H
#define TESSERA_HW_HID_H
#include <stdint.h>
#define HID_PAD     (*(volatile uint16_t *)0x10146000u)
#define CFG11_SOCINFO (*(volatile uint16_t *)0x10140FFCu)

#define KEY_A      (1u << 0)
#define KEY_B      (1u << 1)
#define KEY_SELECT (1u << 2)
#define KEY_START  (1u << 3)
#define KEY_RIGHT  (1u << 4)
#define KEY_LEFT   (1u << 5)
#define KEY_UP     (1u << 6)
#define KEY_DOWN   (1u << 7)
#define KEY_R      (1u << 8)
#define KEY_L      (1u << 9)
#define KEY_X      (1u << 10)
#define KEY_Y      (1u << 11)
#endif
