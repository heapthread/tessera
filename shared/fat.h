/* Read-only FAT32 (M3). Pure logic over a sector-read callback, so it is host-tested (tests/fat_test.c) and runs on ARM11.
 * No division, no malloc, no libc. 512-byte sectors only. Supports MBR or superfloppy layout and long file names (read). */
#ifndef TESSERA_FAT_H
#define TESSERA_FAT_H
#include <stdint.h>

/* Reads n sectors starting at lba into dst. Returns 0 on success. */
typedef int (*fat_rd_t)(void *ctx, uint32_t lba, uint32_t n, void *dst);

enum {
    FAT_OK = 0,
    FAT_E_IO = -1,        /* sector read failed */
    FAT_E_NOSIG = -2,     /* sector 0 has no 0x55AA signature */
    FAT_E_NOPART = -3,    /* MBR without a FAT32 partition (fat_t.ptype shows what was found) */
    FAT_E_BPB = -4,       /* boot sector fields implausible */
    FAT_E_NOTFAT32 = -5,  /* looks like FAT12/16 or exFAT */
    FAT_E_CHAIN = -6,     /* cluster chain broken / out of range */
    FAT_E_NOENT = -7,
    FAT_E_NOTDIR = -8,
    FAT_E_ISDIR = -9
};

#define FAT_ATTR_RO   0x01
#define FAT_ATTR_HID  0x02
#define FAT_ATTR_SYS  0x04
#define FAT_ATTR_VOL  0x08
#define FAT_ATTR_DIR  0x10

typedef struct {
    fat_rd_t rd; void *ctx;
    uint32_t part_lba, total_sectors;
    uint32_t fat_lba, fat_sectors, data_lba, root_cluster, clusters, spc_shift;
    uint8_t  ptype, num_fats;
    uint8_t  fatbuf[512]; uint32_t fat_cached;     /* one cached FAT sector */
    uint8_t  secbuf[512]; uint32_t sec_cached;     /* one cached directory sector */
} fat_t;

typedef struct {
    char     name[256];       /* long name if present else 8.3, ASCII ('?' for anything else) */
    uint8_t  attr;
    uint32_t size, cluster;
} fat_ent_t;

typedef struct { fat_t *fs; uint32_t first, cl, idx; uint8_t lfn_n, lfn_sum; char lfn[20 * 13 + 1]; } fat_dir_t;

typedef struct { fat_t *fs; uint32_t first, size, pos_idx, pos_cl; } fat_file_t;

int  fat_mount(fat_t *fs, fat_rd_t rd, void *ctx);
int  fat_opendir(fat_t *fs, fat_dir_t *d, uint32_t cluster);     /* cluster 0 = root */
int  fat_readdir(fat_dir_t *d, fat_ent_t *e);                    /* 1 = entry, 0 = end, <0 error */
int  fat_lookup(fat_t *fs, const char *path, fat_ent_t *out);    /* "/" and "/a/b", case-insensitive; "/" gives a root dir entry */
int  fat_open(fat_t *fs, const fat_ent_t *e, fat_file_t *f);     /* regular files only */
int32_t fat_fread(fat_file_t *f, uint32_t off, void *dst, uint32_t len);   /* bytes read (0 at EOF) or <0 */

#endif
