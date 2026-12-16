/* ELF32 validation and relocation for Tessera user apps (M6). Pure logic (no hardware, no libc), host-tested by tests/elf_test.c.
 * Accepted: ET_DYN (position independent), little endian, EM_ARM, EABI5, soft float, 1..ELF_MAX_SEG PT_LOAD segments that never
 * share a 4 KiB page and are never writable and executable at once, entry in an executable segment (ARM state), and a dynamic
 * section that only holds DT_REL relocations of type R_ARM_RELATIVE that hit writable segments. Everything else is rejected, so a
 * malformed or hostile file can only produce an error code. Addresses in the file are offsets from the load base. */
#ifndef TESSERA_ELF_H
#define TESSERA_ELF_H
#include <stdint.h>

#define ELF_MAX_SEG 6
#define ELF_HDR_BYTES 1024u       /* the caller reads this many bytes (or the whole file) from offset 0 */
#define ELF_PF_X 1u
#define ELF_PF_W 2u
#define ELF_PF_R 4u

enum {
    ELF_OK = 0,
    ELF_E_SHORT = -1,     /* file or header buffer too small */
    ELF_E_MAGIC = -2,
    ELF_E_CLASS = -3,     /* not 32-bit little endian ELF version 1 */
    ELF_E_TYPE = -4,      /* not ET_DYN: apps must be position independent */
    ELF_E_MACHINE = -5,   /* not ARM / EABI5 / soft float */
    ELF_E_PHDR = -6,      /* program header table unusable */
    ELF_E_SEG = -7,       /* bad PT_LOAD (size, range, overlap, W+X, page sharing) */
    ELF_E_UNSUPPORTED = -8, /* TLS, interpreter, ... */
    ELF_E_ENTRY = -9,
    ELF_E_TOOBIG = -10,
    ELF_E_DYN = -11,      /* dynamic section unusable or uses unsupported tags */
    ELF_E_RELOC = -12     /* relocation type not supported or target not in a writable segment */
};

typedef struct { uint32_t off, filesz, vaddr, memsz, flags; } elf_seg_t;
typedef struct {
    uint32_t entry;                 /* offset from base */
    uint32_t nseg;
    uint32_t span;                  /* bytes from base to the end of the last segment, rounded up to 4 KiB */
    uint32_t dyn_vaddr, dyn_size;   /* PT_DYNAMIC, 0 if none */
    elf_seg_t seg[ELF_MAX_SEG];
} elf_info_t;

/* hdr: first hdr_len bytes of the file; file_size: whole file; max_span: largest acceptable footprint in bytes. */
int elf_parse(const uint8_t *hdr, uint32_t hdr_len, uint32_t file_size, uint32_t max_span, elf_info_t *out);
/* image: the loaded segments at memory address `mem` (4-aligned), whose runtime address is `base` (4 KiB aligned). Applies R_ARM_RELATIVE. */
int elf_reloc(uint8_t *mem, uint32_t base, const elf_info_t *info);
const char *elf_strerror(int rc);
#endif
