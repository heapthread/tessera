/* ARM11 SD browser (M3). The ARM9 owns the SD controller (PXI service 3); this side runs the read-only FAT32 reader
 * (shared/fat.c) on top of "read N sectors" calls and shows everything on screen so a photograph is enough to diagnose.
 * Top screen: browser. Bottom screen: diagnostics. Top-right "SD" box is the activity indicator (red while the card is read).
 * No SD writes exist in this build; when they are added they must be wrapped by the notification LED (MCU 0x2D) as well. */
#include <stdint.h>
#include "fb.h"
#include "fat.h"
#include "hw/hid.h"
#include "pxi.h"
#include "parse.h"
#include "../ui/text.h"
#include "sdui.h"

extern volatile uint32_t arm11_ms;

#define BG 0x101030
#define BOT_BG 0x202020
#define MAXE 128

static const fb_t *top, *bot;

static struct {
    uint32_t calls, sectors, errors, last_rc, last_status, last_err;
    uint32_t init_rc, stage, mode, sectors_total, flags, rca, name4, name5;
    int init_ok;
    int mount_rc; int mounted;
} st;

static fat_t fs;
static uint8_t s0[512] __attribute__((aligned(4)));   /* sector 0 as read, kept for the mount-failure dump */
static int s0_ok;
static fat_ent_t ents[MAXE];
static uint32_t nents, total_ents;
static char path[200];
static fat_ent_t dir_stack[16];
static uint32_t depth;
static int list_rc;

/* ---- tiny helpers (no division on ARM11) ---- */
static void cat(char *d, uint32_t cap, const char *s) { uint32_t n = 0; while (d[n]) n++; while (*s && n + 1 < cap) d[n++] = *s++; d[n] = 0; }
static void catu(char *d, uint32_t cap, uint32_t v) { char b[12]; fmt_u32(b, v); cat(d, cap, b); }
static void cath(char *d, uint32_t cap, uint32_t v, uint32_t digits) { char b[12]; fmt_hex32(b, v); cat(d, cap, b + 8 - digits); }

static uint32_t udiv(uint32_t n, uint32_t d)
{
    uint32_t q = 0, r = 0;
    if (!d) return 0;
    for (int i = 31; i >= 0; i--) { r = (r << 1) | ((n >> i) & 1u); if (r >= d) { r -= d; q |= 1u << i; } }
    return q;
}

static void tline(uint32_t y, uint32_t scale, const char *s, uint32_t color)
{
    fb_rect(top, 8, y, 384, 7 * scale + 2, BG);
    text_draw(top, 8, y, scale, color, s);
}
static void bline(uint32_t y, const char *s, uint32_t color)
{
    fb_rect(bot, 8, y, 304, 10, BOT_BG);
    text_draw(bot, 8, y, 1, color, s);
}

static void indicator(int on)
{
    fb_rect(top, 368, 4, 28, 20, on ? 0xE02020 : 0x303050);
    text_draw(top, 374, 10, 1, on ? 0xFFFFFF : 0x808080, "SD");
}

static const char *size_str(char *b, uint32_t sz)
{
    b[0] = 0;
    if (sz < 10000) { catu(b, 16, sz); cat(b, 16, "B"); }
    else if (sz < (10u << 20)) { catu(b, 16, sz >> 10); cat(b, 16, "K"); }
    else { catu(b, 16, sz >> 20); cat(b, 16, "M"); }
    return b;
}

/* ---- SD sector access over PXI ---- */
static void copy_words(void *dst, const volatile uint32_t *src, uint32_t nwords)
{
    if (((uintptr_t)dst & 3u) == 0) { uint32_t *d = dst; for (uint32_t i = 0; i < nwords; i++) d[i] = src[i]; }
    else { uint8_t *d = dst; for (uint32_t i = 0; i < nwords; i++) { uint32_t v = src[i]; d[4*i] = (uint8_t)v; d[4*i+1] = (uint8_t)(v >> 8); d[4*i+2] = (uint8_t)(v >> 16); d[4*i+3] = (uint8_t)(v >> 24); } }
}

static int sd_rd(void *ctx, uint32_t lba, uint32_t n, void *dst)
{
    (void)ctx;
    uint8_t *d = dst;
    indicator(1);
    while (n) {
        uint32_t c = n > SD_BUF_SECTORS ? SD_BUF_SECTORS : n;
        uint32_t a[4] = { lba, c, 0, 0 };
        pxi_msg_t rep;
        int rc = pxi11_call(PXI_SVC_SD, SD_CMD_READ, a, &rep, 12000);
        st.calls++;
        if (rc != PXI_OK || rep.args[0] != 0) {
            st.errors++; st.last_rc = (rc != PXI_OK) ? (uint32_t)rc : rep.args[0];
            if (rc == PXI_OK) { st.last_status = rep.args[1]; st.last_err = rep.args[2]; }
            indicator(0);
            return 1;
        }
        copy_words(d, (const volatile uint32_t *)SD_BUF_BASE, c << 7);
        st.sectors += c; lba += c; n -= c; d += c << 9;
    }
    indicator(0);
    return 0;
}

static void draw_diag(void)
{
    char t[48];
    bline(8, "SD DIAG (photograph this screen)", 0xFFFFFF);
    t[0] = 0; cat(t, sizeof t, "INIT: "); cat(t, sizeof t, st.init_ok ? "OK" : "FAILED"); cat(t, sizeof t, " rc "); cath(t, sizeof t, st.init_rc, 2);
    cat(t, sizeof t, " stage "); catu(t, sizeof t, st.stage); cat(t, sizeof t, " mode "); cath(t, sizeof t, st.mode, 2);
    bline(20, t, st.init_ok ? 0x80FF80 : 0xFF6060);
    t[0] = 0; cat(t, sizeof t, "CARD: ");
    for (int i = 3; i >= 0; i--) { char c[2] = { (char)(st.name4 >> (8 * i)), 0 }; if (c[0] < 0x20 || c[0] > 0x7E) c[0] = '?'; cat(t, sizeof t, c); }
    { char c[2] = { (char)st.name5, 0 }; if (c[0] < 0x20 || c[0] > 0x7E) c[0] = '?'; cat(t, sizeof t, c); }
    cat(t, sizeof t, (st.flags & 1) ? " SDHC" : " SDSC"); cat(t, sizeof t, (st.flags & 2) ? " V2" : " V1");
    cat(t, sizeof t, (st.flags & 8) ? " 4BIT" : " 1BIT");
    bline(32, t, 0xC0FFC0);
    t[0] = 0; cat(t, sizeof t, "SIZE: "); catu(t, sizeof t, st.sectors_total); cat(t, sizeof t, " SECT = "); catu(t, sizeof t, st.sectors_total >> 11); cat(t, sizeof t, " MB");
    bline(44, t, 0xC0FFC0);
    t[0] = 0; cat(t, sizeof t, "RCA "); cath(t, sizeof t, st.rca, 4); cat(t, sizeof t, "  WP BIT7 "); cat(t, sizeof t, (st.flags & 4) ? "1" : "0");
    bline(56, t, 0xC0FFC0);
    t[0] = 0; cat(t, sizeof t, "MOUNT: ");
    if (!st.init_ok) cat(t, sizeof t, "NO CARD INIT");
    else if (st.mount_rc == FAT_OK) { cat(t, sizeof t, fs.exfat ? "EXFAT OK  PTYPE " : "FAT32 OK  PTYPE "); cath(t, sizeof t, fs.ptype, 2); }
    else { cat(t, sizeof t, "FAILED "); cat(t, sizeof t, st.mount_rc == FAT_E_NOSIG ? "NO 55AA" : st.mount_rc == FAT_E_NOPART ? "NO FAT32/EXFAT PART" : st.mount_rc == FAT_E_NOTFAT32 ? "NOT FAT32/EXFAT" : st.mount_rc == FAT_E_IO ? "IO" : "BPB"); cat(t, sizeof t, " PT "); cath(t, sizeof t, fs.ptype, 2); }
    bline(68, t, st.mounted ? 0x80FF80 : 0xFF6060);
    if (st.mounted) {
        t[0] = 0; cat(t, sizeof t, "PART LBA "); catu(t, sizeof t, fs.part_lba); cat(t, sizeof t, " SECT "); catu(t, sizeof t, fs.total_sectors);
        bline(80, t, 0xC0FFC0);
        t[0] = 0; cat(t, sizeof t, "CLUSTERS "); catu(t, sizeof t, fs.clusters); cat(t, sizeof t, "  SEC/CL "); catu(t, sizeof t, 1u << fs.spc_shift);
        cat(t, sizeof t, "  ROOT "); catu(t, sizeof t, fs.root_cluster);
        bline(92, t, 0xC0FFC0);
    }
    t[0] = 0; cat(t, sizeof t, "READS: CALLS "); catu(t, sizeof t, st.calls); cat(t, sizeof t, " SECT "); catu(t, sizeof t, st.sectors); cat(t, sizeof t, " ERR "); catu(t, sizeof t, st.errors);
    bline(104, t, st.errors ? 0xFFC040 : 0xC0FFC0);
    if (st.errors) {
        t[0] = 0; cat(t, sizeof t, "LAST ERR RC "); cath(t, sizeof t, st.last_rc, 8);
        bline(114, t, 0xFFC040);
        t[0] = 0; cat(t, sizeof t, "ST "); cath(t, sizeof t, st.last_status, 8); cat(t, sizeof t, " DETAIL "); cath(t, sizeof t, st.last_err, 8);
        bline(124, t, 0xFFC040);
    }
}

static int page;   /* bottom screen: 0 = diagnostics, 1 = sector-0 byte dumps per test combination (Y toggles) */

static void draw_dump(void)
{
    char t[64];
    fb_rect(bot, 0, 0, bot->width, bot->height, BOT_BG);
    text_draw(bot, 2, 2, 1, 0xFFFFFF, "SECTOR 0 AS READ, PER TEST COMBO (Y = BACK)");
    text_draw(bot, 2, 12, 1, 0x808080, "H = BYTES 0-15  E = 446-461  T = 496-511");
    for (uint32_t c = 0; c < 6; c++)
        for (uint32_t part = 0; part < 3; part++) {
            pxi_msg_t r; uint32_t a[4] = { c, part, 0, 0 };
            if (pxi11_call(PXI_SVC_SD, SD_CMD_DUMP, a, &r, 300) != PXI_OK) continue;
            t[0] = 0; cat(t, sizeof t, "C"); catu(t, sizeof t, c); cat(t, sizeof t, part == 0 ? "H" : part == 1 ? "E" : "T");
            for (uint32_t w = 0; w < 4; w++) for (uint32_t k = 0; k < 4; k++) { cat(t, sizeof t, " "); cath(t, sizeof t, (r.args[w] >> (8 * k)) & 0xFFu, 2); }
            text_draw(bot, 2, 26 + 11 * (c * 3 + part), 1, part == 1 ? 0xC0FFC0 : 0x909090, t);
        }
}

static void diag_regs(void)
{
    pxi_msg_t rep; char t[48];
    uint32_t a[4] = { 0, 0, 0, 0 };
    if (pxi11_call(PXI_SVC_SD, SD_CMD_DIAG, a, &rep, 300) != PXI_OK) { bline(134, "REGS: PXI ERROR", 0xFF6060); return; }
    t[0] = 0; cat(t, sizeof t, "CLK "); cath(t, sizeof t, rep.args[2], 4); cat(t, sizeof t, " OPT "); cath(t, sizeof t, rep.args[2] >> 16, 4);
    cat(t, sizeof t, " DCTL "); cath(t, sizeof t, rep.args[3], 4); cat(t, sizeof t, " D32 "); cath(t, sizeof t, rep.args[3] >> 16, 4);
    bline(134, t, 0x909090);
    for (uint32_t m = 0; m < 6; m++) {                         /* per (data mode, clock) acceptance test results from sd_init */
        pxi_msg_t mr; uint32_t ma[4] = { m, 0, 0, 0 };
        if (pxi11_call(PXI_SVC_SD, SD_CMD_MODELOG, ma, &mr, 300) != PXI_OK) continue;
        uint32_t step = mr.args[0] & 0xFFu, md = (mr.args[0] >> 24) & 3u, ck = (mr.args[0] >> 26) & 31u, se = mr.args[0] >> 31;
        t[0] = 0; cat(t, sizeof t, "C"); catu(t, sizeof t, m); cat(t, sizeof t, " M"); catu(t, sizeof t, md); cat(t, sizeof t, ck == 1 ? " /4" : ck == 2 ? " /8" : " /16"); cat(t, sizeof t, se ? "S " : "  ");
        if (step == 0xFF) cat(t, sizeof t, "NOT TRIED");
        else if (step == 0) cat(t, sizeof t, "PASSED");
        else { cat(t, sizeof t, "FAIL R"); catu(t, sizeof t, step); cat(t, sizeof t, " RC "); cath(t, sizeof t, (mr.args[0] >> 8) & 0xFFu, 2);
               cat(t, sizeof t, " D "); cath(t, sizeof t, mr.args[3], 8); }
        bline(164 + 10 * m, t, step == 0 ? 0x80FF80 : (step == 0xFF ? 0x808080 : 0xFFC040));
    }
    t[0] = 0; cat(t, sizeof t, "RETRY "); catu(t, sizeof t, rep.args[1] & 0xFFu); cat(t, sizeof t, " REINIT "); catu(t, sizeof t, (rep.args[1] >> 8) & 0xFFu);
    cat(t, sizeof t, " USING C"); catu(t, sizeof t, (rep.args[1] >> 16) & 0xFFu); cat(t, sizeof t, " VFY "); catu(t, sizeof t, rep.args[1] >> 24);
    bline(224, t, 0xC0C0FF);
    {   pxi_msg_t fr; uint32_t fa[4] = { 0, 0, 0, 0 };
        if (pxi11_call(PXI_SVC_SD, SD_CMD_FAILLOG, fa, &fr, 300) == PXI_OK) {
            if (!(fr.args[0] & 1u)) bline(144, "FIRST READ FAILURE: NONE", 0x80FF80);
            else {
                t[0] = 0; cat(t, sizeof t, (fr.args[0] & 3u) == 2 ? "1ST FAIL (CMD13) RC " : "1ST FAIL RC "); cath(t, sizeof t, (fr.args[0] >> 8) & 0xFFu, 2); cat(t, sizeof t, " ST "); cath(t, sizeof t, fr.args[1], 8);
                cat(t, sizeof t, " IDLE "); catu(t, sizeof t, fr.args[0] >> 16); cat(t, sizeof t, "MS");
                bline(144, t, 0xFFC040);
                pxi_msg_t f2;
                if (pxi11_call(PXI_SVC_SD, SD_CMD_FAILLOG2, fa, &f2, 300) == PXI_OK) {
                    t[0] = 0; cat(t, sizeof t, "AT "); cat(t, sizeof t, (f2.args[1] & 0xFFu) == 1 ? "CMD" : (f2.args[1] & 0xFFu) == 2 ? "WAIT RX" : "WAIT END");
                    cat(t, sizeof t, " BLK "); catu(t, sizeof t, (f2.args[1] >> 8) & 0xFFu); cat(t, sizeof t, "/"); catu(t, sizeof t, f2.args[1] >> 16);
                    cat(t, sizeof t, " LBA "); catu(t, sizeof t, f2.args[0]); cat(t, sizeof t, " CNT "); cath(t, sizeof t, f2.args[3], 8);
                    bline(154, t, 0xFFC040);
                }
            }
        }
    }

}

static void show_s0_dump(void)
{
    char t[72];
    if (!s0_ok) { tline(90, 1, "SECTOR 0 COULD NOT BE READ", 0xFF6060); return; }
    t[0] = 0; cat(t, sizeof t, "SECTOR 0: OEM '");
    for (uint32_t i = 3; i < 11; i++) { char c[2] = { (char)s0[i], 0 }; if (c[0] < 0x20 || c[0] > 0x7E) c[0] = '.'; cat(t, sizeof t, c); }
    cat(t, sizeof t, "'  SIG "); cath(t, sizeof t, ((uint32_t)s0[510] << 8) | s0[511], 4);
    tline(84, 1, t, 0xFFFF80);
    static const uint16_t offs[9] = { 0, 16, 32, 48, 432, 448, 464, 480, 496 };
    for (uint32_t l = 0; l < 9; l++) {
        t[0] = 0; cath(t, sizeof t, offs[l], 4); cat(t, sizeof t, ":");
        for (uint32_t k = 0; k < 16; k++) { cat(t, sizeof t, " "); cath(t, sizeof t, s0[offs[l] + k], 2); }
        tline(100 + 11 * l, 1, t, l < 4 ? 0x909090 : (l >= 5 ? 0xC0FFC0 : 0x909090));
    }
    tline(204, 1, "PARTITION TABLE = BYTES 1BE-1FD (4 x 16); TYPE = 5TH BYTE OF EACH", 0x808080);
}

static int do_init(void)
{
    pxi_msg_t rep;
    uint32_t a[4] = { 0, 0, 0, 0 };
    tline(40, 2, "SD: INITIALISING CARD...", 0xFFFF00);
    indicator(1);
    int rc = pxi11_call(PXI_SVC_SD, SD_CMD_INIT, a, &rep, 40000);
    indicator(0);
    st.init_ok = 0; st.mounted = 0; st.mount_rc = 0;
    if (rc != PXI_OK) { st.init_rc = (uint32_t)rc; st.stage = 0; return -1; }
    st.init_rc = rep.args[0] & 0xFFu; st.stage = (rep.args[0] >> 8) & 0xFFu; st.mode = (rep.args[0] >> 16) & 0xFFu; st.name5 = rep.args[0] >> 24;
    st.sectors_total = rep.args[1]; st.flags = rep.args[2] & 0xFFFFu; st.rca = rep.args[2] >> 16; st.name4 = rep.args[3];
    if (st.init_rc != 0) return -1;
    st.init_ok = 1;
    s0_ok = (sd_rd(0, 0, 1, s0) == 0);
    st.mount_rc = fat_mount(&fs, sd_rd, 0);
    st.mounted = (st.mount_rc == FAT_OK);
    return st.mounted ? 0 : -2;
}

/* ---- directory listing ---- */
static void load_dir(void)
{
    fat_dir_t d; fat_ent_t e; int rc;
    nents = 0; total_ents = 0; list_rc = 0;
    fat_opendir(&fs, &d, depth ? &dir_stack[depth - 1] : 0);
    while ((rc = fat_readdir(&d, &e)) == 1) {
        if (e.name[0] == '.' && e.name[1] == 0) continue;
        if (depth == 0 && e.name[0] == '.' && e.name[1] == '.' && e.name[2] == 0) continue;
        total_ents++;
        if (nents < MAXE) ents[nents++] = e;
    }
    if (rc < 0) list_rc = rc;
}

#define ROWS 9
static uint32_t sel, first_row;

static void draw_list(void)
{
    char t[64], b[16];
    t[0] = 0; cat(t, sizeof t, "DIR: "); cat(t, sizeof t, path[0] ? path : "/");
    tline(40, 2, t, 0xFFFF80);
    t[0] = 0; catu(t, sizeof t, total_ents); cat(t, sizeof t, total_ents == 1 ? " ENTRY" : " ENTRIES");
    if (total_ents > nents) { cat(t, sizeof t, " (SHOWING "); catu(t, sizeof t, nents); cat(t, sizeof t, ")"); }
    if (list_rc) { cat(t, sizeof t, "  READ ERROR "); catu(t, sizeof t, (uint32_t)(-list_rc)); }
    tline(60, 1, t, list_rc ? 0xFF6060 : 0xA0A0A0);
    for (uint32_t r = 0; r < ROWS; r++) {
        uint32_t i = first_row + r, y = 74 + 16 * r;
        fb_rect(top, 8, y, 384, 16, BG);
        if (i >= nents) continue;
        const fat_ent_t *e = &ents[i];
        uint32_t col = (e->attr & FAT_ATTR_DIR) ? 0x80C0FF : 0xFFFFFF;
        if (i == sel) { fb_rect(top, 8, y, 384, 15, 0x304080); text_draw(top, 10, y, 2, 0xFFFF40, ">"); }
        char nm[27]; uint32_t n = 0;
        while (e->name[n] && n < 24) { nm[n] = e->name[n]; n++; }
        if (e->name[n]) { nm[n - 1] = '.'; }
        nm[n] = 0;
        text_draw(top, 24, y, 2, col, nm);
        if (e->attr & FAT_ATTR_DIR) text_draw(top, 332, y, 2, col, "<DIR>");
        else text_draw(top, 332 + 0, y, 2, col, size_str(b, e->size));
    }
    tline(224, 1, "A OPEN B BACK L/R PAGE START RESCAN Y DUMP", 0x808080);
}

/* ---- file view: size, hex dump of the first bytes, CRC32 over the whole file with timing ---- */
static uint32_t crc_tab[16];
static void crc_init(void)
{
    for (uint32_t i = 0; i < 16; i++) { uint32_t c = i; for (int k = 0; k < 4; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u))); crc_tab[i] = c; }
}
static uint32_t crc_upd(uint32_t c, const uint8_t *p, uint32_t n)
{
    while (n--) { c ^= *p++; c = (c >> 4) ^ crc_tab[c & 15u]; c = (c >> 4) ^ crc_tab[c & 15u]; }
    return c;
}

static uint8_t fbuf[16384] __attribute__((aligned(4)));
#define CRC_CAP (8u << 20)

static uint32_t keys_now(void)
{
    uint32_t k = hid_pressed(HID_PAD);
    pxi_msg_t rep; uint32_t a[4] = { 0, 0, 0, 0 };
    if (pxi11_call(PXI_SVC_HID, HID_CMD_BUTTONS, a, &rep, 50) == PXI_OK) k |= rep.args[0];
    return k;
}

static void view_file(const fat_ent_t *e)
{
    char t[64], b[16];
    fb_rect(top, 8, 36, 384, 188, BG);
    t[0] = 0; cat(t, sizeof t, e->name); tline(40, 2, t, 0xFFFF80);
    t[0] = 0; cat(t, sizeof t, "SIZE "); catu(t, sizeof t, e->size); cat(t, sizeof t, " BYTES  CLUSTER "); catu(t, sizeof t, e->cluster);
    tline(62, 1, t, 0xC0C0C0);
    fat_file_t f;
    if (fat_open(&fs, e, &f) != FAT_OK) { tline(80, 2, "CANNOT OPEN", 0xFF6060); return; }
    uint32_t n0 = e->size < 48 ? e->size : 48;
    uint32_t rd0 = st.sectors, crc = 0xFFFFFFFFu, done = 0, t0 = arm11_ms, cap = e->size < CRC_CAP ? e->size : CRC_CAP;
    int ok = 1, abort = 0;
    uint32_t lastui = 0;
    while (done < cap) {
        uint32_t want = cap - done; if (want > sizeof fbuf) want = sizeof fbuf;
        int32_t r = fat_fread(&f, done, fbuf, want);
        if (r <= 0) { ok = 0; break; }
        if (done == 0) {                                  /* hex dump of the first bytes */
            for (uint32_t line = 0; line < 3 && line * 16 < n0; line++) {
                t[0] = 0; cath(t, sizeof t, line * 16, 2); cat(t, sizeof t, ":");
                for (uint32_t k = 0; k < 16 && line * 16 + k < n0; k++) { cat(t, sizeof t, " "); cath(t, sizeof t, fbuf[line * 16 + k], 2); }
                tline(96 + 10 * line, 1, t, 0x80FF80);
            }
            t[0] = 0; uint32_t m = 0;
            for (uint32_t k = 0; k < n0 && k < 32; k++) { uint8_t c = fbuf[k]; t[m++] = (c >= 0x20 && c < 0x7F) ? (char)c : '.'; }
            t[m] = 0; tline(128, 1, t, 0x80C080);
        }
        crc = crc_upd(crc, fbuf, (uint32_t)r);
        done += (uint32_t)r;
        if (arm11_ms - lastui >= 250) {
            lastui = arm11_ms;
            t[0] = 0; cat(t, sizeof t, "READING "); catu(t, sizeof t, done >> 10); cat(t, sizeof t, " / "); catu(t, sizeof t, cap >> 10); cat(t, sizeof t, " KB  (B CANCELS)");
            tline(150, 1, t, 0xFFFF00);
            if (keys_now() & KEY_B) { abort = 1; break; }
        }
    }
    uint32_t ms = arm11_ms - t0;
    crc = ~crc;
    fb_rect(top, 8, 150, 384, 12, BG);
    if (abort) { tline(150, 2, "CANCELLED", 0xFFC040); return; }
    if (!ok) {
        t[0] = 0; cat(t, sizeof t, "READ FAILED AT "); catu(t, sizeof t, done); tline(150, 2, t, 0xFF6060);
        return;
    }
    t[0] = 0; cat(t, sizeof t, "CRC32 "); cath(t, sizeof t, crc, 8); tline(150, 2, t, 0x40FF40);
    t[0] = 0; catu(t, sizeof t, done >> 10); cat(t, sizeof t, " KB IN "); catu(t, sizeof t, ms); cat(t, sizeof t, " MS = ");
    catu(t, sizeof t, ms ? udiv((done >> 10) * 1000u, ms) : 0); cat(t, sizeof t, " KB/S");
    tline(172, 1, t, 0xFFFFFF);
    t[0] = 0; cat(t, sizeof t, "SECTORS READ "); catu(t, sizeof t, st.sectors - rd0); cat(t, sizeof t, "  SD ERRORS "); catu(t, sizeof t, st.errors);
    tline(184, 1, t, 0xA0A0A0);
    if (e->size > cap) tline(196, 1, "FILE LARGER THAN 8 MB: CRC COVERS THE FIRST 8 MB ONLY", 0xFFC040);
    else tline(196, 1, "COMPARE CRC32 WITH THE SAME FILE ON YOUR PC", 0xA0A0A0);
    tline(224, 1, "B BACK", 0x808080);
    (void)b;
}

static void path_push(const char *name)
{
    uint32_t n = 0; while (path[n]) n++;
    if (n + 2 < sizeof path) { path[n++] = '/'; for (uint32_t i = 0; name[i] && n + 1 < sizeof path; i++) path[n++] = name[i]; path[n] = 0; }
}
static void path_pop(void)
{
    uint32_t n = 0; while (path[n]) n++;
    while (n && path[n - 1] != '/') n--;
    if (n) n--;
    path[n] = 0;
}

void sdui_run(const fb_t *top_fb, const fb_t *bot_fb)
{
    top = top_fb; bot = bot_fb;
    crc_init();
    fb_rect(top, 0, 0, top->width, top->height, BG);
    text_draw(top, 8, 6, 3, 0xFFFFFF, "TESSERA M3");
    indicator(0);
    text_draw(top, 8, 30, 1, 0x8080A0, "READ-ONLY SD, FAT32 + EXFAT. NOTHING IS WRITTEN.");
    fb_rect(bot, 0, 0, bot->width, bot->height, BOT_BG);

    int mode = 0;               /* 0 error/idle, 1 browser, 2 file view */
    uint32_t prev = 0, held_since = 0, last_rep = 0;
    int need = 1;
    uint32_t last_poll = 0;

    for (;;) {
        if (need) {
            need = 0;
            path[0] = 0; depth = 0; sel = 0; first_row = 0;
            int rc = do_init();
            if (rc == 0) { load_dir(); mode = 1; draw_list(); }
            else {
                mode = 0;
                char t[48]; t[0] = 0;
                if (rc == -1) { cat(t, sizeof t, "SD INIT FAILED (SEE BOTTOM)"); }
                else cat(t, sizeof t, "MOUNT FAILED (SEE BOTTOM)");
                tline(40, 2, t, 0xFF6060);
                if (rc == -2) show_s0_dump();
                tline(64, 1, "A: RETRY   Y: SECTOR 0 DUMP (BOTTOM SCREEN)", 0xA0A0A0);
            }
            draw_diag(); diag_regs();
        }
        uint32_t now = arm11_ms;
        if (!need && now - last_poll < 16) { __asm__ volatile("wfi"); continue; }
        last_poll = now;
        uint32_t k = keys_now(), edge = k & ~prev;
        if (k & (KEY_UP | KEY_DOWN)) {
            if (edge & (KEY_UP | KEY_DOWN)) { held_since = now; last_rep = now; }
            else if (now - held_since > 350 && now - last_rep > 80) { edge |= k & (KEY_UP | KEY_DOWN); last_rep = now; }
        }
        prev = k;
        if (edge & KEY_Y) { page ^= 1; if (page) draw_dump(); else { fb_rect(bot, 0, 0, bot->width, bot->height, BOT_BG); draw_diag(); diag_regs(); } }
        if (mode == 0) {
            if (edge & KEY_A) need = 1;
        } else if (mode == 1) {
            int redraw = 0;
            if ((edge & KEY_DOWN) && sel + 1 < nents) { sel++; redraw = 1; }
            if ((edge & KEY_UP) && sel > 0) { sel--; redraw = 1; }
            if ((edge & KEY_R)) { sel = sel + ROWS < nents ? sel + ROWS : (nents ? nents - 1 : 0); redraw = 1; }
            if ((edge & KEY_L)) { sel = sel > ROWS ? sel - ROWS : 0; redraw = 1; }
            if (edge & KEY_START) need = 1;
            if ((edge & KEY_B) && depth) {
                depth--; path_pop(); load_dir(); sel = 0; first_row = 0; redraw = 1;
            }
            if ((edge & KEY_A) && sel < nents) {
                const fat_ent_t *e = &ents[sel];
                if (e->attr & FAT_ATTR_DIR) {
                    if (e->name[0] == '.' && e->name[1] == '.' && !e->name[2]) {
                        if (depth) { depth--; path_pop(); }
                    } else if (depth < 16) { dir_stack[depth++] = *e; path_push(e->name); }
                    load_dir(); sel = 0; first_row = 0; redraw = 1;
                } else {
                    mode = 2;
                    view_file(e);
                    draw_diag(); diag_regs();
                }
            }
            if (mode == 1 && redraw) {
                if (sel < first_row) first_row = sel;
                if (sel >= first_row + ROWS) first_row = sel - ROWS + 1;
                draw_list(); if (!page) draw_diag();
            }
        } else if (mode == 2) {
            if (edge & (KEY_B | KEY_A)) { mode = 1; fb_rect(top, 8, 36, 384, 188, BG); draw_list(); }
        }
        __asm__ volatile("wfi");
    }
}
