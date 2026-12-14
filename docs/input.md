# Input and MCU services (M2)

ARM9 owns the hardware (I2C, SPI, HID_PAD); ARM11 asks over the PXI rings (`docs/pxi.md`). Constants in `include/pxi_proto.h`. Every ARM9 wait loop is bounded, so a missing device gives an error reply, never a hang.

| Service | Cmd | Request | Reply (args) |
|---|---|---|---|
| 1 HID | 0 BUTTONS | | 0: pressed mask (active high), 1: SOCINFO, 2: raw HID_PAD |
| 1 HID | 1 CODEC_INIT | | 0: 1 ok / 0 failed (11 SPI writes, see registers.md) |
| 1 HID | 2 CODEC_READ | | 0: status \| r26<<8 (status 0 ok, 1 not ready, 2 SPI error, 3 no new data); 1: touchX0 \| touchY0<<16 raw; 2: mean cpadX \| mean cpadY<<16 (12 bit) |
| 2 MCU | 0 PROBE | 0: bus 1/2 | 0: ok mask \| reg00<<8 \| reg0B<<16 \| reg0F<<24; 1: raw I2C_CNT |
| 2 MCU | 1 STATUS | 0: bus 1/2 | 0: failed-read mask (bit0 0x0B, bit1 0x0F, bit2 0x10); 1: pct \| flags<<8 \| events<<16 |
| 2 MCU | 2 LED | 0: r \| g<<8 \| b<<16, 1: bus | 0: 1 ok |

ARM11 polls HID/codec every 16 ms and MCU every 200 ms (MCU events are consumed on read, so ARM11 accumulates counters). Parsing and the LED pattern builder live in `shared/parse.c` and are host-tested (`tests/parse_test.c`).

LED: the demo writes a solid-colour pattern (all 32 steps equal). Nothing is written at boot; the LED is only touched when you press A, B or X.

## Path selection (added after the first hardware photo)
First M2 run on hardware: ARM9 I2C bus 1 acked but read all zeros, the LED write failed, and the ARM9 SPI read of TSC reg 0x26 returned 0xFF. So the I2C/SPI drivers (`arm9/i2c.c`, `arm9/spi.c`) are now compiled into **both** images. At start the ARM11 read-only probes MCU regs 0x00/0x0B/0x0F on A9.bus1, A9.bus2, A11.bus1, A11.bus2 and uses the first with all three reads acked and battery 1..100%. For the codec it tries the ARM11 first, then the ARM9, and uses the first whose reg 0x26 is not 0xFF. Retried every 3 s while no path works. The bottom screen shows the probe results (ok mask, reg 0x00/0x0B/0x0F, raw I2C_CNT), codec status/r26 per CPU, raw HID_PAD as read by each CPU and SOCINFO. Only one CPU ever drives a given device after selection.
