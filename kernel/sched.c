#include "sched.h"
#include "palloc.h"
#include "vm.h"
#include "usys.h"

void k_switch(void);

static thread_t threads[MAX_THREADS];
static thread_t *cur;
static thread_t *rq_head[NPRIO], *rq_tail[NPRIO];
static uint32_t rq_bits;
extern volatile uint32_t arm11_ms;      /* incremented by the timer IRQ before sched_tick */
#define ms_now arm11_ms
static volatile uint32_t nswitch, nfault;
static int started, want_front, need_resched;
static uint16_t next_id = 1;

/* ---- ready queues (IRQs off) ---- */
static void rq_push(thread_t *t)
{
    t->state = T_READY; t->next = 0;
    if (rq_tail[t->prio]) rq_tail[t->prio]->next = t; else rq_head[t->prio] = t;
    rq_tail[t->prio] = t; rq_bits |= 1u << t->prio;
}
static void rq_push_front(thread_t *t)
{
    t->state = T_READY; t->next = rq_head[t->prio];
    rq_head[t->prio] = t; if (!rq_tail[t->prio]) rq_tail[t->prio] = t;
    rq_bits |= 1u << t->prio;
}
static thread_t *rq_pop_best(void)
{
    if (!rq_bits) return 0;
    uint32_t p = 31u - (uint32_t)__builtin_clz(rq_bits);
    thread_t *t = rq_head[p];
    rq_head[p] = t->next;
    if (!rq_head[p]) { rq_tail[p] = 0; rq_bits &= ~(1u << p); }
    t->next = 0;
    return t;
}

static uint32_t *pick(thread_t *c)
{
    if (c->state == T_RUN) { if (want_front) rq_push_front(c); else rq_push(c); }
    want_front = 0;
    thread_t *n = rq_pop_best();
    if (!n) kpanic("NO RUNNABLE THREAD", 0, 0, 0, c->name);   /* idle thread is always runnable: cannot happen */
    if (n->user && !n->cpu_ticks && !n->fault_kind) dbg_mark(37 + (n->prio & 1u));   /* a user thread is about to run */
    n->state = T_RUN; n->slice = SLICE_MS;
    if (n != c) nswitch++;
    cur = n; need_resched = 0;
    return n->sp;
}

uint32_t *sched_switch_c(uint32_t *sp) { cur->sp = sp; return pick(cur); }

/* ---- timer tick (IRQ context) ---- */
void sched_tick(void)
{
    if (arm11_ms == 1) dbg_mark(11);
    if (arm11_ms == 100) dbg_mark(12);
    if (arm11_ms == 1000) dbg_mark(13);
    if (arm11_ms == 250) dbg_mark(30);
    if (arm11_ms == 500) dbg_mark(31);
    if (!started) return;
    cur->cpu_ticks++;
    for (uint32_t i = 0; i < MAX_THREADS; i++) {
        thread_t *t = &threads[i];
        if (t->state == T_SLEEP && (int32_t)(ms_now - t->wake_ms) >= 0) {
            rq_push(t);
            if (t->prio > cur->prio) { need_resched = 1; want_front = 1; }
        }
    }
    if (cur->slice && --cur->slice == 0) {
        /* round-robin only matters if a peer of equal or higher priority waits */
        if (rq_bits >> cur->prio) need_resched = 1;
        else cur->slice = SLICE_MS;
    }
}

/* called from the IRQ entry with the interrupted frame; returns the frame to resume */
uint32_t *sched_irq(uint32_t *sp)
{
    extern void irq_dispatch(void);
    static int first_irq;
    if (!first_irq) { first_irq = 1; dbg_mark(10); }
    irq_dispatch();
    if (started && need_resched) { cur->sp = sp; return pick(cur); }
    return sp;
}

void dbg_abort_entry(uint32_t type) { dbg_mark(40 + type); }   /* marks 41 undef, 43 pabt, 44 dabt */

/* ---- user fault: kill the thread and move on (abort mode, IRQs masked) ---- */
uint32_t *fault_c(uint32_t type, uint32_t *f)   /* f[0]=spsr f[1..13]=r0-r12 f[14]=faulting pc */
{
    /* Only read the registers that belong to this exception: the first hardware run showed an undefined-instruction exception when
     * the handler read IFAR (CP15 c6,c0,2), which this ARM11 does not implement. The prefetch-abort address is the pc itself. */
    uint32_t addr = f[14], st = 0;
    if (type == FK_DABT) {
        __asm__ volatile("mrc p15, 0, %0, c5, c0, 0" : "=r"(st));
        __asm__ volatile("mrc p15, 0, %0, c6, c0, 0" : "=r"(addr));
    } else if (type == FK_PABT) {
        __asm__ volatile("mrc p15, 0, %0, c5, c0, 1" : "=r"(st));
    }
    dbg_mark(36);
    if ((f[0] & 0x1Fu) != 0x10u || !started || cur->prio == PRIO_IDLE)
        kpanic(vm_in_guard(addr) ? "KERNEL STACK OVERFLOW (GUARD PAGE)" : type == FK_DABT ? "KERNEL DATA ABORT" : type == FK_PABT ? "KERNEL PREFETCH ABORT" : "KERNEL UNDEFINED INSTRUCTION",
               f[14], addr, st, cur ? cur->name : "?");
    dbg_mark(32);
    thread_t *c = cur;
    c->fault_kind = type; c->fault_addr = addr; c->fault_status = st; c->fault_pc = f[14];
    nfault++;
    c->state = T_DEAD; c->exit_code = 0xFFFFFFF0u | type;
    /* wake the joiner without rescheduling: we pick the next thread right below */
    thread_t *w = c->join.wq;
    if (w) { c->join.wq = w->next; rq_push(w); } else c->join.count++;
    return pick(c);
}

/* ---- thread lifecycle ---- */
static thread_t *slot_alloc(void)
{
    for (uint32_t i = 0; i < MAX_THREADS; i++)
        if (threads[i].state == T_FREE) { thread_t *t = &threads[i]; t->state = T_BLOCKED; return t; }
    return 0;
}

static void kthread_trampoline_exit(void) { thread_exit(0); }

static thread_t *create(const char *name, uint32_t entry, void *arg, uint32_t prio, uint32_t kpages, uint32_t upages, int user, int detached)
{
    if (prio >= NPRIO || kpages < 1) return 0;
    uint32_t f = irq_save();
    thread_t *t = slot_alloc();
    if (!t) { irq_restore(f); return 0; }
    uint32_t kpa = pa_alloc(kpages + 1), upa = 0;
    if (kpa && user) { upa = pa_alloc(upages + 1); if (!upa) { pa_free(kpa, kpages + 1); kpa = 0; } }
    if (!kpa) { t->state = T_FREE; irq_restore(f); return 0; }
    vm_prot_pool(kpa, 1, VM_NONE);                         /* guard page below the kernel stack */
    if (user) {
        vm_prot_pool(upa, 1, VM_NONE);
        vm_prot_pool(upa + 4096u, upages, VM_U_RW_C);
    }
    t->kstack_pa = kpa; t->kstack_pages = kpages + 1; t->ustack_pa = upa; t->ustack_pages = user ? upages + 1 : 0;
    t->name = name; t->prio = (uint8_t)prio; t->user = (uint8_t)user; t->detached = (uint8_t)detached;
    t->id = next_id++; t->cpu_ticks = 0; t->exit_code = 0;
    t->fault_kind = t->fault_addr = t->fault_status = t->fault_pc = 0;
    t->join.count = 0; t->join.wq = 0;
    uint32_t *fr = (uint32_t *)(kpa + ((kpages + 1u) << 12)) - FRAME_WORDS;
    for (uint32_t i = 0; i < FRAME_WORDS; i++) fr[i] = 0;
    fr[2] = (uint32_t)(uintptr_t)arg;                      /* r0 */
    fr[15] = entry;
    if (user) {
        fr[0] = upa + ((upages + 1u) << 12);               /* user sp */
        fr[1] = (uint32_t)(uintptr_t)u_thread_exit;        /* user lr */
        fr[16] = 0x10u;                                    /* USR, interrupts on */
    } else {
        fr[1] = (uint32_t)(uintptr_t)kthread_trampoline_exit;
        fr[16] = 0x13u;                                    /* SVC, interrupts on */
    }
    t->sp = fr;
    rq_push(t);
    if (started && t->prio > cur->prio) { want_front = 1; k_switch(); }
    irq_restore(f);
    return t;
}

thread_t *kthread_create(const char *name, kfn_t fn, void *arg, uint32_t prio, uint32_t kstack_pages, int detached)
{ return create(name, (uint32_t)(uintptr_t)fn, arg, prio, kstack_pages ? kstack_pages : KSTACK_PAGES_DEFAULT, 0, 0, detached); }

thread_t *uthread_create(const char *name, void (*entry)(void *), void *arg, uint32_t prio, uint32_t ustack_pages, int detached)
{ return create(name, (uint32_t)(uintptr_t)entry, arg, prio, 1, ustack_pages ? ustack_pages : 1, 1, detached); }

static void release(thread_t *t)
{
    vm_prot_pool(t->kstack_pa, t->kstack_pages, VM_K_RW_C);
    pa_free(t->kstack_pa, t->kstack_pages);
    if (t->ustack_pa) { vm_prot_pool(t->ustack_pa, t->ustack_pages, VM_K_RW_C); pa_free(t->ustack_pa, t->ustack_pages); }
    t->state = T_FREE;
}

thread_t *thread_self(void) { return cur; }

void thread_exit(uint32_t code)
{
    uint32_t f = irq_save();
    (void)f;
    thread_t *c = cur;
    c->exit_code = code; c->state = T_DEAD;
    thread_t *w = c->join.wq;
    if (w) { c->join.wq = w->next; rq_push(w); } else c->join.count++;
    k_switch();                                  /* never resumes: state is DEAD, pick() does not requeue */
    for (;;) { }
}

uint32_t thread_join(thread_t *t)
{
    sem_wait(&t->join);
    uint32_t f = irq_save();
    uint32_t code = t->exit_code;
    release(t);
    irq_restore(f);
    return code;
}

uint32_t thread_join_info(thread_t *t, uint32_t fault[4])
{
    sem_wait(&t->join);
    uint32_t f = irq_save();
    uint32_t code = t->exit_code;
    fault[0] = t->fault_kind; fault[1] = t->fault_addr; fault[2] = t->fault_status; fault[3] = t->fault_pc;
    release(t);
    irq_restore(f);
    return code;
}

int thread_kill(uint32_t id)
{
    uint32_t f = irq_save();
    thread_t *t = 0;
    for (uint32_t i = 1; i < MAX_THREADS; i++)
        if (threads[i].id == id && threads[i].user && (threads[i].state == T_READY || threads[i].state == T_SLEEP)) t = &threads[i];
    if (!t || t == cur) { irq_restore(f); return -1; }
    if (t->state == T_READY) {                       /* unlink from its ready queue */
        thread_t **pp = &rq_head[t->prio], *prev = 0;
        while (*pp && *pp != t) { prev = *pp; pp = &(*pp)->next; }
        if (*pp) {
            *pp = t->next;
            if (rq_tail[t->prio] == t) rq_tail[t->prio] = prev;
            if (!rq_head[t->prio]) rq_bits &= ~(1u << t->prio);
        }
    }
    t->next = 0; t->exit_code = THREAD_KILLED; t->state = T_DEAD;
    thread_t *w = t->join.wq;
    if (w) { t->join.wq = w->next; rq_push(w); } else t->join.count++;
    irq_restore(f);
    return 0;
}

static void reap(void)
{
    uint32_t f = irq_save();
    for (uint32_t i = 0; i < MAX_THREADS; i++) {
        thread_t *t = &threads[i];
        if (t->state == T_DEAD && t->detached && t != cur) release(t);
    }
    irq_restore(f);
}

void sched_idle_loop(void)
{
    for (;;) { reap(); __asm__ volatile("wfi"); }
}

void sched_init(void)
{
    thread_t *t = &threads[0];
    t->state = T_RUN; t->prio = PRIO_IDLE; t->name = "idle"; t->id = 0; t->user = 0; t->slice = SLICE_MS;
    cur = t;
}
void sched_start(void) { started = 1; }

void thread_yield(void)
{
    if (!started) return;
    uint32_t f = irq_save();
    k_switch();
    irq_restore(f);
}

void thread_sleep(uint32_t ms)
{
    if (!ms || !started) { thread_yield(); return; }
    uint32_t f = irq_save();
    cur->wake_ms = ms_now + ms; cur->state = T_SLEEP;
    k_switch();
    irq_restore(f);
}

/* ---- semaphores ---- */
void sem_init(sem_t *s, int32_t n) { s->count = n; s->wq = 0; }

void sem_wait(sem_t *s)
{
    uint32_t f = irq_save();
    if (s->count > 0) { s->count--; irq_restore(f); return; }
    thread_t *c = cur, **pp = &s->wq;
    c->state = T_BLOCKED;
    while (*pp && (*pp)->prio >= c->prio) pp = &(*pp)->next;      /* priority-ordered, FIFO within a priority */
    c->next = *pp; *pp = c;
    k_switch();                                                  /* resumed by sem_post, which passed the token to us */
    irq_restore(f);
}

int sem_trywait(sem_t *s)
{
    uint32_t f = irq_save();
    int ok = s->count > 0;
    if (ok) s->count--;
    irq_restore(f);
    return ok;
}

void sem_post(sem_t *s)
{
    uint32_t f = irq_save();
    thread_t *w = s->wq;
    if (w) {
        s->wq = w->next;
        rq_push(w);
        if (started && w->prio > cur->prio) { want_front = 1; k_switch(); }
    } else s->count++;
    irq_restore(f);
}

uint32_t sched_switches(void) { return nswitch; }
uint32_t sched_self_ticks(void) { return cur->cpu_ticks; }
uint32_t sched_faults(void) { return nfault; }
int sched_thread_info(uint32_t i, tinfo_t *o)
{
    if (i >= MAX_THREADS || threads[i].state == T_FREE) return 0;
    thread_t *t = &threads[i];
    o->name = t->name; o->state = t->state; o->prio = t->prio; o->user = t->user; o->cpu_ticks = t->cpu_ticks;
    return 1;
}
