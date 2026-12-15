/* ARM9 SD card driver (M3, READ-ONLY). Controller port 0 (SD) only; port 1 is NAND and is never selected.
 * Protocol: SD Physical Layer simplified spec (CMD0/8/55/ACMD41/2/3/9/7/ACMD6/16/17/18/12, R1/R2/R3/R6/R7 formats, CSD v1/v2).
 * Register facts: include/hw/sdmmc.h. The 3DS-specific parts that are not documented for sure (response-type encoding,
 * 32-bit FIFO enable values) are handled by trying alternatives in a fixed order during sd_init() and reporting which one worked:
 *   resp: 0 = "auto" response type, 1 = explicit R1/R2/R3 type codes; datamode: 0 = DATACTL 0x02 + 32-bit FIFO,
 *   1 = DATACTL 0x22 + 32-bit FIFO, 2 = 16-bit FIFO; bus: 4-bit first, then 1-bit. See docs/sd.md. */
#include <stdint.h>
#include "hw/sdmmc.h"
#include "pxi_proto.h"
#include "ring.h"
#include "sys.h"
#include "sd.h"

typedef struct { uint32_t where, blk, lba, n, status, errd, clk_opt, d32dctl, cnt; } snap_t;   /* registers at the moment a read failed */

static struct {
    uint8_t  resp_explicit, bus1, datamode, ready, combo;
    uint32_t clk, last_end, settle, vfy_mismatch;
    snap_t f_snap;
    uint32_t f_valid, f_rc, f_status, f_errd, f_d32dctl, f_idle;
    uint32_t ccs, v2, rca, sectors, wp_raw, cid[4];
    uint32_t last_status, last_err, resp[4];
    uint32_t stage;
} g;

static uint32_t now(void) { return sys_ms(); }
static void delay_ms(uint32_t ms) { uint32_t t = now(); while ((uint32_t)(now() - t) < ms + 1) { } }

enum { E_BUSY = -2, E_CMDERR = -3, E_CMDTMO = -4, E_R1 = -5, E_DATATMO = -6, E_DATAERR = -7 };

static void record_err(uint32_t st) { g.last_status = st; g.last_err = SD32(SD_ERRDETAIL); }

/* Send a command and wait for the response. extra = data/direction/multi flags and the 0x40 app-command flag. */
static int send(uint32_t idx, uint32_t arg, uint32_t rtype, uint32_t extra)
{
    uint32_t t0 = now(), st;
    while (SD32(SD_STATUS) & SDST_BUSY)
        if ((uint32_t)(now() - t0) > 500) { record_err(SD32(SD_STATUS)); return E_BUSY; }
    SD32(SD_STATUS) = ~(SDST_RESPEND | SDST_DATAEND | SDST_ERRMASK | SDST_ILLEGAL);
    SD32(SD_ARG) = arg;
    if (!g.resp_explicit && idx != 0) rtype = SDR_AUTO;
    SD16(SD_CMD) = (uint16_t)(idx | rtype | extra);
    t0 = now();
    for (;;) {
        st = SD32(SD_STATUS);
        if (st & (SDST_ERRMASK | SDST_ILLEGAL)) { record_err(st); return E_CMDERR; }
        if (st & SDST_RESPEND) break;
        if ((uint32_t)(now() - t0) > 300) { record_err(st); return E_CMDTMO; }
    }
    for (int i = 0; i < 4; i++) g.resp[i] = SD32(SD_RESP + 4u * (uint32_t)i);
    SD32(SD_STATUS) = ~SDST_RESPEND;
    g.last_status = st;
    return 0;
}

#define R1_ERR 0xFDF80000u
static int send_r1(uint32_t idx, uint32_t arg, uint32_t rtype, uint32_t extra)
{
    int rc = send(idx, arg, rtype, extra);
    if (rc) return rc;
    return (g.resp[0] & R1_ERR) ? E_R1 : 0;
}
static int send_app(uint32_t idx, uint32_t arg, uint32_t rtype)
{
    int rc = send_r1(55, g.rca << 16, SDR_R1, 0);
    if (rc) return rc;
    return send(idx, arg, rtype, 0x40);
}

static void clock_set(uint32_t code)
{
    SD16(SD_CLKCTL) = 0;
    SD16(SD_CLKCTL) = (uint16_t)code;
    SD16(SD_CLKCTL) = (uint16_t)(code | 0x100u);
}

static void ctrl_reset(void)
{
    SD16(SD_RESET) = 0; delay_ms(2); SD16(SD_RESET) = 1; delay_ms(2);
    SD32(SD_IRMASK) = 0;
    SD16(SD_PORTSEL) = 0;                  /* SD card slot. Never 1 (NAND). */
    SD16(SD_OPT) = 0xC0EE;                 /* 1-bit bus, reset-value timeouts */
    SD16(SD_BLKLEN) = 512;
    SD16(SD_STOP) = 0;
}

static void csd_capacity(void)
{
    const uint32_t *r = g.resp;            /* R2: controller returns CSD bits 127:8 in RESP0..3 (CRC byte stripped) */
    uint32_t ver = (r[3] >> 22) & 3u;
    if (ver == 1) {
        uint32_t c_size = (r[1] >> 8) & 0x3FFFFFu;
        g.sectors = (c_size + 1) << 10;
    } else {
        uint32_t bl = (r[2] >> 8) & 0xFu;
        uint32_t c_size = ((r[2] & 3u) << 10) | (r[1] >> 22);
        uint32_t mult = (r[1] >> 7) & 7u;
        uint32_t blocks = (c_size + 1) << (mult + 2);
        g.sectors = bl >= 9 ? blocks << (bl - 9) : blocks >> (9 - bl);
    }
}

static int init_card(void)
{
    int rc;
    g.ready = 0; g.ccs = g.v2 = g.rca = g.sectors = 0;
    uint32_t t0 = now();
    int had = (SD32(SD_STATUS) & SDST_INSERTED) != 0;
    ctrl_reset();
    for (;;) {                              /* 3dbrew: insertion bit can take ~250 ms to assert after enabling */
        if (SD32(SD_STATUS) & SDST_INSERTED) break;
        if ((uint32_t)(now() - t0) > 600) { if (!had) { g.stage = 1; return -1; } break; }
    }
    g.wp_raw = (SD32(SD_STATUS) & SDST_NOWP) ? 1 : 0;
    clock_set(0x40);                        /* HCLK/256 = 262 kHz for identification */
    delay_ms(5);
    g.stage = 2; send(0, 0, SDR_NONE, 0);
    delay_ms(2);
    g.stage = 3;
    rc = send(8, 0x1AA, SDR_R1, 0);
    if (rc == 0 && (g.resp[0] & 0xFFFu) == 0x1AAu) g.v2 = 1;
    else if (rc == 0) { g.stage = 3; return -1; }
    g.stage = 4;
    t0 = now();
    for (;;) {
        rc = send_app(41, 0x00FF8000u | (g.v2 ? 0x40000000u : 0), SDR_R3);
        if (rc == 0 && (g.resp[0] & 0x80000000u)) { g.ccs = (g.resp[0] >> 30) & 1u; break; }
        if ((uint32_t)(now() - t0) > 1500) return rc ? rc : -1;
        delay_ms(5);
    }
    g.stage = 5; rc = send(2, 0, SDR_R2, 0); if (rc) return rc;
    for (int i = 0; i < 4; i++) g.cid[i] = g.resp[i];
    g.stage = 6; rc = send(3, 0, SDR_R1, 0); if (rc) return rc;
    g.rca = g.resp[0] >> 16;
    g.stage = 7; rc = send(9, g.rca << 16, SDR_R2, 0); if (rc) return rc;
    csd_capacity();
    g.stage = 8; rc = send_r1(7, g.rca << 16, SDR_R1B, 0); if (rc) return rc;
    if (!g.bus1) {
        g.stage = 9; rc = send_app(6, 2, SDR_R1); if (rc) return rc;
        SD16(SD_OPT) = 0x40EE;              /* bit15 = 0: 4-bit bus */
    }
    if (!g.ccs) { g.stage = 10; rc = send_r1(16, 512, SDR_R1, 0); if (rc) return rc; }
    clock_set(0x01);                        /* HCLK/4 = 16.8 MHz, inside the 25 MHz default-speed limit */
    delay_ms(1);
    return 0;
}

/* flag = SDST_RXRDY: in the 32-bit FIFO modes the block-ready event may be reported only in SD_D32IRQ bit 8 (DSiBrew), so accept either. */
static int wait_flag(uint32_t flag, uint32_t tmo, int err_code)
{
    uint32_t t0 = now(), st;
    for (;;) {
        st = SD32(SD_STATUS);
        if (st & (SDST_ERRMASK | SDST_ILLEGAL)) { record_err(st); return E_DATAERR; }
        if (st & flag) return 0;
        if (flag == SDST_RXRDY && g.datamode < 2 && (SD16(SD_D32IRQ) & 0x100u)) return 0;
        if ((uint32_t)(now() - t0) > tmo) { record_err(st); return err_code; }
    }
}

static snap_t snap;

static void snapshot(uint32_t where, uint32_t blk, uint32_t lba, uint32_t n)
{
    snap.where = where; snap.blk = blk; snap.lba = lba; snap.n = n;
    snap.status = SD32(SD_STATUS); snap.errd = SD32(SD_ERRDETAIL);
    snap.clk_opt = SD16(SD_CLKCTL) | ((uint32_t)SD16(SD_OPT) << 16);
    snap.d32dctl = SD16(SD_D32IRQ) | ((uint32_t)SD16(SD_DATACTL) << 16);
    snap.cnt = SD16(SD_BLKCOUNT) | ((uint32_t)SD16(SD_D32BLKCNT) << 16);
}

#define SD_VERIFY_WORDS (32 * 128)

static int read_once(uint32_t lba, uint32_t n, void *dst)
{
    uint32_t *w = (uint32_t *)dst;
    SD16(SD_PORTSEL) = 0;
    {   uint32_t t0 = now();                                   /* previous transfer must be completely finished */
        while ((SD32(SD_STATUS) & SDST_BUSY) && (uint32_t)(now() - t0) < 200) { }
    }
    SD32(SD_STATUS) = ~(SDST_RESPEND | SDST_DATAEND | SDST_RXRDY | SDST_TXRQ | SDST_ERRMASK | SDST_ILLEGAL);
    SD16(SD_D32IRQ) = 0x0400;                                   /* flush the 32-bit FIFO in every mode */
    SD16(SD_BLKLEN) = 512;
    SD16(SD_BLKCOUNT) = (uint16_t)n;
    if (g.datamode < 2) {
        SD16(SD_DATACTL) = g.datamode == 0 ? 0x02 : 0x22;
        SD16(SD_D32IRQ) = 0x0402;           /* 32-bit mode + flush; the RX/TX IRQ enables (bits 11, 12) stay OFF, as other homebrew does: */
        SD16(SD_D32IRQ) = 0x0002;           /* the RX-ready flag (bit 8) is polled without them */
        SD16(SD_D32BLKLEN) = 512;
        SD16(SD_D32BLKCNT) = (uint16_t)n;
    } else {
        SD16(SD_DATACTL) = 0;
        SD16(SD_D32IRQ) = 0;
    }
    SD16(SD_STOP) = n > 1 ? 0x100 : 0;
    uint32_t arg = g.ccs ? lba : lba << 9;
    int rc = send_r1(n > 1 ? 18 : 17, arg, SDR_R1, 0x800u | 0x1000u | (n > 1 ? 0x2000u : 0));
    if (rc) { snapshot(1, 0, lba, n); goto fail; }
    for (uint32_t b = 0; b < n; b++) {
        rc = wait_flag(SDST_RXRDY, 500, E_DATATMO);
        if (rc) { snapshot(2, b, lba, n); goto fail; }
        if (g.settle) for (volatile uint32_t k = 0; k < 20000; k++) { }
        if (g.datamode < 2) {
            for (uint32_t i = 0; i < 128; i++) *w++ = SD32(SD_FIFO32);
        } else {
            for (uint32_t i = 0; i < 128; i++) {
                uint32_t lo = SD16(SD_FIFO16), hi = SD16(SD_FIFO16);
                *w++ = lo | (hi << 16);
            }
        }
        SD32(SD_STATUS) = ~SDST_RXRDY;
    }
    rc = wait_flag(SDST_DATAEND, 500, E_DATATMO);
    if (rc) { snapshot(3, n, lba, n); goto fail; }
    SD32(SD_STATUS) = ~SDST_DATAEND;
    ring_hook_clean(dst, n << 9);
    g.last_end = now();
    return 0;
fail:
    { uint32_t ks = g.last_status, ke = g.last_err; send(12, 0, SDR_R1B, 0); g.last_status = ks; g.last_err = ke; }
    g.last_end = now();
    return rc;
}

static struct { uint8_t step, rc, pass; uint32_t status, errd, d32dctl; uint8_t cap[3][16]; } mlog[6];   /* cap: sector 0 bytes 0-15, 446-461, 496-511 as read */
static uint32_t final_pass;

uint32_t sd_retries, sd_reinits;

/* Every sector is read until two consecutive reads agree (guards against random corruption on the data path). */
static int read_verified(uint32_t lba, uint32_t n, void *dst)
{
    static uint32_t chk[SD_VERIFY_WORDS];
    int rc = read_once(lba, n, dst);
    if (rc) return rc;
    for (uint32_t attempt = 0; attempt < 4; attempt++) {
        rc = read_once(lba, n, chk);
        if (rc) return rc;
        uint32_t *d = (uint32_t *)dst, bad = 0;
        for (uint32_t i = 0; i < n * 128; i++) if (d[i] != chk[i]) { bad = 1; break; }
        if (!bad) return 0;
        g.vfy_mismatch++;
        for (uint32_t i = 0; i < n * 128; i++) d[i] = chk[i];     /* keep the newest read as the candidate */
    }
    return -30;                                                  /* never got two equal reads */
}

static void clock_apply(void) { clock_set(g.clk); delay_ms(1); }

int sd_read(uint32_t lba, uint32_t n, void *dst)
{
    if (!g.ready || !n || n > 0xFFFFu) return -1;
    uint32_t idle = now() - g.last_end;
    if (idle > 30) {                                            /* after an idle gap, first poke the card with SEND_STATUS (CMD13) */
        int wrc = send_r1(13, g.rca << 16, SDR_R1, 0);
        if (wrc && !g.f_valid) {                                /* valid = 2: the wake-up command itself failed */
            g.f_valid = 2; g.f_rc = (uint32_t)wrc & 0xFFu; g.f_status = g.last_status; g.f_errd = g.last_err;
            g.f_d32dctl = SD16(SD_D32IRQ) | ((uint32_t)SD16(SD_DATACTL) << 16); g.f_idle = idle > 0xFFFFu ? 0xFFFFu : idle;
        }
    }
    int rc = read_verified(lba, n, dst);
    if (rc && !g.f_valid) {                                     /* keep the very first failure for the on-screen diagnostics */
        g.f_snap = snap; g.f_valid = 1; g.f_rc = (uint32_t)rc & 0xFFu; g.f_status = g.last_status; g.f_errd = g.last_err;
        g.f_d32dctl = SD16(SD_D32IRQ) | ((uint32_t)SD16(SD_DATACTL) << 16); g.f_idle = idle > 0xFFFFu ? 0xFFFFu : idle;
    }
    if (rc) {                                                   /* 1st recovery: stop command + pause, retry */
        sd_retries++;
        delay_ms(5);
        rc = read_verified(lba, n, dst);
    }
    if (rc) {                                                   /* 2nd recovery: reset controller, re-identify the card, retry */
        sd_reinits++;
        if (init_card() == 0) { g.ready = 1; clock_apply(); rc = read_verified(lba, n, dst); }
    }
    return rc;
}

static int same(const uint32_t *x, const uint32_t *y, uint32_t n) { for (uint32_t i = 0; i < n; i++) if (x[i] != y[i]) return 0; return 1; }

/* Candidate configurations, tried in this order: {data mode, clock code}. Data mode 1 = DATACTL 0x22 + 32-bit FIFO (value used by other
 * homebrew), 0 = DATACTL 0x02 + 32-bit FIFO, 2 = 16-bit FIFO. Clock 0x01 = HCLK/4, 0x02 = /8, 0x04 = /16. */
#define NCOMBO 6
static const uint8_t combo_mode[NCOMBO]   = { 2, 2, 2, 1, 0, 1 };
static const uint8_t combo_clk[NCOMBO]    = { 0x02, 0x02, 0x04, 0x02, 0x02, 0x01 };
static const uint8_t combo_settle[NCOMBO] = { 0, 1, 1, 1, 1, 1 };   /* 1 = pause after the RX-ready flag so the FIFO is surely full before it is read */

static uint32_t rd32le(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

/* Plausibility of sector 0: it must carry 55AA and be either a boot sector (jump byte; FAT32 or exFAT) or an MBR whose entries
 * have a 00/80 boot flag and lie inside the card. A read path that returns subtly corrupted data fails this even when repeated reads agree. */
static int sector0_sane(const uint8_t *b)
{
    if (b[510] != 0x55 || b[511] != 0xAA) return 0;
    if (b[0] == 0xEB || b[0] == 0xE9) return 1;
    for (uint32_t i = 0; i < 4; i++) {
        const uint8_t *pe = b + 446 + 16 * i;
        if (pe[0] != 0x00 && pe[0] != 0x80) return 0;
        if (pe[4]) {
            uint32_t start = rd32le(pe + 8), len = rd32le(pe + 12);
            if (!len || len > g.sectors || start > g.sectors - len) return 0;
        }
    }
    return 1;
}

/* Acceptance test: 16 rounds over LBAs spread across the card, each with idle gaps of different length. Every round reads sector L, sector
 * L+1 and the 4-sector run starting at L and requires the run to equal the two single reads. step = failing round + 1 (0 = passed). */
static int combo_test(uint32_t c, uint32_t pass)
{
    static uint32_t a[128], b[128], big[4 * 128];
    uint32_t lbas[7] = { 0, 2048, 2049, 4096, 100000, 5000000, g.sectors > 64 ? g.sectors - 16 : 0 };
    int step = 0, rc = 0;
    g.f_valid = 0; g.combo = (uint8_t)c; g.datamode = combo_mode[c]; g.clk = combo_clk[c]; g.settle = combo_settle[c]; g.ready = 1; sd_retries = 0;
    clock_apply();
    uint32_t li = 0;
    for (uint32_t it = 0; it < 16 && !step; it++) {
        uint32_t l = lbas[li];
        li = li == 6 ? 0 : li + 1;
        if (l + 8 > g.sectors) l = 0;
        if ((rc = read_once(l, 1, a)) || (rc = read_once(l + 1, 1, b)) || (rc = read_once(l, 4, big))) { step = (int)it + 1; break; }
        if (it == 0) {
            const uint8_t *by = (const uint8_t *)a;
            for (uint32_t i = 0; i < 16; i++) { mlog[c].cap[0][i] = by[i]; mlog[c].cap[1][i] = by[446 + i]; mlog[c].cap[2][i] = by[496 + i]; }
            if (!sector0_sane(by)) { step = 1; rc = -22; break; }
        }
        if (!same(big, a, 128) || !same(big + 128, b, 128)) { step = (int)it + 1; rc = -20; break; }
        if ((rc = read_once(l, 1, b)) ) { step = (int)it + 1; break; }
        if (!same(b, a, 128)) { step = (int)it + 1; rc = -21; break; }
        delay_ms(it == 7 ? 300 : it == 11 ? 700 : (it & 3) == 0 ? 40 : (it & 7));   /* includes long idle gaps: the first mount read comes after one */
    }
    mlog[c].step = (uint8_t)step; mlog[c].rc = (uint8_t)rc; mlog[c].pass = (uint8_t)pass;
    mlog[c].status = SD32(SD_STATUS); mlog[c].errd = g.last_err;
    mlog[c].d32dctl = SD16(SD_D32IRQ) | ((uint32_t)SD16(SD_DATACTL) << 16);
    return step;
}


int sd_init(void)
{
    int rc = -1;
    g.stage = 0;
    for (uint32_t pass = 0; pass < 4; pass++) {         /* resp: auto first then explicit; bus: 4-bit first then 1-bit */
        g.resp_explicit = (uint8_t)(pass >> 1);
        g.bus1 = (uint8_t)(pass & 1);
        final_pass = pass;
        for (uint32_t m = 0; m < NCOMBO; m++) { mlog[m].step = 0xFF; mlog[m].pass = (uint8_t)pass; }
        rc = init_card();
        if (rc) continue;
        for (uint32_t m = 0; m < NCOMBO; m++) {
            if (combo_test(m, pass) == 0) { g.stage = 0; return 0; }
            g.ready = 0;
            if (init_card()) break;                       /* wedged controller: start from a clean card state for the next combination */
        }
        g.ready = 0;
        rc = -9;
    }
    return rc;
}

void sd_faillog2(sd_faillog2_t *o)
{
    o->where = g.f_snap.where; o->blk = g.f_snap.blk; o->n = g.f_snap.n; o->lba = g.f_snap.lba; o->clk_opt = g.f_snap.clk_opt; o->cnt = g.f_snap.cnt;
}

void sd_faillog(sd_faillog_t *o)
{
    o->valid = g.f_valid; o->rc = g.f_rc; o->status = g.f_valid ? g.f_snap.status : 0; o->errd = g.f_valid ? g.f_snap.errd : 0; o->d32dctl = g.f_valid ? g.f_snap.d32dctl : 0; o->idle = g.f_idle;
}

void sd_dump(uint32_t c, uint32_t part, uint32_t w[4])
{
    if (c >= NCOMBO) c = NCOMBO - 1;
    if (part > 2) part = 2;
    for (uint32_t i = 0; i < 4; i++) w[i] = rd32le(&mlog[c].cap[part][4 * i]);
}

void sd_modelog(uint32_t m, sd_modelog_t *o)
{
    if (m >= NCOMBO) m = NCOMBO - 1;
    o->mode = combo_mode[m]; o->clk = combo_clk[m]; o->settle = combo_settle[m];
    o->step = mlog[m].step; o->rc = mlog[m].rc; o->pass = mlog[m].pass;
    o->status = mlog[m].status; o->errd = mlog[m].errd; o->d32dctl = mlog[m].d32dctl;
}

void sd_last(uint32_t *status, uint32_t *errd) { *status = g.last_status; *errd = g.last_err; }

void sd_info(sd_info_t *i)
{
    i->stage = g.stage;
    i->mode = (uint32_t)g.datamode | ((uint32_t)g.resp_explicit << 4) | ((uint32_t)g.bus1 << 5);
    i->sectors = g.sectors;
    i->flags = (g.ccs ? 1u : 0) | (g.v2 ? 2u : 0) | (g.wp_raw ? 4u : 0) | (g.bus1 ? 0 : 8u);
    i->rca = g.rca;
    i->name4 = g.cid[2];
    i->name5 = g.cid[1] >> 24;
    i->last_status = g.last_status; i->last_err = g.last_err;
    i->clkctl = SD16(SD_CLKCTL); i->opt = SD16(SD_OPT); i->datactl = SD16(SD_DATACTL); i->d32irq = SD16(SD_D32IRQ);
    i->status_now = SD32(SD_STATUS);
    i->retries = sd_retries; i->reinits = sd_reinits; i->combo = g.combo; i->vfy = g.vfy_mismatch;
}
