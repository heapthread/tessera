/* Host test for shared/elf.c (parser + relocator) and kernel/appout.c (app output ring). Usage: elf_test build/apps/hello.elf build/apps/testapp.elf */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "elf.h"
#include "../kernel/app.h"

static int bad;
#define CHECK(c, what) do { if (!(c)) { printf("FAIL %s (line %d)\n", what, __LINE__); bad = 1; } } while (0)
#define EXPECT_RC(got, want, what) do { int g_ = (got); if (g_ != (want)) { printf("FAIL %s: got %d (%s) want %d\n", what, g_, elf_strerror(g_), (want)); bad = 1; } } while (0)

static uint8_t *slurp(const char *path, uint32_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) { printf("cannot open %s\n", path); exit(2); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)sz + 8);
    if (fread(b, 1, (size_t)sz, f) != (size_t)sz) exit(2);
    fclose(f); *n = (uint32_t)sz;
    return b;
}
static void w32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void w16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static uint32_t r32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

static int parse(const uint8_t *f, uint32_t n, elf_info_t *in) { return elf_parse(f, n < ELF_HDR_BYTES ? n : ELF_HDR_BYTES, n, APP_MAX_SPAN, in); }

static void load(const uint8_t *f, const elf_info_t *in, uint8_t *mem)
{
    memset(mem, 0, in->span);
    for (uint32_t i = 0; i < in->nseg; i++) memcpy(mem + in->seg[i].vaddr, f + in->seg[i].off, in->seg[i].filesz);
}

static void test_good(const char *path)
{
    uint32_t n; uint8_t *f = slurp(path, &n);
    elf_info_t in;
    EXPECT_RC(parse(f, n, &in), ELF_OK, "parse good");
    CHECK(in.nseg == 3 && in.span == 0x3000, "three page aligned segments");
    CHECK((in.seg[0].flags & 7) == (ELF_PF_R | ELF_PF_X) && (in.seg[1].flags & 7) == ELF_PF_R && (in.seg[2].flags & 7) == (ELF_PF_R | ELF_PF_W), "segment flags");
    uint8_t *mem = aligned_alloc(4096, in.span);
    load(f, &in, mem);
    uint32_t snap[0x3000 / 4]; memcpy(snap, mem, in.span);
    EXPECT_RC(elf_reloc(mem, 0x25000000u, &in), ELF_OK, "reloc");
    uint32_t changed = 0;
    for (uint32_t i = 0; i < in.span / 4; i++) {
        uint32_t now = r32(mem + 4 * i);
        if (now != snap[i]) { changed++; CHECK(now - snap[i] == 0x25000000u, "relocated word moved by exactly the base"); CHECK(4 * i >= in.seg[2].vaddr, "only writable data changes"); }
    }
    CHECK(changed >= 3, "some pointers were relocated");
    free(mem); free(f);
}

static void test_bad(const char *path)
{
    uint32_t n; uint8_t *f = slurp(path, &n), *g = malloc(n + 8);
    elf_info_t in;
    uint32_t ph = r32(f + 28);
#define MUT(stmt, want, what) do { memcpy(g, f, n); stmt; EXPECT_RC(parse(g, n, &in), want, what); } while (0)
    MUT(g[0] = 0, ELF_E_MAGIC, "magic");
    MUT(g[4] = 2, ELF_E_CLASS, "class 64");
    MUT(g[5] = 2, ELF_E_CLASS, "big endian");
    MUT(w16(g + 16, 2), ELF_E_TYPE, "ET_EXEC");
    MUT(w16(g + 18, 3), ELF_E_MACHINE, "x86");
    MUT(w32(g + 36, 0x05000400), ELF_E_MACHINE, "hard float");
    MUT(w32(g + 36, 0), ELF_E_MACHINE, "no eabi");
    MUT(w16(g + 44, 0), ELF_E_PHDR, "no phdrs");
    MUT(w16(g + 44, 200), ELF_E_PHDR, "too many phdrs");
    MUT(w32(g + 28, 0xFFFFFFF0u), ELF_E_PHDR, "phoff wraps");
    MUT(w32(g + 24, r32(f + 24) | 1), ELF_E_ENTRY, "thumb entry");
    MUT(w32(g + 24, 0x1000), ELF_E_ENTRY, "entry in rodata");
    MUT(w32(g + 24, 0x40000), ELF_E_ENTRY, "entry outside");
    MUT(w32(g + ph + 24, 7), ELF_E_SEG, "W+X segment");              /* first PT_LOAD flags = RWX */
    MUT(w32(g + ph + 16, 0x2000000), ELF_E_SEG, "filesz > memsz");
    MUT(w32(g + ph + 4, n), ELF_E_SEG, "offset at end of file");
    MUT(w32(g + ph + 4, 0xFFFFFFF0u), ELF_E_SEG, "offset wraps");
    MUT(w32(g + ph + 20, 0xFFFFFFF0u), ELF_E_TOOBIG, "memsz huge");
    MUT(w32(g + ph + 8, 0xFFFFFFF0u), ELF_E_TOOBIG, "vaddr huge");
    MUT(w32(g + ph + 8 + 32, r32(f + ph + 8) + 0x10), ELF_E_SEG, "segments share a page");
    MUT(w32(g + ph, 7), ELF_E_UNSUPPORTED, "PT_TLS");
    MUT(w32(g + ph, 3), ELF_E_UNSUPPORTED, "PT_INTERP");
    MUT(w32(g + ph + 8, 2), ELF_E_SEG, "unaligned vaddr");
    EXPECT_RC(elf_parse(f, 20, n, APP_MAX_SPAN, &in), ELF_E_SHORT, "short header");
    EXPECT_RC(elf_parse(f, ELF_HDR_BYTES, n, 0x2000, &in), ELF_E_TOOBIG, "span limit");
    EXPECT_RC(elf_parse(f, 100, n, APP_MAX_SPAN, &in), ELF_E_PHDR, "phdrs beyond buffer");
    /* relocation checks */
    EXPECT_RC(parse(f, n, &in), ELF_OK, "parse for reloc tests");
    uint8_t *mem = aligned_alloc(4096, in.span);
    uint32_t rel = 0, relsz = 0, relpos = 0, szpos = 0;
    load(f, &in, mem);
    for (uint32_t i = 0; i + 8 <= in.dyn_size; i += 8) {
        uint32_t tag = r32(mem + in.dyn_vaddr + i);
        if (tag == 17) { rel = r32(mem + in.dyn_vaddr + i + 4); relpos = in.dyn_vaddr + i + 4; }
        if (tag == 18) { relsz = r32(mem + in.dyn_vaddr + i + 4); szpos = in.dyn_vaddr + i + 4; }
    }
    CHECK(rel && relsz >= 8, "found DT_REL");
    load(f, &in, mem); w32(mem + rel + 4, 2 | (5u << 8)); EXPECT_RC(elf_reloc(mem, 0x1000, &in), ELF_E_RELOC, "symbol relocation rejected");
    load(f, &in, mem); w32(mem + rel + 4, 3);                EXPECT_RC(elf_reloc(mem, 0x1000, &in), ELF_E_RELOC, "other relocation type rejected");
    load(f, &in, mem); w32(mem + rel, 0);                    EXPECT_RC(elf_reloc(mem, 0x1000, &in), ELF_E_RELOC, "relocation into text rejected");
    load(f, &in, mem); w32(mem + rel, in.span - 2);          EXPECT_RC(elf_reloc(mem, 0x1000, &in), ELF_E_RELOC, "relocation past the image rejected");
    load(f, &in, mem); w32(mem + rel, in.seg[2].vaddr + 1);  EXPECT_RC(elf_reloc(mem, 0x1000, &in), ELF_E_RELOC, "unaligned relocation rejected");
    load(f, &in, mem); w32(mem + relpos, in.span - 4);       EXPECT_RC(elf_reloc(mem, 0x1000, &in), ELF_E_DYN, "table beyond image rejected");
    load(f, &in, mem); w32(mem + szpos, 0xFFFFFFFFu);        EXPECT_RC(elf_reloc(mem, 0x1000, &in), ELF_E_DYN, "huge table rejected");
    load(f, &in, mem); w32(mem + szpos, 12);                 EXPECT_RC(elf_reloc(mem, 0x1000, &in), ELF_E_DYN, "odd table size rejected");
    load(f, &in, mem); w32(mem + in.dyn_vaddr, 1);           EXPECT_RC(elf_reloc(mem, 0x1000, &in), ELF_E_DYN, "DT_NEEDED rejected");
    free(mem); free(f); free(g);
}

static void test_out(void)
{
    char l[8][20];
    app_out_reset();
    CHECK(app_out_lines(&l[0][0], 8, 20) == 0, "empty");
    app_out_write("one\ntwo\r\nthree", 14);
    uint32_t n = app_out_lines(&l[0][0], 8, 20);
    CHECK(n == 3 && !strcmp(l[0], "one") && !strcmp(l[1], "two") && !strcmp(l[2], "three"), "three lines");
    app_out_write("\n", 1);
    n = app_out_lines(&l[0][0], 8, 20);
    CHECK(n == 3 && !strcmp(l[2], "three"), "trailing newline");
    n = app_out_lines(&l[0][0], 2, 20);
    CHECK(n == 2 && !strcmp(l[0], "two") && !strcmp(l[1], "three"), "only the newest lines");
    app_out_write("a very long line that does not fit\n\n\x01x\n", 39);
    char s8[8][8];
    n = app_out_lines(&s8[0][0], 4, 8);
    CHECK(n == 4 && !strcmp(s8[3], "?x") && s8[2][0] == 0 && !strcmp(s8[1], "a very "), "truncation, empty line, control char");
    uint32_t g0 = app_out_gen(); app_out_write("x", 1); CHECK(app_out_gen() != g0, "generation");
    for (int i = 0; i < 400; i++) app_out_write("0123456789\n", 11);   /* wraps the 2 KiB ring several times */
    n = app_out_lines(&l[0][0], 8, 20);
    CHECK(n == 8 && !strcmp(l[0], "0123456789") && !strcmp(l[7], "0123456789"), "ring wrap");
}

int main(int argc, char **argv)
{
    if (argc < 3) { puts("usage: elf_test hello.elf testapp.elf"); return 2; }
    test_good(argv[1]); test_good(argv[2]);
    test_bad(argv[2]);
    test_out();
    if (!bad) puts("elf_test: OK");
    return bad;
}
