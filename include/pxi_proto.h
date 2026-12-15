/* PXI message protocol shared by ARM9 and ARM11. Layout documented in docs/pxi.md. */
#ifndef TESSERA_PXI_PROTO_H
#define TESSERA_PXI_PROTO_H
#include <stdint.h>

typedef struct {
    uint16_t service;
    uint16_t cmd;
    uint32_t tag;
    uint32_t len;        /* bytes of args[] that are meaningful */
    uint32_t args[4];
} pxi_msg_t;
_Static_assert(sizeof(pxi_msg_t) == 28, "pxi_msg_t layout");

#define PXI_SVC_SYS      0u
#define PXI_CMD_PING     0u
/* HID service (ARM9 reads HID_PAD, SOCINFO and the SPI TSC). Replies: args[0] = status (0 ok) unless noted. */
#define PXI_SVC_HID      1u
#define HID_CMD_BUTTONS    0u  /* reply: args[0] pressed mask (active high, bits 0..11), args[1] SOCINFO, args[2] raw HID_PAD */
#define HID_CMD_CODEC_INIT 1u  /* reply: args[0] 1 = ok, 0 = failed */
#define HID_CMD_CODEC_READ 2u  /* reply: args[0] = codec status | r26<<8; args[1] = touchX0 | touchY0<<16 (raw words);
                                  args[2] = mean cpadX | mean cpadY<<16 (12 bit); args[3] = 0 */
/* MCU service (ARM9 I2C; reads + notification LED write only). */
#define PXI_SVC_MCU      2u
#define MCU_CMD_PROBE      0u  /* request args[0] = bus 1/2; reply args[0] = ok | reg00<<8 | reg0B<<16 | reg0F<<24, args[1] = raw I2C_CNT */
#define MCU_CMD_STATUS     1u  /* request args[0] = bus; reply args[0] = failed-read mask (bit0 0x0B, bit1 0x0F, bit2 0x10); args[1] = pct | flags<<8 | events<<16 */
#define MCU_CMD_LED        2u  /* request args[0] = r | g<<8 | b<<16, args[1] = bus; reply args[0] = 1 ok */
/* SD service (ARM9 owns the SD/MMC controller; data goes through a buffer in AXIWRAM, ARM11 reads it after the reply). */
#define PXI_SVC_SD       3u
#define SD_CMD_INIT        0u  /* reply: args[0] = status(0 ok) | stage<<8 | mode<<16 | pnm5<<24; args[1] = sectors; args[2] = flags | rca<<16
                                  (flags: bit0 SDHC, bit1 v2 card, bit2 write-protected, bit3 4-bit bus); args[3] = CID bytes 3..6 (name chars 1-4) */
#define SD_CMD_READ        1u  /* request args[0] = lba, args[1] = count (<= SD_BUF_SECTORS); reply args[0] = status, args[1] = STATUS reg, args[2] = error detail */
#define SD_CMD_DIAG        2u  /* reply: args[0] = SD_STATUS, args[1] = retries | reinits<<8 | active combo<<16, args[2] = CLKCTL | OPT<<16, args[3] = DATACTL | D32IRQ<<16 */
#define SD_CMD_MODELOG     3u  /* request args[0] = combo 0..5 (data mode + clock); reply args[0] = step | rc<<8 | pass<<16 | mode<<24 | clkcode<<26 | settle<<31, args[1] = STATUS, args[2] = error detail, args[3] = D32IRQ | DATACTL<<16 */
#define SD_CMD_FAILLOG     4u  /* reply: args[0] = valid | rc<<8 | idle_ms<<16, args[1] = STATUS, args[2] = error detail, args[3] = D32IRQ | DATACTL<<16 (first failed read after init) */
#define SD_CMD_FAILLOG2    5u  /* reply: args[0] = lba, args[1] = where | blk<<8 | n<<16, args[2] = CLKCTL | OPT<<16, args[3] = BLKCOUNT | D32BLKCOUNT<<16 */
#define SD_CMD_DUMP        6u  /* request args[0] = combo, args[1] = part (0: bytes 0-15, 1: 446-461, 2: 496-511 of sector 0); reply args[0..3] = those 16 bytes */
#define SD_BUF_BASE      0x1FFE1000u
#define SD_BUF_SECTORS   32u
#define PXI_CMD_REPLY    0x8000u    /* reply cmd = request cmd | PXI_CMD_REPLY */
#define PXI_CMD_ERROR    0xFFFFu    /* args[0] = PXI_ERR_*, e.g. unknown service */
#define PXI_PONG_MAGIC   0x504F4E47u /* 'PONG' in args[3] of a ping reply */

/* Return codes (negative = error) */
#define PXI_OK            0
#define PXI_ERR_TIMEOUT  (-1)   /* remote did not answer in time: hung or absent */
#define PXI_ERR_FULL     (-2)   /* ring full */
#define PXI_ERR_REMOTE   (-3)   /* remote reported a fault via sync byte */
#define PXI_ERR_PROTO    (-4)   /* error reply / bad reply */
#define PXI_ERR_CORRUPT  (-5)   /* ring indices inconsistent */
#define PXI_ERR_EMPTY    (-6)

/* PXI_SYNC byte values (docs/pxi.md) */
#define PXI_ST_ARM11_READY 0xA1u   /* ARM11: rings initialised */
#define PXI_ST_ARM9_ATTACH 0xA9u   /* ARM9: attached to rings */
#define PXI_ST_ARM9_ALIVE  0xB0u   /* ARM9 entered arm9_main, PXI up */
#define PXI_ST_ARM9_IRQ_ON 0xB1u   /* ARM9 vectors installed, IRQs unmasked */
#define PXI_ST_FAULT_BASE  0xE0u   /* 0xE0|n: CPU took exception n */

/* Shared memory: AXIWRAM, reachable by both CPUs. Tessera's own choice, see docs/memory-map.md. */
#define PXI_SHARED_BASE  0x1FFE0000u
#define PXI_SHARED_MAGIC 0x49585054u  /* 'TPXI' */

/* doorbell words sent through the FIFO */
#define PXI_BELL_REQ 0x51455221u
#define PXI_BELL_REP 0x50455221u

#endif
