#ifndef TESSERA_ARM9_SD_H
#define TESSERA_ARM9_SD_H
#include <stdint.h>
typedef struct {
    uint32_t stage, mode, sectors, flags, rca, name4, name5, last_status, last_err, clkctl, opt, datactl, d32irq, status_now, retries, reinits, combo;
} sd_info_t;
typedef struct { uint32_t step, rc, pass, status, errd, d32dctl, mode, clk; } sd_modelog_t;   /* step: 0 passed, 1-4 failing test step, 0xFF not tried */
typedef struct { uint32_t valid, rc, status, errd, d32dctl, idle; } sd_faillog_t;   /* first failed sd_read after a successful init */
void sd_faillog(sd_faillog_t *o);
void sd_modelog(uint32_t mode, sd_modelog_t *o);
extern uint32_t sd_retries, sd_reinits;
int  sd_init(void);                                  /* 0 ok, else negative code (stage in sd_info) */
int  sd_read(uint32_t lba, uint32_t n, void *dst);   /* READ-ONLY. dst 4-byte aligned. 0 ok */
void sd_info(sd_info_t *i);
#endif
