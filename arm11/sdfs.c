#include <stdint.h>
#include "sdfs.h"
#include "pxi.h"
#include "pxi_proto.h"
#include "parse.h"
#include "../ui/text.h"

extern volatile uint32_t arm11_ms;

static fat_t fs;
static int mounted, init_done, last_rc;
static volatile int reading;
static volatile uint32_t last_end;
static char err[48];

static void cat(char *d, uint32_t cap, const char *s) { uint32_t n = 0; while (d[n]) n++; while (*s && n + 1 < cap) d[n++] = *s++; d[n] = 0; }
static void cath(char *d, uint32_t cap, uint32_t v, uint32_t digits) { char b[12]; fmt_hex32(b, v); cat(d, cap, b + 8 - digits); }

/* words from the shared SD buffer (uncached, strongly ordered), byte-safe for unaligned destinations */
static void copy_words(void *dst, const volatile uint32_t *src, uint32_t nwords)
{
    if (((uintptr_t)dst & 3u) == 0) { uint32_t *d = dst; for (uint32_t i = 0; i < nwords; i++) d[i] = src[i]; }
    else { uint8_t *d = dst; for (uint32_t i = 0; i < nwords; i++) { uint32_t v = src[i]; d[4*i] = (uint8_t)v; d[4*i+1] = (uint8_t)(v >> 8); d[4*i+2] = (uint8_t)(v >> 16); d[4*i+3] = (uint8_t)(v >> 24); } }
}

static int rd(void *ctx, uint32_t lba, uint32_t n, void *dst)
{
    (void)ctx;
    uint8_t *d = dst;
    reading = 1;
    while (n) {
        uint32_t c = n > SD_BUF_SECTORS ? SD_BUF_SECTORS : n;
        uint32_t a[4] = { lba, c, 0, 0 };
        pxi_msg_t rep;
        int rc = pxi11_call(PXI_SVC_SD, SD_CMD_READ, a, &rep, 12000);
        if (rc != PXI_OK || rep.args[0] != 0) { last_rc = rc != PXI_OK ? rc : (int)rep.args[0]; reading = 0; last_end = arm11_ms; return 1; }
        copy_words(d, (const volatile uint32_t *)SD_BUF_BASE, c << 7);
        lba += c; n -= c; d += c << 9;
    }
    reading = 0; last_end = arm11_ms;
    return 0;
}

int sdfs_mount(void)
{
    if (mounted) return 0;
    err[0] = 0;
    if (!init_done) {
        pxi_msg_t rep; uint32_t a[4] = { 0, 0, 0, 0 };
        reading = 1;
        int rc = pxi11_call(PXI_SVC_SD, SD_CMD_INIT, a, &rep, 40000);
        reading = 0; last_end = arm11_ms;
        if (rc != PXI_OK) { cat(err, sizeof err, "SD service did not answer (PXI "); cath(err, sizeof err, (uint32_t)rc, 2); cat(err, sizeof err, ")"); return -1; }
        if ((rep.args[0] & 0xFFu) != 0) { cat(err, sizeof err, "No SD card (init rc "); cath(err, sizeof err, rep.args[0] & 0xFFu, 2); cat(err, sizeof err, ")"); return -2; }
        init_done = 1;
    }
    int rc = fat_mount(&fs, rd, 0);
    if (rc != FAT_OK) {
        cat(err, sizeof err, rc == FAT_E_NOPART ? "No FAT32 or exFAT partition" : rc == FAT_E_NOTFAT32 ? "Card is not FAT32 or exFAT" : rc == FAT_E_IO ? "SD read error" : "Unreadable file system");
        return rc;
    }
    mounted = 1;
    return 0;
}

fat_t *sdfs_fat(void) { return &fs; }
const char *sdfs_error(void) { return err; }
int sdfs_busy(void) { return reading || (uint32_t)(arm11_ms - last_end) < 150u; }
