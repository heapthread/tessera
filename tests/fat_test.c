/* Host test for shared/fat.c: reads a real FAT32 image built by tests/mkimg.sh (mkfs.fat + mtools). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fat.h"
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)

static FILE *img;
static int rd(void *ctx, uint32_t lba, uint32_t n, void *dst)
{
    (void)ctx;
    if (fseek(img, (long)lba * 512, SEEK_SET)) return 1;
    return fread(dst, 512, n, img) == n ? 0 : 1;
}

static uint32_t crc32(const uint8_t *p, uint32_t n, uint32_t c)
{
    c = ~c;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1))); }
    return ~c;
}

int main(int argc, char **argv)
{
    CHECK(argc >= 2);   /* optional 3rd argument = image is exFAT */
    img = fopen(argv[1], "rb"); CHECK(img);
    static fat_t fs;
    CHECK(fat_mount(&fs, rd, 0) == FAT_OK);
    CHECK(fs.exfat == (argc > 2));
    CHECK(fs.ptype == (argc > 2 ? 0x07 : 0x0C));

    fat_dir_t d; fat_ent_t e; int n = 0, saw_long = 0, saw_dir = 0, saw_lower = 0;
    fat_opendir(&fs, &d, 0);
    while (fat_readdir(&d, &e) == 1) {
        n++;
        if (!strcmp(e.name, "A Long File Name With Spaces.txt")) saw_long = 1;
        if (!strcmp(e.name, "Nintendo 3DS") && (e.attr & FAT_ATTR_DIR)) saw_dir = 1;
        if (!strcmp(e.name, "lower.bin")) saw_lower = 1;
    }
    CHECK(n >= 4); CHECK(saw_long); CHECK(saw_dir); CHECK(saw_lower);

    CHECK(fat_lookup(&fs, "/NINTENDO 3DS/sub/deep.txt", &e) == FAT_OK);
    CHECK(e.size == 6);
    fat_file_t f; char buf[16];
    CHECK(fat_open(&fs, &e, &f) == FAT_OK);
    CHECK(fat_fread(&f, 0, buf, 16) == 6 && !memcmp(buf, "hello\n", 6));
    CHECK(fat_lookup(&fs, "/nope", &e) == FAT_E_NOENT);

    /* big multi-cluster file with known content; random-offset reads must match */
    CHECK(fat_lookup(&fs, "/big.bin", &e) == FAT_OK);
    CHECK(e.size == 3000017);
    static uint8_t all[3000017], part[5000];
    fat_open(&fs, &e, &f);
    CHECK(fat_fread(&f, 0, all, e.size) == (int32_t)e.size);
    for (uint32_t i = 0; i < e.size; i++) CHECK(all[i] == (uint8_t)((i * 7u) ^ (i >> 8)));
    uint32_t offs[] = { 0, 1, 511, 512, 513, 4095, 4096, 100000, 2999000, 1234567, 17 };
    for (unsigned k = 0; k < sizeof offs / sizeof *offs; k++) {
        int32_t r = fat_fread(&f, offs[k], part, 5000);
        uint32_t exp = e.size - offs[k]; if (exp > 5000) exp = 5000;
        CHECK(r == (int32_t)exp); CHECK(!memcmp(part, all + offs[k], exp));
    }
    CHECK(fat_fread(&f, e.size, part, 10) == 0);
    if (argc > 2) {                                       /* exFAT extras: multi-cluster directory, fragmented file, contiguous flag */
        int cnt = 0;
        CHECK(fat_lookup(&fs, "/many", &e) == FAT_OK);
        fat_opendir(&fs, &d, &e);
        while (fat_readdir(&d, &e) == 1) cnt++;
        CHECK(cnt == 300);
        CHECK(fat_lookup(&fs, "/many/file_299_with_a_fairly_long_name_to_use_many_directory_entries.txt", &e) == FAT_OK);
        CHECK(fat_lookup(&fs, "/frag.bin", &e) == FAT_OK);
        printf("frag.bin contig=%d, ", e.contig);
        fat_open(&fs, &e, &f);
        static uint8_t fr[5000011];
        CHECK(e.size == 5000011);
        CHECK(fat_fread(&f, 0, fr, e.size) == (int32_t)e.size);
        for (uint32_t i = 0; i < e.size; i++) CHECK(fr[i] == (uint8_t)((i * 7u) ^ (i >> 8)));
        CHECK(fat_lookup(&fs, "/big.bin", &e) == FAT_OK);
        printf("big.bin contig=%d\n", e.contig);
    }
    printf("crc %08x\nfat_test ok (%d root entries)\n", crc32(all, e.size, 0), n);
    return 0;
}
