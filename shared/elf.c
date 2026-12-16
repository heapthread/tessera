#include "elf.h"

static uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint32_t pg_down(uint32_t v) { return v & ~0xFFFu; }

const char *elf_strerror(int rc)
{
    switch (rc) {
    case ELF_OK:            return "ok";
    case ELF_E_SHORT:       return "file too short";
    case ELF_E_MAGIC:       return "not an ELF file";
    case ELF_E_CLASS:       return "not 32-bit little endian";
    case ELF_E_TYPE:        return "not position independent";
    case ELF_E_MACHINE:     return "not ARM EABI5 soft-float";
    case ELF_E_PHDR:        return "bad program headers";
    case ELF_E_SEG:         return "bad load segment";
    case ELF_E_UNSUPPORTED: return "unsupported segment type";
    case ELF_E_ENTRY:       return "bad entry point";
    case ELF_E_TOOBIG:      return "app too big";
    case ELF_E_DYN:         return "bad dynamic section";
    case ELF_E_RELOC:       return "unsupported relocation";
    default:                return "elf error";
    }
}

int elf_parse(const uint8_t *h, uint32_t hl, uint32_t fsize, uint32_t max_span, elf_info_t *o)
{
    if (hl < 52 || fsize < 52) return ELF_E_SHORT;
    if (h[0] != 0x7F || h[1] != 'E' || h[2] != 'L' || h[3] != 'F') return ELF_E_MAGIC;
    if (h[4] != 1 || h[5] != 1 || h[6] != 1) return ELF_E_CLASS;
    if (rd16(h + 16) != 3) return ELF_E_TYPE;
    if (rd16(h + 18) != 40 || rd32(h + 20) != 1) return ELF_E_MACHINE;
    uint32_t flags = rd32(h + 36);
    if ((flags >> 24) != 5u || (flags & 0x400u)) return ELF_E_MACHINE;       /* EABI version 5, not hard float */
    if (rd16(h + 40) != 52 || rd16(h + 42) != 32) return ELF_E_PHDR;
    uint32_t phoff = rd32(h + 28), phnum = rd16(h + 44), entry = rd32(h + 24);
    if (phnum == 0 || phnum > 16 || phoff > hl || phnum * 32u > hl - phoff) return ELF_E_PHDR;

    o->nseg = 0; o->span = 0; o->dyn_vaddr = o->dyn_size = 0; o->entry = entry;
    uint32_t end = 0;
    for (uint32_t i = 0; i < phnum; i++) {
        const uint8_t *p = h + phoff + i * 32u;
        uint32_t type = rd32(p), off = rd32(p + 4), va = rd32(p + 8), fsz = rd32(p + 16), msz = rd32(p + 20), fl = rd32(p + 24);
        if (type == 1) {                                                       /* PT_LOAD */
            if (o->nseg >= ELF_MAX_SEG) return ELF_E_SEG;
            if (msz == 0 || fsz > msz) return ELF_E_SEG;
            if (off > fsize || fsz > fsize - off) return ELF_E_SEG;
            if (va > max_span || msz > max_span - va) return ELF_E_TOOBIG;
            if ((fl & ELF_PF_W) && (fl & ELF_PF_X)) return ELF_E_SEG;          /* W^X */
            if (va & 3u) return ELF_E_SEG;
            o->seg[o->nseg++] = (elf_seg_t){ off, fsz, va, msz, fl };
            if (va + msz > end) end = va + msz;
        } else if (type == 2) {                                                /* PT_DYNAMIC */
            if (o->dyn_size) return ELF_E_DYN;
            o->dyn_vaddr = va; o->dyn_size = msz;
        } else if (type == 3 || type == 7) return ELF_E_UNSUPPORTED;           /* PT_INTERP, PT_TLS */
    }
    if (o->nseg == 0) return ELF_E_SEG;
    /* pages are the unit of protection: no two segments may touch the same page */
    for (uint32_t a = 0; a < o->nseg; a++)
        for (uint32_t b = a + 1; b < o->nseg; b++) {
            uint32_t a0 = pg_down(o->seg[a].vaddr), a1 = pg_down(o->seg[a].vaddr + o->seg[a].memsz - 1u);
            uint32_t b0 = pg_down(o->seg[b].vaddr), b1 = pg_down(o->seg[b].vaddr + o->seg[b].memsz - 1u);
            if (a0 <= b1 && b0 <= a1) return ELF_E_SEG;
        }
    o->span = (end + 0xFFFu) & ~0xFFFu;
    if (o->span > max_span) return ELF_E_TOOBIG;
    int ok = 0;
    if (entry & 3u) return ELF_E_ENTRY;                                        /* ARM state only (bit 0 = Thumb) */
    for (uint32_t i = 0; i < o->nseg; i++)
        if ((o->seg[i].flags & ELF_PF_X) && entry >= o->seg[i].vaddr && entry - o->seg[i].vaddr < o->seg[i].filesz) ok = 1;
    if (!ok) return ELF_E_ENTRY;
    if (o->dyn_size && (o->dyn_vaddr > o->span || o->dyn_size > o->span - o->dyn_vaddr || (o->dyn_vaddr & 3u))) return ELF_E_DYN;
    return ELF_OK;
}

static int in_writable(const elf_info_t *in, uint32_t off)
{
    for (uint32_t i = 0; i < in->nseg; i++)
        if ((in->seg[i].flags & ELF_PF_W) && off >= in->seg[i].vaddr && off - in->seg[i].vaddr < in->seg[i].memsz) return 1;
    return 0;
}

int elf_reloc(uint8_t *mem, uint32_t base, const elf_info_t *in)
{
    uint32_t rel = 0, relsz = 0, relent = 8; int have_rel = 0;
    if (!in->dyn_size) return ELF_OK;
    for (uint32_t i = 0; i + 8 <= in->dyn_size; i += 8) {
        uint32_t tag = rd32(mem + in->dyn_vaddr + i), val = rd32(mem + in->dyn_vaddr + i + 4);
        if (tag == 0) break;
        switch (tag) {
        case 17: rel = val; have_rel = 1; break;                               /* DT_REL */
        case 18: relsz = val; break;                                           /* DT_RELSZ */
        case 19: relent = val; break;                                          /* DT_RELENT */
        case 1: case 7: case 22: case 23: case 12: case 25: return ELF_E_DYN;  /* NEEDED, RELA, TEXTREL, JMPREL, INIT, INIT_ARRAY */
        default: break;                                                        /* HASH, SYMTAB, STRTAB, FLAGS_1, RELCOUNT ... are not used */
        }
    }
    if (!have_rel) return relsz ? ELF_E_DYN : ELF_OK;
    if (relent != 8 || (relsz & 7u) || rel > in->span || relsz > in->span - rel || (rel & 3u)) return ELF_E_DYN;
    for (uint32_t i = 0; i < relsz; i += 8) {
        uint32_t off = rd32(mem + rel + i), info = rd32(mem + rel + i + 4);
        uint32_t type = info & 0xFFu;
        if (type == 0) continue;                                               /* R_ARM_NONE */
        if (type != 23 || (info >> 8) != 0) return ELF_E_RELOC;               /* only R_ARM_RELATIVE against no symbol */
        if ((off & 3u) || off > in->span - 4u || !in_writable(in, off)) return ELF_E_RELOC;
        uint32_t *w = (uint32_t *)(void *)(mem + off);
        *w += base;
    }
    return ELF_OK;
}
