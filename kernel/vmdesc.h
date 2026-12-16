/* ARMv6 short-descriptor page table entries with SCTLR.XP = 1 (v6 format: XN, APX, TEX remap off).
 * Source: ARM Architecture Reference Manual ARMv6 (DDI0100I) B4.7 "Memory access control" / B4.9 first/second level descriptors,
 * ARM1136/ARM11 MPCore TRM (XP, C1 control register). Pure functions so the bit layout is host-tested (tests/vmdesc_test.c).
 *   section:  [1:0]=10 B=2 C=3 XN=4 domain=8:5 AP=11:10 TEX=14:12 APX=15 S=16 nG=17 base=31:20
 *   coarse:   [1:0]=01 domain=8:5 base=31:10
 *   small pg: XN=0 [1]=1 B=2 C=3 AP=5:4 TEX=8:6 APX=9 S=10 nG=11 base=31:12
 * AP/APX: (AP=1,APX=0) priv RW, user none; (1,1) priv RO, user none; (3,0) RW/RW; (2,1) RO/RO.
 * Memory types used: TEX=0 C=0 B=0 strongly ordered (everything verified on hardware so far); TEX=0 C=1 B=1 write-back cached. */
#ifndef TESSERA_VMDESC_H
#define TESSERA_VMDESC_H
#include <stdint.h>

typedef enum {
    VM_NONE = 0,   /* unmapped (guard) */
    VM_K_RW,       /* kernel RW, no exec, strongly ordered (MMIO, shared memory, kernel data) */
    VM_K_RO,       /* kernel RO, no exec, strongly ordered (rodata) */
    VM_K_RX,       /* kernel RO + exec, cached (text, vectors) */
    VM_K_RW_C,     /* kernel RW, no exec, write-back cached (pool memory) */
    VM_U_RW_C,     /* user RW, no exec, write-back cached (user stacks/heap) */
    VM_U_RW,       /* user RW, no exec, strongly ordered (user data section) */
    VM_U_RX,       /* user RO + exec, cached (user text) */
    VM_K_RW_WC,    /* kernel RW, no exec, Normal non-cacheable (TEX=001 C=0 B=0): bufferable, writes merge; framebuffers (M5) */
    VM_U_RO        /* user RO, no exec, write-back cached (read-only data of loaded apps, M6) */
} vm_prot_t;

typedef struct { uint8_t ap, apx, xn, tex, c, b; } vm_attr_t;

static inline int vm_attr(vm_prot_t p, vm_attr_t *a)
{
    switch (p) {
    case VM_K_RW:   *a = (vm_attr_t){ 1, 0, 1, 0, 0, 0 }; return 1;
    case VM_K_RO:   *a = (vm_attr_t){ 1, 1, 1, 0, 0, 0 }; return 1;
    case VM_K_RX:   *a = (vm_attr_t){ 1, 1, 0, 0, 1, 1 }; return 1;
    case VM_K_RW_C: *a = (vm_attr_t){ 1, 0, 1, 0, 1, 1 }; return 1;
    case VM_U_RW_C: *a = (vm_attr_t){ 3, 0, 1, 0, 1, 1 }; return 1;
    case VM_U_RW:   *a = (vm_attr_t){ 3, 0, 1, 0, 0, 0 }; return 1;
    case VM_U_RX:   *a = (vm_attr_t){ 2, 1, 0, 0, 1, 1 }; return 1;
    case VM_K_RW_WC:*a = (vm_attr_t){ 1, 0, 1, 1, 0, 0 }; return 1;
    case VM_U_RO:   *a = (vm_attr_t){ 2, 1, 1, 0, 1, 1 }; return 1;
    default: return 0;
    }
}

static inline uint32_t vm_page_desc(uint32_t pa, vm_prot_t p)
{
    vm_attr_t a;
    if (!vm_attr(p, &a)) return 0;
    return (pa & 0xFFFFF000u) | a.xn | 2u | ((uint32_t)a.b << 2) | ((uint32_t)a.c << 3) | ((uint32_t)a.ap << 4) |
           ((uint32_t)a.tex << 6) | ((uint32_t)a.apx << 9);
}

static inline uint32_t vm_section_desc(uint32_t pa, vm_prot_t p)
{
    vm_attr_t a;
    if (!vm_attr(p, &a)) return 0;
    return (pa & 0xFFF00000u) | 2u | ((uint32_t)a.b << 2) | ((uint32_t)a.c << 3) | ((uint32_t)a.xn << 4) |
           ((uint32_t)a.ap << 10) | ((uint32_t)a.tex << 12) | ((uint32_t)a.apx << 15);
}

static inline uint32_t vm_coarse_desc(uint32_t table_pa) { return (table_pa & 0xFFFFFC00u) | 1u; }

#endif
