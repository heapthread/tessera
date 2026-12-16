/* Host test: page table descriptor bit layout (ARMv6 short descriptors, XP=1) against hand-computed values. */
#include <stdio.h>
#include "vmdesc.h"
static int bad;
#define EXPECT(got, want, what) do { if ((got) != (want)) { printf("FAIL %s: got %08X want %08X\n", what, (unsigned)(got), (unsigned)(want)); bad = 1; } } while (0)
int main(void)
{
    /* page: base | XN | 2 | B<<2 | C<<3 | AP<<4 | TEX<<6 | APX<<9 */
    EXPECT(vm_page_desc(0x24001000, VM_K_RW),   0x24001000u | 1 | 2 | (1u << 4),              "K_RW");
    EXPECT(vm_page_desc(0x24001000, VM_K_RO),   0x24001000u | 1 | 2 | (1u << 4) | (1u << 9),  "K_RO");
    EXPECT(vm_page_desc(0x24001000, VM_K_RX),   0x24001000u | 2 | 4 | 8 | (1u << 4) | (1u << 9), "K_RX");
    EXPECT(vm_page_desc(0x24001000, VM_K_RW_C), 0x24001000u | 1 | 2 | 4 | 8 | (1u << 4),     "K_RW_C");
    EXPECT(vm_page_desc(0x24001000, VM_U_RW_C), 0x24001000u | 1 | 2 | 4 | 8 | (3u << 4),     "U_RW_C");
    EXPECT(vm_page_desc(0x24001000, VM_U_RW),   0x24001000u | 1 | 2 | (3u << 4),              "U_RW");
    EXPECT(vm_page_desc(0x24001000, VM_U_RX),   0x24001000u | 2 | 4 | 8 | (2u << 4) | (1u << 9), "U_RX");
    EXPECT(vm_page_desc(0x24001000, VM_K_RW_WC), 0x24001000u | 1 | 2 | (1u << 4) | (1u << 6), "K_RW_WC");
    EXPECT(vm_section_desc(0x18000000, VM_K_RW_WC), 0x18000000u | 2 | (1u << 4) | (1u << 10) | (1u << 12), "sec K_RW_WC");
    EXPECT(vm_page_desc(0x24001000, VM_U_RO),   0x24001000u | 1 | 2 | 4 | 8 | (2u << 4) | (1u << 9), "U_RO");
    EXPECT(vm_page_desc(0x24001000, VM_NONE), 0u, "NONE");
    /* section: base | 2 | B<<2 | C<<3 | XN<<4 | AP<<10 | TEX<<12 | APX<<15 */
    EXPECT(vm_section_desc(0x10100000, VM_K_RW), 0x10100000u | 2 | (1u << 4) | (1u << 10), "sec K_RW");
    EXPECT(vm_coarse_desc(0x1FF8C400), 0x1FF8C400u | 1, "coarse");
    /* user pages are never executable except U_RX; kernel pages never user accessible */
    for (int p = VM_K_RW; p <= VM_U_RX; p++) {
        vm_attr_t a; vm_attr((vm_prot_t)p, &a);
        int user = a.ap >= 2, exec = !a.xn;
        if (p == VM_U_RX) { if (!(user && exec && a.apx)) { puts("FAIL U_RX flags"); bad = 1; } }
        else if (exec && p != VM_K_RX) { puts("FAIL unexpected exec"); bad = 1; }
        if (p <= VM_K_RW_C && user) { puts("FAIL kernel page user accessible"); bad = 1; }
        if (p == VM_U_RX && !a.apx) { puts("FAIL U_RX writable"); bad = 1; }
    }
    if (!bad) puts("vmdesc_test: OK");
    return bad;
}
