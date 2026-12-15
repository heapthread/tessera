#ifndef TESSERA_ARM9_SD_H
#define TESSERA_ARM9_SD_H
#include <stdint.h>
typedef struct {
    uint32_t stage, mode, sectors, flags, rca, name4, name5, last_status, last_err, clkctl, opt, datactl, d32irq, status_now;
} sd_info_t;
int  sd_init(void);                                  /* 0 ok, else negative code (stage in sd_info) */
int  sd_read(uint32_t lba, uint32_t n, void *dst);   /* READ-ONLY. dst 4-byte aligned. 0 ok */
void sd_info(sd_info_t *i);
#endif
