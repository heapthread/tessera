#ifndef TESSERA_ARM9_SD_H
#define TESSERA_ARM9_SD_H
#include <stdint.h>
typedef struct {
    uint32_t stage, mode, sectors, flags, rca, name4, name5, last_status, last_err, clkctl, opt, datactl, d32irq, status_now, retries, reinits, combo, vfy;
} sd_info_t;
typedef struct { uint32_t step, rc, pass, status, errd, d32dctl, mode, clk, settle; } sd_modelog_t;   /* step: 0 passed, 1-4 failing test step, 0xFF not tried */
typedef struct { uint32_t valid, rc, status, errd, d32dctl, idle; } sd_faillog_t;   /* first failed sd_read after a successful init */
typedef struct { uint32_t where, blk, n, lba, clk_opt, cnt; } sd_faillog2_t;   /* where: 1 command, 2 waiting RX ready (blk = block), 3 waiting data end */
void sd_faillog2(sd_faillog2_t *o);
void sd_last(uint32_t *status, uint32_t *errd);   /* last command status/detail without touching registers */
void sd_faillog(sd_faillog_t *o);
void sd_dump(uint32_t combo, uint32_t part, uint32_t w[4]);   /* part 0: sector-0 bytes 0-15, 1: 446-461, 2: 496-511, as read in that combo */
void sd_modelog(uint32_t mode, sd_modelog_t *o);
extern uint32_t sd_retries, sd_reinits;
int  sd_init(void);                                  /* 0 ok, else negative code (stage in sd_info) */
int  sd_read(uint32_t lba, uint32_t n, void *dst);   /* READ-ONLY. dst 4-byte aligned. 0 ok */
void sd_info(sd_info_t *i);
#endif
