#include "apps.h"

static char lc(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
static int ieq(const char *a, const char *b) { while (*a && lc(*a) == lc(*b)) { a++; b++; } return *a == *b; }
static uint32_t slen(const char *s) { uint32_t n = 0; while (s[n]) n++; return n; }
static void scpy(char *d, uint32_t cap, const char *s) { uint32_t i = 0; while (s[i] && i + 1 < cap) { d[i] = s[i]; i++; } d[i] = 0; }
static void scat(char *d, uint32_t cap, const char *s) { uint32_t n = slen(d); scpy(d + n, cap - n, s); }
static int ends_ci(const char *s, const char *suf)
{
    uint32_t a = slen(s), b = slen(suf);
    return a >= b && ieq(s + a - b, suf);
}
static uint32_t le16(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static uint32_t le32(const uint8_t *p) { return le16(p) | (le16(p + 2) << 16); }
static int is_dot(const char *n) { return n[0] == '.' && (n[1] == 0 || (n[1] == '.' && n[2] == 0)); }
static int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

const char *apps_kind_name(uint32_t k) { return k == APPK_TESSERA ? "Tessera app" : k == APPK_3DSX ? "Homebrew (3DSX)" : k == APPK_TITLE ? "Installed title" : "?"; }

void apps_init(app_list_t *l, app_ent_t *e, uint16_t *icons)
{
    l->e = e; l->icons = icons; l->n = 0; l->nicons = 0; l->truncated = 0; l->errors = 0;
}

static app_ent_t *add(app_list_t *l, uint32_t kind)
{
    if (l->n >= APPS_MAX) { l->truncated++; return 0; }
    app_ent_t *a = &l->e[l->n++];
    a->kind = (uint8_t)kind; a->builtin = 0; a->has_icon = 0; a->icon_slot = 0; a->name[0] = 0; a->path[0] = 0; a->size = 0; a->tid_hi = a->tid_lo = 0;
    return a;
}

int apps_add_builtin(app_list_t *l, const char *name, const char *path)
{
    app_ent_t *a = add(l, APPK_TESSERA);
    if (!a) return -1;
    a->builtin = 1; scpy(a->name, sizeof a->name, name); scpy(a->path, sizeof a->path, path);
    return 0;
}

/* file name without its extension */
static void stem(char *d, uint32_t cap, const char *fn)
{
    uint32_t n = slen(fn), dot = n;
    for (uint32_t i = 0; i < n; i++) if (fn[i] == '.') dot = i;
    if (dot == 0) dot = n;
    uint32_t i = 0;
    for (; i < dot && i + 1 < cap; i++) d[i] = fn[i];
    d[i] = 0;
}

/* 3DS icons are 8x8 tiles, each tile in Morton (Z) order; RGB565 */
static void untile(const uint8_t *src, uint16_t *dst)
{
    uint32_t tiles = APP_ICON_W >> 3;
    for (uint32_t ty = 0; ty < tiles; ty++)
        for (uint32_t tx = 0; tx < tiles; tx++)
            for (uint32_t i = 0; i < 64; i++) {
                uint32_t x = (i & 1u) | ((i >> 1) & 2u) | ((i >> 2) & 4u);
                uint32_t y = ((i >> 1) & 1u) | ((i >> 2) & 2u) | ((i >> 3) & 4u);
                uint32_t k = ((ty * tiles + tx) * 64u + i) * 2u;
                dst[((ty << 3) + y) * APP_ICON_W + (tx << 3) + x] = (uint16_t)le16(src + k);
            }
}

/* name and icon from the SMDH that a 3DSX can carry (extended header: offset at 0x20 when the header size is above 32) */
static void read_smdh(fat_t *fs, const fat_ent_t *fe, app_list_t *l, app_ent_t *a)
{
    fat_file_t f; uint8_t h[0x30];
    if (fat_open(fs, fe, &f) != FAT_OK) { l->errors++; return; }
    if (fat_fread(&f, 0, h, sizeof h) < 0x28) return;
    if (h[0] != '3' || h[1] != 'D' || h[2] != 'S' || h[3] != 'X' || le16(h + 4) <= 32) return;
    uint32_t so = le32(h + 0x20), ss = le32(h + 0x24);
    if (ss < 0x36C0u || so > fe->size || ss > fe->size - so) return;
    uint8_t sig[8], tbuf[0x80];
    if (fat_fread(&f, so, sig, 8) != 8 || sig[0] != 'S' || sig[1] != 'M' || sig[2] != 'D' || sig[3] != 'H') return;
    if (fat_fread(&f, so + 8 + 0x200, tbuf, 0x80) == 0x80) {            /* English short description, UTF-16LE */
        uint32_t o = 0;
        for (uint32_t i = 0; i < 0x80 && o + 1 < sizeof a->name; i += 2) {
            uint32_t c = le16(tbuf + i);
            if (!c) break;
            if (c == '\n') c = ' ';
            a->name[o++] = (c >= 0x20 && c < 0x7F) ? (char)c : '?';
        }
        a->name[o] = 0;
        while (o && a->name[o - 1] == ' ') a->name[--o] = 0;
    }
    uint8_t ic[APP_ICON_PIXELS * 2];
    if (l->nicons < APPS_MAX && fat_fread(&f, so + 0x2040, ic, sizeof ic) == (int32_t)sizeof ic) {
        a->icon_slot = (uint8_t)l->nicons;
        untile(ic, l->icons + (uint32_t)l->nicons * APP_ICON_PIXELS);
        l->nicons++; a->has_icon = 1;
    }
}

static void add_3dsx(fat_t *fs, app_list_t *l, const char *dirpath, const fat_ent_t *fe)
{
    app_ent_t *a = add(l, APPK_3DSX);
    if (!a) return;
    stem(a->name, sizeof a->name, fe->name);
    scpy(a->path, sizeof a->path, dirpath); scat(a->path, sizeof a->path, "/"); scat(a->path, sizeof a->path, fe->name);
    a->size = fe->size;
    read_smdh(fs, fe, l, a);
    if (!a->name[0]) stem(a->name, sizeof a->name, fe->name);
}

static int open_dir(fat_t *fs, const char *path, fat_ent_t *e)
{
    int rc = fat_lookup(fs, path, e);
    if (rc != FAT_OK) return rc;
    return (e->attr & FAT_ATTR_DIR) ? FAT_OK : FAT_E_NOTDIR;
}

static void scan_tessera(fat_t *fs, app_list_t *l)
{
    fat_ent_t dir, e; fat_dir_t d;
    int rc = open_dir(fs, "/tessera/apps", &dir);
    if (rc == FAT_E_NOENT || rc == FAT_E_NOTDIR) return;                 /* nothing installed is not an error */
    if (rc != FAT_OK) { l->errors++; return; }
    fat_opendir(fs, &d, &dir);
    while ((rc = fat_readdir(&d, &e)) == 1) {
        if ((e.attr & (FAT_ATTR_DIR | FAT_ATTR_VOL)) || !ends_ci(e.name, ".elf")) continue;
        app_ent_t *a = add(l, APPK_TESSERA);
        if (!a) continue;
        stem(a->name, sizeof a->name, e.name);
        scpy(a->path, sizeof a->path, "/tessera/apps/"); scat(a->path, sizeof a->path, e.name);
        a->size = e.size;
    }
    if (rc < 0) l->errors++;
}

static void scan_3dsx(fat_t *fs, app_list_t *l)
{
    fat_ent_t dir, e, sub, f; fat_dir_t d, d2;
    int rc = open_dir(fs, "/3ds", &dir);
    if (rc == FAT_E_NOENT || rc == FAT_E_NOTDIR) return;
    if (rc != FAT_OK) { l->errors++; return; }
    fat_opendir(fs, &d, &dir);
    while ((rc = fat_readdir(&d, &e)) == 1) {
        if (is_dot(e.name) || (e.attr & FAT_ATTR_VOL)) continue;
        if (!(e.attr & FAT_ATTR_DIR)) { if (ends_ci(e.name, ".3dsx")) add_3dsx(fs, l, "/3ds", &e); continue; }
        char p[APP_PATH_MAX];
        scpy(p, sizeof p, "/3ds/"); scat(p, sizeof p, e.name);
        sub = e;
        if (slen(p) + 14 >= sizeof p) continue;                           /* path would not fit */
        fat_opendir(fs, &d2, &sub);
        int r2;
        while ((r2 = fat_readdir(&d2, &f)) == 1)                          /* one level: /3ds/<name>/<anything>.3dsx */
            if (!(f.attr & (FAT_ATTR_DIR | FAT_ATTR_VOL)) && ends_ci(f.name, ".3dsx") && slen(p) + 1 + slen(f.name) < sizeof p) add_3dsx(fs, l, p, &f);
        if (r2 < 0) l->errors++;
    }
    if (rc < 0) l->errors++;
}

/* finds `name` (case-insensitive) in the directory `parent` */
static int child(fat_t *fs, const fat_ent_t *parent, const char *name, fat_ent_t *out)
{
    fat_dir_t d; fat_ent_t e; int rc;
    fat_opendir(fs, &d, parent);
    while ((rc = fat_readdir(&d, &e)) == 1)
        if (ieq(e.name, name)) { *out = e; return FAT_OK; }
    return rc < 0 ? rc : FAT_E_NOENT;
}

static int hex8(const char *s, uint32_t *v)
{
    uint32_t r = 0;
    for (int i = 0; i < 8; i++) { int h = hexv(s[i]); if (h < 0) return 0; r = (r << 4) | (uint32_t)h; }
    if (s[8]) return 0;
    *v = r; return 1;
}

static void scan_titles(fat_t *fs, app_list_t *l)
{
    fat_ent_t root, id0, id1, title, hi, lo, content; fat_dir_t d0, d1, dh;
    int rc = open_dir(fs, "/Nintendo 3DS", &root);
    if (rc == FAT_E_NOENT || rc == FAT_E_NOTDIR) return;
    if (rc != FAT_OK) { l->errors++; return; }
    static const char *const his[2] = { "00040000", "00040002" };       /* applications, demos */
    fat_opendir(fs, &d0, &root);
    while ((rc = fat_readdir(&d0, &id0)) == 1) {
        if (is_dot(id0.name) || !(id0.attr & FAT_ATTR_DIR)) continue;
        fat_opendir(fs, &d1, &id0);
        int r1;
        while ((r1 = fat_readdir(&d1, &id1)) == 1) {
            if (is_dot(id1.name) || !(id1.attr & FAT_ATTR_DIR)) continue;
            if (child(fs, &id1, "title", &title) != FAT_OK) continue;
            for (int k = 0; k < 2; k++) {
                uint32_t hiv;
                if (child(fs, &title, his[k], &hi) != FAT_OK) continue;
                hex8(his[k], &hiv);
                fat_opendir(fs, &dh, &hi);
                int r3;
                while ((r3 = fat_readdir(&dh, &lo)) == 1) {
                    uint32_t lov;
                    if (!(lo.attr & FAT_ATTR_DIR) || !hex8(lo.name, &lov)) continue;
                    if (child(fs, &lo, "content", &content) != FAT_OK) continue;   /* a title without content is not installed */
                    int dup = 0;
                    for (uint32_t i = 0; i < l->n; i++) if (l->e[i].kind == APPK_TITLE && l->e[i].tid_hi == hiv && l->e[i].tid_lo == lov) dup = 1;
                    if (dup) continue;
                    app_ent_t *a = add(l, APPK_TITLE);
                    if (!a) continue;
                    a->tid_hi = hiv; a->tid_lo = lov;
                    scpy(a->name, sizeof a->name, "Title ");
                    scat(a->name, sizeof a->name, his[k]); scat(a->name, sizeof a->name, lo.name);
                    if (k == 1) scat(a->name, sizeof a->name, " (demo)");
                }
                if (r3 < 0) l->errors++;
            }
        }
        if (r1 < 0) l->errors++;
    }
    if (rc < 0) l->errors++;
}

static int cmp_ci(const char *a, const char *b)
{
    while (*a && lc(*a) == lc(*b)) { a++; b++; }
    return (int)(unsigned char)lc(*a) - (int)(unsigned char)lc(*b);
}

void apps_sort(app_list_t *l)
{
    for (uint32_t i = 1; i < l->n; i++) {
        app_ent_t t = l->e[i];
        uint32_t j = i;
        while (j > 0 && (l->e[j - 1].kind > t.kind || (l->e[j - 1].kind == t.kind && (l->e[j - 1].builtin < t.builtin || (l->e[j - 1].builtin == t.builtin && cmp_ci(l->e[j - 1].name, t.name) > 0))))) { l->e[j] = l->e[j - 1]; j--; }
        l->e[j] = t;
    }
}

int apps_scan(fat_t *fs, app_list_t *l)
{
    uint32_t e0 = l->errors;
    scan_tessera(fs, l);
    scan_3dsx(fs, l);
    scan_titles(fs, l);
    apps_sort(l);
    return (l->errors > e0 && l->n == 0) ? FAT_E_IO : 0;
}
