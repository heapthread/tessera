/* ARM11 virtual memory: one address space, VA == PA (identity), permissions at 4 KiB granularity where it matters.
 * Memory model (docs/kernel.md): MMIO/VRAM/FCRAM = strongly ordered kernel-only sections (as in M1-M3, verified on hardware);
 * kernel image = per-page RX/RO/RW with XN on all data; user sections of the image (.utext/.udata) user accessible;
 * page pool (thread stacks) = write-back cached, per-page protection; everything else unmapped (faults).
 * VA 0 holds the exception vector page (kernel only), so NULL dereferences fault from user mode. */
#ifndef TESSERA_VM_H
#define TESSERA_VM_H
#include <stdint.h>
#include "vmdesc.h"

typedef struct {
    struct { uint32_t base, nsec; } sec[4];     /* 1 MiB strongly ordered kernel RW sections */
    uint32_t so_base, so_end;                   /* strongly ordered kernel RW pages in the image's section */
    uint32_t pool_base, pool_pages;             /* cached page pool, multiple of 256 pages, 1 MiB aligned */
} vm_plat_t;

void vm_map_section(uint32_t pa);               /* map one more 1 MiB strongly ordered kernel section (e.g. a framebuffer) before vm_init */
void vm_init(const vm_plat_t *p, int dcache);   /* builds tables, turns MMU (+ I-cache, optionally D-cache) on. Returns with MMU on. */
void vm_prot_pool(uint32_t pa, uint32_t npages, vm_prot_t p);   /* change protection of pool pages (updates TLB) */
int  vm_in_guard(uint32_t addr);                /* 1 if addr is an unmapped page inside the pool */
int  vm_dcache_on(void);
/* M6: 1 if every byte of [addr, addr+len) is mapped and user accessible (readable, or readable and writable when write != 0). Looks at the
 * real page table descriptors, so it answers exactly what the MMU would do for a user-mode access. Only pool and image pages can qualify. */
int  vm_user_ok(uint32_t addr, uint32_t len, int write);
/* After writing code into memory: clean the D-cache, invalidate the I-cache and branch predictor. */
void vm_code_sync(void);
/* Retype the plain 1 MiB sections covering [pa, pa+len) (framebuffers) as write-combining (wc=1) or strongly ordered (wc=0).
 * Drains the write buffer first and flushes the TLB after. Sections that are not plain kernel sections are left alone. */
void vm_fb_type(uint32_t pa, uint32_t len, int wc);

/* fault status helpers (ARMv6 DFSR/IFSR[3:0]): 0x1 alignment, 0x5/0x7 section/page translation, 0xD/0xF section/page permission */
#define FSR_TRANS_SEC  0x5u
#define FSR_TRANS_PAGE 0x7u
#define FSR_PERM_SEC   0xDu
#define FSR_PERM_PAGE  0xFu

#endif
