# Input and MCU services (M2)

ARM9 owns the hardware (I2C, SPI, HID_PAD); ARM11 asks over the PXI rings (`docs/pxi.md`). Constants in `include/pxi_proto.h`. Every ARM9 wait loop is bounded, so a missing device gives an error reply, never a hang.

| Service | Cmd | Request | Reply (args) |
|---|---|---|---|
| 1 HID | 0 BUTTONS | | 0: pressed mask (active high), 1: SOCINFO |
| 1 HID | 1 CODEC_INIT | | 0: 1 ok / 0 failed (11 SPI writes, see registers.md) |
| 1 HID | 2 CODEC_READ | | 0: status \| r26<<8 (status 0 ok, 1 not ready, 2 SPI error, 3 no new data); 1: touchX0 \| touchY0<<16 raw; 2: mean cpadX \| mean cpadY<<16 (12 bit) |
| 2 MCU | 0 INIT | | 0: bus found (1 or 2), 0 = no MCU |
| 2 MCU | 1 STATUS | | 0: failed-read mask (bit0 0x0B, bit1 0x0F, bit2 0x10); 1: pct \| flags<<8 \| events<<16 |
| 2 MCU | 2 LED | 0: r \| g<<8 \| b<<16 | 0: 1 ok |

ARM11 polls HID/codec every 16 ms and MCU every 200 ms (MCU events are consumed on read, so ARM11 accumulates counters). Parsing and the LED pattern builder live in `shared/parse.c` and are host-tested (`tests/parse_test.c`).

LED: the demo writes a solid-colour pattern (all 32 steps equal). Nothing is written at boot; the LED is only touched when you press A, B or X.
