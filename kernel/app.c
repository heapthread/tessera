#include "app.h"
#include "elf.h"
#include "sched.h"
#include "palloc.h"
#include "vm.h"
#include "usys.h"

/* ---- loader ---- */
static volatile int busy;
static volatile uint32_t run_id;       /* thread id of the running app, 0 = none */

int app_running(void) { return busy; }
int app_stop(void)
{
    uint32_t id = run_id;
    return id ? thread_kill(id) : -1;
}

static void set_prot(uint32_t base, const elf_info_t *in)
{
    for (uint32_t i = 0; i < in->nseg; i++) {
        const elf_seg_t *s = &in->seg[i];
        uint32_t a0 = (base + s->vaddr) & ~(PAGE_SIZE - 1u), a1 = (base + s->vaddr + s->memsz + PAGE_SIZE - 1u) & ~(PAGE_SIZE - 1u);
        vm_prot_t p = (s->flags & ELF_PF_X) ? VM_U_RX : (s->flags & ELF_PF_W) ? VM_U_RW_C : VM_U_RO;
        vm_prot_pool(a0, (a1 - a0) >> 12, p);
    }
}

static void zero(uint32_t pa, uint32_t bytes) { volatile uint32_t *w = (volatile uint32_t *)(uintptr_t)pa; for (uint32_t i = 0; i < bytes >> 2; i++) w[i] = 0; }

int app_run(const char *name, const app_src_t *src, uint32_t arg, app_result_t *r, void (*on_start)(void))
{
    uint8_t hdr[ELF_HDR_BYTES] __attribute__((aligned(4)));
    elf_info_t in;
    r->result = APP_R_LOADERR; r->elf_err = 0; r->exit_code = 0; r->fault_kind = r->fault_addr = r->fault_status = r->fault_pc = 0; r->base = r->span = r->rel_pc = 0;
    uint32_t f = irq_save();
    if (busy) { irq_restore(f); r->result = APP_R_BUSY; return -1; }
    busy = 1;
    irq_restore(f);

    uint32_t hl = src->size < ELF_HDR_BYTES ? src->size : ELF_HDR_BYTES;
    for (uint32_t i = 0; i < ELF_HDR_BYTES; i++) hdr[i] = 0;
    if (hl && src->read(src->ctx, 0, hdr, hl)) { r->result = APP_R_IOERR; goto out; }
    r->elf_err = elf_parse(hdr, hl, src->size, APP_MAX_SPAN, &in);
    if (r->elf_err) goto out;

    f = irq_save();
    uint32_t npages = in.span >> 12, base = pa_alloc(npages);
    irq_restore(f);
    if (!base) { r->result = APP_R_NOMEM; goto out; }
    r->base = base; r->span = in.span;
    zero(base, in.span);                                                  /* also covers bss and gaps */
    int bad = 0;
    for (uint32_t i = 0; i < in.nseg && !bad; i++)
        if (in.seg[i].filesz && src->read(src->ctx, in.seg[i].off, (void *)(uintptr_t)(base + in.seg[i].vaddr), in.seg[i].filesz)) bad = 1;
    if (bad) { r->result = APP_R_IOERR; goto free_mem; }
    r->elf_err = elf_reloc((uint8_t *)(uintptr_t)base, base, &in);
    if (r->elf_err) goto free_mem;
    vm_code_sync();                                                       /* code was written as data */
    set_prot(base, &in);

    app_out_reset();
    thread_t *t = uthread_create(name, (void (*)(void *))(uintptr_t)(base + in.entry), (void *)(uintptr_t)arg, APP_PRIO, APP_STACK_PAGES, 0);
    if (!t) { r->result = APP_R_NOMEM; goto free_mem; }
    run_id = t->id;
    if (on_start) on_start();
    uint32_t fault[4];
    uint32_t code = thread_join_info(t, fault);
    run_id = 0;
    r->exit_code = code;
    if (fault[0]) {
        r->result = APP_R_FAULT; r->fault_kind = fault[0]; r->fault_addr = fault[1]; r->fault_status = fault[2]; r->fault_pc = fault[3];
        r->rel_pc = fault[3] - base;
    } else r->result = code == THREAD_KILLED ? APP_R_KILLED : APP_R_OK;

free_mem:
    vm_prot_pool(base, npages, VM_K_RW_C);                                /* back to kernel-only before the pages are reused */
    zero(base, in.span);
    f = irq_save();
    pa_free(base, npages);
    irq_restore(f);
out:
    busy = 0;
    return r->result == APP_R_OK ? 0 : -1;
}
