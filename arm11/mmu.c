/* Minimal ARM11 MMU: flat identity map of the whole 4 GiB as strongly-ordered, uncached sections (so MMIO and the
 * shared PXI memory need no cache care on this core), except virtual page 0, which maps our vector page (low vectors).
 * Sources: ARM1136/ARM11 MPCore TRM, ARM ARM v6 short-descriptor format with SCTLR.XP = 0 (v5 AP encoding).
 * UNVERIFIED on hardware: whole-4GiB identity map is harmless (unused regions are never touched). */
#include <stdint.h>

extern char vector_page[];
static uint32_t l1[4096] __attribute__((aligned(16384)));
static uint32_t l2[256]  __attribute__((aligned(1024)));

void mmu_init(void)
{
    uint32_t v;
    /* caches and MMU off while we build tables; clean+invalidate D, invalidate I, drain */
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(v));
    __asm__ volatile("mcr p15, 0, %0, c7, c14, 0" :: "r"(0) : "memory");   /* clean+invalidate entire D cache */
    v &= ~((1u << 0) | (1u << 2) | (1u << 12) | (1u << 13) | (1u << 23));   /* M C I V XP off */
    __asm__ volatile("mcr p15, 0, %0, c1, c0, 0" :: "r"(v) : "memory");
    __asm__ volatile("mcr p15, 0, %0, c7, c7, 0" :: "r"(0) : "memory");    /* invalidate I+D */

    for (uint32_t i = 0; i < 4096; i++)
        l1[i] = (i << 20) | (3u << 10) | 2u;           /* section, AP=11, domain 0, TEX/C/B = 0 (strongly ordered) */
    for (uint32_t i = 0; i < 256; i++)
        l2[i] = 0;
    l1[0x1FF] |= (1u << 3) | (1u << 2);            /* AXIWRAM section: C+B set so code can use the I-cache; D-cache stays off */
    l2[0] = ((uint32_t)(uintptr_t)vector_page & 0xFFFFF000u) | 0xFF0u | 2u;   /* small page, AP0-3 = 11 */
    l1[0] = ((uint32_t)(uintptr_t)l2 & 0xFFFFFC00u) | 1u;                    /* coarse table, domain 0 */

    __asm__ volatile("mcr p15, 0, %0, c7, c10, 4" :: "r"(0) : "memory");   /* drain write buffer */
    __asm__ volatile("mcr p15, 0, %0, c2, c0, 0" :: "r"((uint32_t)(uintptr_t)l1));   /* TTBR0 */
    __asm__ volatile("mcr p15, 0, %0, c2, c0, 2" :: "r"(0));                          /* TTBCR = 0 */
    __asm__ volatile("mcr p15, 0, %0, c3, c0, 0" :: "r"(3u));                         /* DACR: domain 0 manager */
    __asm__ volatile("mcr p15, 0, %0, c8, c7, 0" :: "r"(0) : "memory");               /* invalidate TLBs */
    v |= (1u << 0) | (1u << 12);                                                      /* MMU on, I-cache on, low vectors */
    __asm__ volatile("mcr p15, 0, %0, c1, c0, 0" :: "r"(v) : "memory");
    __asm__ volatile("mcr p15, 0, %0, c7, c5, 4" :: "r"(0) : "memory");               /* prefetch flush */
}
