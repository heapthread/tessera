/* Read-only FAT32 + exFAT. See fat.h. Layout facts: Microsoft FAT32 specification (BPB offsets, 32-byte dir entries, LFN entries
 * with attr 0x0F, 13 UCS-2 chars each, checksum over the 11-byte short name); Microsoft exFAT specification (main boot sector
 * fields, entry types 0x85 File / 0xC0 Stream Extension / 0xC1 File Name, SetChecksum, GeneralSecondaryFlags bit1 NoFatChain). */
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
    uint32_t v = le32(fs->fatbuf + ((cl << 2) & 511));
    if (!fs->exfat) v &= 0x0FFFFFFFu;
    if (v >= 0xFFFFFFF8u || (!fs->exfat && is_eoc(v))) return 0;
    if (v < 2 || v >= fs->clusters + 2) return NONE;   /* free, reserved or bad cluster inside a chain */
    return v;
}

static uint32_t cl_lba(const fat_t *fs, uint32_t cl) { return fs->data_lba + ((cl - 2) << fs->spc_shift); }

static int is_exfat_vbr(const uint8_t *b)
{
    static const char sig[8] = { 'E', 'X', 'F', 'A', 'T', ' ', ' ', ' ' };
    for (int i = 0; i < 8; i++) if (b[3 + i] != (uint8_t)sig[i]) return 0;
    return b[510] == 0x55 && b[511] == 0xAA;
}

/* Main boot sector layout per the exFAT spec: 0x40 PartitionOffset u64, 0x48 VolumeLength u64, 0x50 FatOffset, 0x54 FatLength,
 * 0x58 ClusterHeapOffset, 0x5C ClusterCount, 0x60 FirstClusterOfRootDirectory, 0x6C BytesPerSectorShift, 0x6D SectorsPerClusterShift,
 * 0x6E NumberOfFats. Offsets are in sectors relative to the volume start (= `vbr`). */
static int mount_exfat(fat_t *fs, uint32_t vbr)
{
    const uint8_t *b = fs->secbuf;
    uint32_t foff = le32(b + 0x50), flen = le32(b + 0x54), hoff = le32(b + 0x58), ccount = le32(b + 0x5C), root = le32(b + 0x60);
    uint32_t bps = b[0x6C], spc = b[0x6D], nf = b[0x6E];
    uint32_t vlen = le32(b + 0x48);
    if (bps != 9 || spc > 16 || nf < 1 || nf > 2 || le32(b + 0x4C) != 0 || le32(b + 0x5C + 0) == 0) return FAT_E_BPB;
    if (!foff || !flen || hoff < foff + flen || !ccount || root < 2 || root >= ccount + 2) return FAT_E_BPB;
    if (hoff + (ccount << spc) > vlen && vlen) return FAT_E_BPB;       /* heap must lie inside the volume */
    if (((ccount + 2) << 2) > (flen << 9)) return FAT_E_BPB;           /* FAT must cover every cluster */
    fs->exfat = 1; fs->part_lba = vbr; fs->total_sectors = vlen; fs->fat_lba = vbr + foff; fs->fat_sectors = flen;
    fs->data_lba = vbr + hoff; fs->root_cluster = root; fs->clusters = ccount; fs->spc_shift = spc; fs->num_fats = (uint8_t)nf;
    fs->sec_cached = NONE; fs->fat_cached = NONE;
    return FAT_OK;
}

int fat_mount(fat_t *fs, fat_rd_t rd, void *ctx)
{
    fs->rd = rd; fs->ctx = ctx; fs->fat_cached = NONE; fs->sec_cached = NONE; fs->ptype = 0; fs->exfat = 0;
    uint8_t *b = fs->secbuf;
    if (rd1(fs, 0, b)) return FAT_E_IO;
    if (b[510] != 0x55 || b[511] != 0xAA) return FAT_E_NOSIG;
    uint32_t vbr = 0;
    if (is_exfat_vbr(b)) return mount_exfat(fs, 0);
    int is_bpb = (b[0] == 0xEB || b[0] == 0xE9) && le16(b + 11) == 512 && b[13] != 0 && b[16] != 0;
    if (!is_bpb) {
        int found = 0;
        for (int i = 0; i < 4; i++) {                         /* not an MBR (e.g. NTFS or other boot code): boot flags must be 00/80 */
            uint32_t f = b[446 + 16 * i];
            if (f != 0x00 && f != 0x80) return FAT_E_NOPART;
        }
        for (int i = 0; i < 4; i++) {
            const uint8_t *pe = b + 446 + 16 * i;
            uint32_t t = pe[4];
            if (!fs->ptype && t) fs->ptype = (uint8_t)t;
            if ((t == 0x0B || t == 0x0C) && le32(pe + 12) && le32(pe + 8) + le32(pe + 12) > le32(pe + 8)) { vbr = le32(pe + 8); fs->ptype = (uint8_t)t; found = 1; break; }
        }
        if (!found) {                                         /* no FAT32 entry: look for an exFAT volume (type 0x07) */
            uint8_t mbr[64];
            for (int i = 0; i < 64; i++) mbr[i] = b[446 + i];
            for (int i = 0; i < 4; i++) {
                const uint8_t *pe = mbr + 16 * i;
                if (pe[4] != 0x07 || !le32(pe + 12)) continue;
                uint32_t start = le32(pe + 8);
                if (rd1(fs, start, b)) return FAT_E_IO;
                if (is_exfat_vbr(b)) { fs->ptype = 0x07; return mount_exfat(fs, start); }
            }
            return FAT_E_NOPART;
        }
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

int fat_opendir(fat_t *fs, fat_dir_t *d, const fat_ent_t *dir)
{
    d->fs = fs; d->idx = 0; d->lfn_n = 0; d->lfn_sum = 0; d->contig = 0; d->left = 0;
    if (!dir || dir->cluster < 2) { d->cl = fs->root_cluster; return FAT_OK; }
    d->cl = dir->cluster;
    if (fs->exfat && dir->contig) { d->contig = 1; d->left = (dir->size + (1u << (fs->spc_shift + 9)) - 1) >> (fs->spc_shift + 9); if (!d->left) d->left = 1; }
    return FAT_OK;
}

/* next raw 32-byte directory entry: 1 = got one, 0 = end of directory data, <0 error */
static int dir_raw(fat_dir_t *d, uint8_t out[32])
{
    fat_t *fs = d->fs;
    uint32_t per_cl = 16u << fs->spc_shift;                        /* 32-byte entries per cluster */
    for (;;) {
        if (d->cl == 0) return 0;
        if (d->idx >= per_cl) {
            if (d->contig) {
                if (d->left <= 1) { d->cl = 0; return 0; }
                d->left--; d->cl++;
            } else {
                uint32_t n = fat_next(fs, d->cl);
                if (n == NONE) return FAT_E_CHAIN;
                d->cl = n;                                         /* 0 = end of chain, handled at loop top */
            }
            d->idx = 0;
            continue;
        }
        uint32_t lba = cl_lba(fs, d->cl) + (d->idx >> 4);
        if (fs->sec_cached != lba) {
            if (rd1(fs, lba, fs->secbuf)) { fs->sec_cached = NONE; return FAT_E_IO; }
            fs->sec_cached = lba;
        }
        const uint8_t *p = fs->secbuf + ((d->idx & 15) << 5);
        for (int i = 0; i < 32; i++) out[i] = p[i];
        d->idx++;
        return 1;
    }
}

static uint8_t sfn_sum(const uint8_t *n)
{
    uint8_t s = 0;
    for (int i = 0; i < 11; i++) s = (uint8_t)(((s & 1) ? 0x80 : 0) + (s >> 1) + n[i]);
    return s;
}

static char ascii(uint32_t u) { return (u >= 0x20 && u < 0x7F) ? (char)u : '?'; }
static char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

static int readdir_exfat(fat_dir_t *d, fat_ent_t *e)
{
    uint8_t set[32 * 19];
    for (;;) {
        int rc = dir_raw(d, set);
        if (rc <= 0) return rc;
        if (set[0] == 0x00) { d->cl = 0; return 0; }                /* end-of-directory marker */
        if (set[0] != 0x85) continue;                                /* only in-use File entries start a set */
        uint32_t n = set[1];
        if (n < 2 || n > 18) continue;
        for (uint32_t i = 1; i <= n; i++) {
            rc = dir_raw(d, set + 32 * i);
            if (rc <= 0) return rc;
        }
        uint32_t sum = 0;
        for (uint32_t i = 0; i < 32 * (n + 1); i++) {
            if (i == 2 || i == 3) continue;
            sum = (((sum & 1) ? 0x8000u : 0) + (sum >> 1) + set[i]) & 0xFFFFu;
        }
        if (sum != le16(set + 2) || set[32] != 0xC0) continue;       /* damaged or foreign set: skip */
        uint32_t nlen = set[32 + 3], k = 0;
        for (uint32_t i = 2; i <= n && k < nlen; i++) {
            const uint8_t *ne = set + 32 * i;
            if (ne[0] != 0xC1) break;
            for (uint32_t j = 0; j < 15 && k < nlen; j++, k++) e->name[k] = ascii(le16(ne + 2 + 2 * j));
        }
        if (k != nlen || !nlen) continue;
        e->name[k] = 0;
        e->attr = (uint8_t)le16(set + 4);
        e->contig = (set[32 + 1] >> 1) & 1u;
        e->cluster = le32(set + 32 + 20);
        e->size = le32(set + 32 + 28) ? 0xFFFFFFFFu : le32(set + 32 + 24);
        e->valid = le32(set + 32 + 12) ? 0xFFFFFFFFu : le32(set + 32 + 8);
        if (e->valid > e->size) e->valid = e->size;
        return 1;
    }
}

int fat_readdir(fat_dir_t *d, fat_ent_t *e)
{
    if (d->fs->exfat) return readdir_exfat(d, e);
    for (;;) {
        uint8_t p[32];
        int rc = dir_raw(d, p);
        if (rc <= 0) return rc;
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
        e->attr = attr; e->size = le32(p + 28); e->valid = e->size; e->contig = 0;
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
    cur.name[0] = '/'; cur.name[1] = 0; cur.attr = FAT_ATTR_DIR; cur.size = 0; cur.cluster = 0; cur.contig = 0; cur.valid = 0;
    while (*path == '/') path++;
    while (*path) {
        char comp[256]; uint32_t n = 0;
        while (*path && *path != '/') { if (n < 255) comp[n++] = *path; path++; }
        comp[n] = 0;
        while (*path == '/') path++;
        if (!(cur.attr & FAT_ATTR_DIR)) return FAT_E_NOTDIR;
        fat_dir_t d; fat_ent_t e; int rc, hit = 0;
        fat_opendir(fs, &d, &cur);
        while ((rc = fat_readdir(&d, &e)) == 1)
            if (ieq(e.name, comp)) { hit = 1; break; }
        if (rc < 0) return rc;
        if (!hit) return FAT_E_NOENT;
        cur = e;
    }
    *out = cur;
    return FAT_OK;
}

int fat_open(fat_t *fs, const fat_ent_t *e, fat_file_t *f)
{
    if (e->attr & FAT_ATTR_DIR) return FAT_E_ISDIR;
    f->fs = fs; f->first = e->cluster; f->size = e->size; f->valid = e->valid; f->contig = e->contig && fs->exfat; f->pos_idx = 0; f->pos_cl = e->cluster;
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
        if (o >= f->valid) {                                   /* exFAT: past ValidDataLength reads as zero */
            for (; done < len; done++) out[done] = 0;
            break;
        }
        if (f->contig) {
            f->pos_idx = idx; f->pos_cl = f->first + idx;
            if (f->pos_cl >= fs->clusters + 2) return FAT_E_CHAIN;
        } else {
            if (idx < f->pos_idx) { f->pos_idx = 0; f->pos_cl = f->first; }
            while (f->pos_idx < idx) {
                uint32_t n = fat_next(fs, f->pos_cl);
                if (n == NONE || n == 0) return FAT_E_CHAIN;
                f->pos_cl = n; f->pos_idx++;
            }
        }
        uint32_t in_cl = o & ((1u << cl_shift) - 1), sec = in_cl >> 9, so = in_cl & 511;
        uint32_t lba = cl_lba(fs, f->pos_cl) + sec;
        uint32_t left_cl = (1u << cl_shift) - in_cl, want = len - done;
        if (want > left_cl) want = left_cl;
        if (want > f->valid - o) want = f->valid - o;          /* never read data beyond ValidDataLength from disk */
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
