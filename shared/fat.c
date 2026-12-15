/* Read-only FAT32. See fat.h. Layout facts: Microsoft FAT32 specification (BPB offsets, 32-byte dir entries, LFN entries
 * with attr 0x0F, 13 UCS-2 chars each, checksum over the 11-byte short name). */
#include "fat.h"

#define NONE 0xFFFFFFFFu

static uint32_t le16(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static uint32_t le32(const uint8_t *p) { return le16(p) | (le16(p + 2) << 16); }

static int rd1(fat_t *fs, uint32_t lba, void *dst) { return fs->rd(fs->ctx, lba, 1, dst) ? FAT_E_IO : FAT_OK; }

static int is_eoc(uint32_t v) { return v >= 0x0FFFFFF8u; }

/* next cluster in chain; 0 = end of chain, NONE = error */
static uint32_t fat_next(fat_t *fs, uint32_t cl)
{
    if (cl < 2 || cl >= fs->clusters + 2) return NONE;
    uint32_t sec = fs->fat_lba + ((cl << 2) >> 9);
    if (fs->fat_cached != sec) {
        if (rd1(fs, sec, fs->fatbuf)) { fs->fat_cached = NONE; return NONE; }
        fs->fat_cached = sec;
    }
    uint32_t v = le32(fs->fatbuf + ((cl << 2) & 511)) & 0x0FFFFFFFu;
    if (is_eoc(v)) return 0;
    if (v < 2 || v >= fs->clusters + 2) return NONE;   /* free, reserved or bad cluster inside a chain */
    return v;
}

static uint32_t cl_lba(const fat_t *fs, uint32_t cl) { return fs->data_lba + ((cl - 2) << fs->spc_shift); }

int fat_mount(fat_t *fs, fat_rd_t rd, void *ctx)
{
    fs->rd = rd; fs->ctx = ctx; fs->fat_cached = NONE; fs->sec_cached = NONE; fs->ptype = 0;
    uint8_t *b = fs->secbuf;
    if (rd1(fs, 0, b)) return FAT_E_IO;
    if (b[510] != 0x55 || b[511] != 0xAA) return FAT_E_NOSIG;
    uint32_t vbr = 0;
    int is_bpb = (b[0] == 0xEB || b[0] == 0xE9) && le16(b + 11) == 512 && b[13] != 0 && b[16] != 0;
    if (!is_bpb) {
        int found = 0;
        for (int i = 0; i < 4; i++) {
            const uint8_t *pe = b + 446 + 16 * i;
            uint32_t t = pe[4];
            if (!fs->ptype && t) fs->ptype = (uint8_t)t;
            if ((t == 0x0B || t == 0x0C) && le32(pe + 12)) { vbr = le32(pe + 8); fs->ptype = (uint8_t)t; found = 1; break; }
        }
        if (!found) return FAT_E_NOPART;
        if (rd1(fs, vbr, b)) return FAT_E_IO;
        if (b[510] != 0x55 || b[511] != 0xAA) return FAT_E_BPB;
    }
    uint32_t spc = b[13], rsv = le16(b + 14), nfats = b[16];
    uint32_t fatsz = le32(b + 36), root = le32(b + 44);
    uint32_t tot = le16(b + 19) ? le16(b + 19) : le32(b + 32);
    if (le16(b + 11) != 512 || !spc || (spc & (spc - 1)) || spc > 128 || !rsv || !nfats || nfats > 2) return FAT_E_BPB;
    if (le16(b + 17) != 0 || le16(b + 22) != 0) return FAT_E_NOTFAT32;   /* FAT12/16 have root entries / 16-bit FAT size */
    if (!fatsz || !tot || root < 2) return FAT_E_BPB;
    uint32_t sh = 0; while ((1u << sh) < spc) sh++;
    uint32_t data = rsv + nfats * fatsz;
    if (data >= tot) return FAT_E_BPB;
    uint32_t clusters = (tot - data) >> sh;
    if (clusters < 65525u) return FAT_E_NOTFAT32;
    fs->part_lba = vbr; fs->total_sectors = tot; fs->fat_lba = vbr + rsv; fs->fat_sectors = fatsz; fs->num_fats = (uint8_t)nfats;
    fs->data_lba = vbr + data; fs->root_cluster = root; fs->clusters = clusters; fs->spc_shift = sh;
    fs->sec_cached = NONE;
    return FAT_OK;
}

int fat_opendir(fat_t *fs, fat_dir_t *d, uint32_t cluster)
{
    d->fs = fs; d->first = d->cl = cluster ? cluster : fs->root_cluster; d->idx = 0; d->lfn_n = 0; d->lfn_sum = 0;
    return FAT_OK;
}

static uint8_t sfn_sum(const uint8_t *n)
{
    uint8_t s = 0;
    for (int i = 0; i < 11; i++) s = (uint8_t)(((s & 1) ? 0x80 : 0) + (s >> 1) + n[i]);
    return s;
}

static char ascii(uint32_t u) { return (u >= 0x20 && u < 0x7F) ? (char)u : '?'; }
static char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

int fat_readdir(fat_dir_t *d, fat_ent_t *e)
{
    fat_t *fs = d->fs;
    uint32_t per_cl = 16u << fs->spc_shift;                        /* 32-byte entries per cluster */
    for (;;) {
        if (d->cl == 0) return 0;
        if (d->idx >= per_cl) {
            uint32_t n = fat_next(fs, d->cl);
            if (n == NONE) return FAT_E_CHAIN;
            d->cl = n; d->idx = 0;
            continue;
        }
        uint32_t lba = cl_lba(fs, d->cl) + (d->idx >> 4);
        if (fs->sec_cached != lba) {
            if (rd1(fs, lba, fs->secbuf)) { fs->sec_cached = NONE; return FAT_E_IO; }
            fs->sec_cached = lba;
        }
        const uint8_t *p = fs->secbuf + ((d->idx & 15) << 5);
        d->idx++;
        if (p[0] == 0x00) { d->cl = 0; return 0; }
        if (p[0] == 0xE5) { d->lfn_n = 0; continue; }
        uint8_t attr = p[11];
        if ((attr & 0x3F) == 0x0F) {                               /* long-name fragment */
            uint32_t seq = p[0] & 0x3Fu;
            if (p[0] & 0x40) { d->lfn_n = (uint8_t)seq; d->lfn_sum = p[13]; for (uint32_t i = 0; i <= 20 * 13; i++) d->lfn[i] = 0; }
            else if (!d->lfn_n || seq != (uint32_t)d->lfn_n - 1 || p[13] != d->lfn_sum) { d->lfn_n = 0; continue; }
            else d->lfn_n = (uint8_t)seq;
            if (seq < 1 || seq > 20) { d->lfn_n = 0; continue; }
            static const uint8_t pos[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
            for (int i = 0; i < 13; i++) { uint32_t u = le16(p + pos[i]); d->lfn[(seq - 1) * 13 + (uint32_t)i] = (u == 0 || u == 0xFFFFu) ? 0 : ascii(u); }
            continue;
        }
        if (attr & FAT_ATTR_VOL) { d->lfn_n = 0; continue; }       /* volume label */
        uint32_t n = 0;
        if (d->lfn_n == 1 && d->lfn_sum == sfn_sum(p) && d->lfn[0]) {
            for (uint32_t i = 0; i < 20 * 13 && d->lfn[i] && n < 255; i++) e->name[n++] = d->lfn[i];
        } else {
            uint8_t lc = p[12];
            for (int i = 0; i < 8 && p[i] != ' '; i++) {
                char c = (char)p[i]; if (i == 0 && p[0] == 0x05) c = (char)0xE5;
                c = ascii((uint8_t)c); e->name[n++] = (lc & 0x08) ? lower(c) : c;
            }
            if (p[8] != ' ') {
                e->name[n++] = '.';
                for (int i = 8; i < 11 && p[i] != ' '; i++) { char c = ascii(p[i]); e->name[n++] = (lc & 0x10) ? lower(c) : c; }
            }
        }
        e->name[n] = 0;
        d->lfn_n = 0;
        e->attr = attr; e->size = le32(p + 28);
        e->cluster = le16(p + 26) | (le16(p + 20) << 16);
        return 1;
    }
}

static int ieq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) if (lower(*a) != lower(*b)) return 0;
    return *a == *b;
}

int fat_lookup(fat_t *fs, const char *path, fat_ent_t *out)
{
    fat_ent_t cur;
    cur.name[0] = '/'; cur.name[1] = 0; cur.attr = FAT_ATTR_DIR; cur.size = 0; cur.cluster = 0;
    while (*path == '/') path++;
    while (*path) {
        char comp[256]; uint32_t n = 0;
        while (*path && *path != '/') { if (n < 255) comp[n++] = *path; path++; }
        comp[n] = 0;
        while (*path == '/') path++;
        if (!(cur.attr & FAT_ATTR_DIR)) return FAT_E_NOTDIR;
        fat_dir_t d; fat_ent_t e; int rc, hit = 0;
        fat_opendir(fs, &d, cur.cluster);
        while ((rc = fat_readdir(&d, &e)) == 1)
            if (ieq(e.name, comp)) { hit = 1; break; }
        if (rc < 0) return rc;
        if (!hit) return FAT_E_NOENT;
        cur = e;
        if (cur.attr & FAT_ATTR_DIR && cur.cluster == 0) cur.cluster = 0;   /* ".." to root is stored as 0 */
    }
    *out = cur;
    return FAT_OK;
}

int fat_open(fat_t *fs, const fat_ent_t *e, fat_file_t *f)
{
    if (e->attr & FAT_ATTR_DIR) return FAT_E_ISDIR;
    f->fs = fs; f->first = e->cluster; f->size = e->size; f->pos_idx = 0; f->pos_cl = e->cluster;
    return FAT_OK;
}

int32_t fat_fread(fat_file_t *f, uint32_t off, void *dst, uint32_t len)
{
    fat_t *fs = f->fs;
    uint8_t *out = (uint8_t *)dst;
    if (off >= f->size) return 0;
    if (len > f->size - off) len = f->size - off;
    if (len && f->first < 2) return FAT_E_CHAIN;
    uint32_t done = 0, cl_shift = fs->spc_shift + 9;
    while (done < len) {
        uint32_t o = off + done, idx = o >> cl_shift;
        if (idx < f->pos_idx) { f->pos_idx = 0; f->pos_cl = f->first; }
        while (f->pos_idx < idx) {
            uint32_t n = fat_next(fs, f->pos_cl);
            if (n == NONE || n == 0) return FAT_E_CHAIN;
            f->pos_cl = n; f->pos_idx++;
        }
        uint32_t in_cl = o & ((1u << cl_shift) - 1), sec = in_cl >> 9, so = in_cl & 511;
        uint32_t lba = cl_lba(fs, f->pos_cl) + sec;
        uint32_t left_cl = (1u << cl_shift) - in_cl, want = len - done;
        if (want > left_cl) want = left_cl;
        if (so == 0 && want >= 512) {                          /* whole sectors straight into the caller's buffer */
            uint32_t ns = want >> 9;
            if (fs->rd(fs->ctx, lba, ns, out + done)) return FAT_E_IO;
            done += ns << 9;
        } else {                                               /* partial sector via the cache buffer */
            if (fs->sec_cached != lba) {
                if (rd1(fs, lba, fs->secbuf)) { fs->sec_cached = NONE; return FAT_E_IO; }
                fs->sec_cached = lba;
            }
            uint32_t n = 512 - so; if (n > want) n = want;
            for (uint32_t i = 0; i < n; i++) out[done + i] = fs->secbuf[so + i];
            done += n;
        }
    }
    return (int32_t)done;
}
