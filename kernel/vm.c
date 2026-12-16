#include "vm.h"
#include "palloc.h"
#include <stddef.h>

extern char __text_start[], __text_end[], __vectors_start[], __vectors_end[], __utext_start[], __utext_end[],
            __ro_start[], __ro_end[], __udata_start[], __udata_end[], __data_start[], __kimg_end[];
extern char vector_page[];

#define POOL_MAX_SEC (PA_MAX_PAGES / 256u)
static uint32_t l1[4096]                    __attribute__((aligned(16384)));
static uint32_t l2_vec[256]                 __attribute__((aligned(1024)));
static uint32_t l2_img[256]                 __attribute__((aligned(1024)));
static uint32_t l2_pool[POOL_MAX_SEC * 256] __attribute__((aligned(1024)));
static uint32_t pool_base, pool_pages;
static int dcache;

static uint32_t pa_of(const void *p) { return (uint32_t)(uintptr_t)p; }

void vm_map_section(uint32_t pa)
{
    uint32_t i = pa >> 20;
    if (!l1[i]) l1[i] = vm_section_desc(pa, VM_K_RW);
}

static void img_range(uint32_t s, uint32_t e, vm_prot_t p)
{
    for (uint32_t a = s & ~(PAGE_SIZE - 1u); a < e; a += PAGE_SIZE)
        l2_img[(a >> 12) & 255u] = vm_page_desc(a, p);
}

static inline void tlb_flush(void)
{
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 4" :: "r"(0) : "memory");   /* drain write buffer */
    __asm__ volatile("mcr p15, 0, %0, c8, c7, 0" :: "r"(0) : "memory");    /* invalidate unified TLB */
    __asm__ volatile("mcr p15, 0, %0, c7, c5, 4" :: "r"(0) : "memory");    /* prefetch flush */
}

void vm_init(const vm_plat_t *p, int use_dcache)
{
    uint32_t v;
    dcache = use_dcache;
    pool_base = p->pool_base; pool_pages = p->pool_pages;

    /* MMU and caches off while the tables are built: clean+invalidate D, invalidate I+D (sequence verified on hardware in M1) */
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(v));
    __asm__ volatile("mcr p15, 0, %0, c7, c14, 0" :: "r"(0) : "memory");
    v &= ~((1u << 0) | (1u << 2) | (1u << 12) | (1u << 13) | (1u << 23));   /* M C I V XP off */
    __asm__ volatile("mcr p15, 0, %0, c1, c0, 0" :: "r"(v) : "memory");
    __asm__ volatile("mcr p15, 0, %0, c7, c7, 0" :: "r"(0) : "memory");

    /* L1 entries set earlier by vm_map_section are kept; everything else starts as a fault */
    for (uint32_t r = 0; r < 4; r++)
        for (uint32_t s = 0; s < p->sec[r].nsec; s++) vm_map_section(p->sec[r].base + (s << 20));

    /* vector page at VA 0 */
    for (uint32_t i = 0; i < 256; i++) l2_vec[i] = 0;
    l2_vec[0] = vm_page_desc(pa_of(vector_page), VM_K_RX);
    l1[0] = vm_coarse_desc(pa_of(l2_vec));

    /* kernel image: per-page permissions from the linker script's page-aligned sections */
    for (uint32_t i = 0; i < 256; i++) l2_img[i] = 0;
    uint32_t sec = pa_of(__text_start) >> 20;
    img_range(pa_of(__text_start),    pa_of(__text_end),    VM_K_RX);
    img_range(pa_of(__vectors_start), pa_of(__vectors_end), VM_K_RX);
    img_range(pa_of(__utext_start),   pa_of(__utext_end),   VM_U_RX);
    img_range(pa_of(__ro_start),      pa_of(__ro_end),      VM_K_RO);
    img_range(pa_of(__udata_start),   pa_of(__udata_end),   VM_U_RW);
    img_range(pa_of(__data_start),    pa_of(__kimg_end),    VM_K_RW);       /* .data + .bss */
    img_range(p->so_base, p->so_end, VM_K_RW);
    l1[sec] = vm_coarse_desc(pa_of(l2_img));

    /* page pool: cached kernel RW by default, per-page changes via vm_prot_pool */
    uint32_t nsec = pool_pages >> 8;
    for (uint32_t s = 0; s < nsec; s++) {
        uint32_t *t = &l2_pool[s * 256], base = pool_base + (s << 20);
        for (uint32_t i = 0; i < 256; i++) t[i] = vm_page_desc(base + (i << 12), VM_K_RW_C);
        l1[base >> 20] = vm_coarse_desc(pa_of(t));
    }

    __asm__ volatile("mcr p15, 0, %0, c7, c10, 4" :: "r"(0) : "memory");
    __asm__ volatile("mcr p15, 0, %0, c2, c0, 0" :: "r"(pa_of(l1)));        /* TTBR0: table walks non-cacheable (RGN/IRGN = 0) */
    __asm__ volatile("mcr p15, 0, %0, c2, c0, 2" :: "r"(0));                  /* TTBCR = 0: TTBR0 only */
    __asm__ volatile("mcr p15, 0, %0, c3, c0, 0" :: "r"(1u));                 /* DACR: domain 0 = client, so AP and XN are enforced */
    __asm__ volatile("mcr p15, 0, %0, c8, c7, 0" :: "r"(0) : "memory");
    v |= (1u << 0) | (1u << 12) | (1u << 23);                                 /* MMU, I-cache, XP (v6 page tables); low vectors (V=0) */
    if (use_dcache) v |= (1u << 2);
    __asm__ volatile("mcr p15, 0, %0, c1, c0, 0" :: "r"(v) : "memory");
    __asm__ volatile("mcr p15, 0, %0, c7, c5, 4" :: "r"(0) : "memory");
}

void vm_prot_pool(uint32_t pa, uint32_t npages, vm_prot_t pr)
{
    for (uint32_t i = 0; i < npages; i++) {
        uint32_t a = pa + (i << 12), idx = (a - pool_base) >> 12;
        l2_pool[idx] = pr == VM_NONE ? 0 : vm_page_desc(a, pr);
    }
    tlb_flush();
}

int vm_in_guard(uint32_t addr)
{
    if (addr < pool_base || addr >= pool_base + (pool_pages << 12)) return 0;
    return l2_pool[(addr - pool_base) >> 12] == 0;
}

int vm_dcache_on(void) { return dcache; }

void vm_fb_type(uint32_t pa, uint32_t len, int wc)
{
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 4" :: "r"(0) : "memory");   /* let earlier screen writes land first */
    for (uint32_t i = pa >> 20; i <= (pa + len - 1u) >> 20; i++)
        if ((l1[i] & 3u) == 2u) l1[i] = vm_section_desc(i << 20, wc ? VM_K_RW_WC : VM_K_RW);
    tlb_flush();
}

static uint32_t page_desc(uint32_t a)
{
    if (a >= pool_base && a < pool_base + (pool_pages << 12)) return l2_pool[(a - pool_base) >> 12];
    if (a >= pa_of(__text_start) && a < pa_of(__kimg_end)) return l2_img[(a >> 12) & 255u];
    return 0;
}

int vm_user_ok(uint32_t addr, uint32_t len, int write)
{
    if (!len) return 1;
    uint32_t end = addr + len;
    if (end < addr) return 0;                                   /* wraps the address space */
    for (uint32_t a = addr & ~(PAGE_SIZE - 1u); a < end; a += PAGE_SIZE) {
        uint32_t d = page_desc(a);
        if (!(d & 2u)) return 0;                                /* not a small page: unmapped */
        uint32_t ap = (d >> 4) & 3u, apx = (d >> 9) & 1u;
        int rd = ap == 2u || (ap == 3u && !apx), wr = ap == 3u && !apx;
        if (!(write ? wr : rd)) return 0;
    }
    return 1;
}

void vm_code_sync(void)
{
    __asm__ volatile("mcr p15, 0, %0, c7, c14, 0" :: "r"(0) : "memory");   /* clean + invalidate D-cache (same op as vm_init) */
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 4" :: "r"(0) : "memory");   /* drain write buffer */
    __asm__ volatile("mcr p15, 0, %0, c7, c5, 0" :: "r"(0) : "memory");    /* invalidate I-cache */
    __asm__ volatile("mcr p15, 0, %0, c7, c5, 6" :: "r"(0) : "memory");    /* flush branch target cache */
    __asm__ volatile("mcr p15, 0, %0, c7, c5, 4" :: "r"(0) : "memory");    /* prefetch flush */
}
