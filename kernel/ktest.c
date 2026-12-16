/* Kernel self-tests. They run as a kernel thread after boot, on QEMU (make qemu-test) and on the console (shown on screen).
 * User-mode tests exercise the MMU permission model: each illegal access must kill only the offending thread. */
#include <stdint.h>
#include "ktest.h"
#include "sched.h"
#include "palloc.h"
#include "vm.h"
#include "usys.h"
#include "../ui/text.h"
#include "plat.h"

extern volatile uint32_t arm11_ms;
extern uint32_t klog_head(void);
void klog(const char *s);
void klog_putc(char c);
extern void sched_tick(void);

ktest_res_t ktest_res[KT_MAX];
volatile uint32_t ktest_count, ktest_done;
__attribute__((weak)) int ktest_hw(char *info) { (void)info; return -1; }

#ifdef TESSERA_QEMU
#define UMMIO 0x10009000u
#else
#define UMMIO 0x10146000u   /* HID_PAD: read-only register, so a stray write could not change anything even if the MMU failed */
#endif

static volatile uint32_t kvar = 0x1234;     /* kernel .data target for the user read test */

/* ---- string helpers (no division, no libc) ---- */
static void scat(char *d, uint32_t cap, const char *s) { uint32_t n = 0; while (d[n]) n++; while (*s && n + 1 < cap) d[n++] = *s++; d[n] = 0; }
static void scatu(char *d, uint32_t cap, uint32_t v) { char b[12]; fmt_u32(b, v); scat(d, cap, b); }
static void scath(char *d, uint32_t cap, uint32_t v, uint32_t digits) { char b[12]; fmt_hex32(b, v); scat(d, cap, b + 8 - digits); }
static uint32_t udiv(uint32_t n, uint32_t d)
{
    uint32_t q = 0, r = 0;
    if (!d) return 0;
    for (int i = 31; i >= 0; i--) { r = (r << 1) | ((n >> i) & 1u); if (r >= d) { r -= d; q |= 1u << i; } }
    return q;
}

static ktest_res_t *cur_t;
static uint32_t npass, nfail;

static void begin(const char *name) { cur_t = &ktest_res[ktest_count]; cur_t->name = name; cur_t->info[0] = 0; cur_t->st = KT_RUNNING; dbg_mark(16 + (ktest_count & 15u)); ktest_count++; }
static void finish(int ok)
{
    cur_t->st = ok < 0 ? KT_SKIP : ok ? KT_PASS : KT_FAIL;
    if (ok > 0) npass++; else if (ok == 0) nfail++;
    klog(ok < 0 ? "SKIP " : ok ? "PASS " : "FAIL "); klog(cur_t->name); klog(" "); klog(cur_t->info); klog("\n");
}
#define INFO(...) /* unused */

/* ---- user-mode code (section .utext, may only call other .utext code) ---- */
USER_DATA volatile uint32_t u_cnt[4];
USER_DATA volatile uint32_t u_stop;
USER_DATA volatile uint32_t u_arg[4];

USER_TEXT void ut_read(void *a)  { (void)*(volatile uint32_t *)a; u_exit(99); }
USER_TEXT void ut_write(void *a) { *(volatile uint32_t *)a = 1; u_exit(99); }
USER_TEXT void ut_exec(void *a)  { ((void (*)(void))a)(); u_exit(99); }
USER_TEXT void ut_stack(void *a) { (void)a; for (;;) __asm__ volatile("sub sp, sp, #1024\n\tstr r0, [sp]" ::: "memory"); }
USER_TEXT void ut_spin(void *a)  { uint32_t i = (uint32_t)(uintptr_t)a; while (!u_stop) u_cnt[i]++; u_exit(0); }
USER_TEXT void ut_exit7(void *a) { (void)a; u_exit(7); }
USER_TEXT void ut_sys(void *a)
{
    (void)a;
    uint32_t id = usys(SYS_GETID, 0), t0 = usys(SYS_TICKS, 0);
    usys(SYS_PUTC, 'u'); usys(SYS_PUTC, 's'); usys(SYS_PUTC, 'r'); usys(SYS_PUTC, '\n');
    t0 = usys(SYS_TICKS, 0);
    usys(SYS_SLEEP, 25);
    uint32_t dt = usys(SYS_TICKS, 0) - t0;
    u_arg[0] = id; u_arg[1] = dt;
    u_exit(42);
}
USER_TEXT void ut_getid_loop(void *a) { uint32_t n = u_arg[2]; (void)a; while (n--) usys(SYS_GETID, 0); u_exit(0); }

/* ---- helpers ---- */
static uint32_t spawn_join(void (*fn)(void *), void *arg, uint32_t prio, thread_t **out)
{
    thread_t *t = uthread_create("utest", fn, arg, prio, 2, 0);
    if (!t) return 0xDEAD0001u;
    *out = t;
    return 0;
}

/* each case: user function, target address, expected fault kind and status low nibble */
typedef struct { const char *name; void (*fn)(void *); uint32_t addr; uint32_t kind, fsr; int guard; } ftest_t;

volatile int ktest_skip_faults;

static void t_faults(void)
{
    if (ktest_skip_faults) { begin("USER FAULT TESTS"); finish(-1); return; }
    static const ftest_t tab[] = {
        { "USR READ KERNEL DATA", ut_read,  0, FK_DABT, FSR_PERM_PAGE, 0 },
        { "USR WRITE OWN TEXT",   ut_write, 0, FK_DABT, FSR_PERM_PAGE, 0 },
        { "USR WRITE KERNEL TEXT",ut_write, 0, FK_DABT, FSR_PERM_PAGE, 0 },
        { "USR EXEC DATA (XN)",   ut_exec,  0, FK_PABT, FSR_PERM_PAGE, 0 },
        { "USR EXEC KERNEL TEXT", ut_exec,  0, FK_PABT, FSR_PERM_PAGE, 0 },
        { "USR NULL READ",        ut_read,  0, FK_DABT, FSR_PERM_PAGE, 0 },
        { "USR UNMAPPED READ",    ut_read,  0x08000000u, FK_DABT, FSR_TRANS_SEC, 0 },
        { "USR MMIO WRITE",       ut_write, UMMIO, FK_DABT, FSR_PERM_SEC, 0 },
        { "USR STACK OVERFLOW",   ut_stack, 0, FK_DABT, FSR_TRANS_PAGE, 1 },
    };
    uint32_t addr[9] = { (uint32_t)(uintptr_t)&kvar, (uint32_t)(uintptr_t)u_thread_exit, (uint32_t)(uintptr_t)sched_tick,
                         (uint32_t)(uintptr_t)&u_arg[3], (uint32_t)(uintptr_t)sched_tick, 0, 0, 0, 0 };
    for (uint32_t i = 0; i < 9; i++) {
        begin(tab[i].name);
        uint32_t target = tab[i].addr ? tab[i].addr : addr[i];
        thread_t *t;
        uint32_t fb = sched_faults();
        if (spawn_join(tab[i].fn, (void *)(uintptr_t)target, PRIO_NORMAL, &t)) { finish(0); continue; }
        uint32_t fk, fa, fs, fp, gpa = t->ustack_pa;      /* guard page = first page of the user stack allocation */
        thread_join(t);                       /* slot is released by join; read the record first */
        fk = t->fault_kind; fa = t->fault_addr; fs = t->fault_status; fp = t->fault_pc;
        int ok = fk == tab[i].kind && (fs & 0xFu) == tab[i].fsr && sched_faults() == fb + 1;
        if (tab[i].guard) ok = ok && fa >= gpa && fa < gpa + 4096u; else ok = ok && fa == target;
        (void)fp;
        scat(cur_t->info, sizeof cur_t->info, fk == FK_DABT ? "D " : fk == FK_PABT ? "P " : "? ");
        scath(cur_t->info, sizeof cur_t->info, fs & 0xFu, 2); scat(cur_t->info, sizeof cur_t->info, " @"); scath(cur_t->info, sizeof cur_t->info, fa, 8);
        finish(ok);
    }
}

static void t_syscalls(void)
{
    begin("USR SYSCALLS");
    thread_t *t;
    u_arg[0] = u_arg[1] = 0;
    if (spawn_join(ut_sys, 0, PRIO_NORMAL, &t)) { finish(0); return; }
    uint32_t code = thread_join(t);
    uint32_t dt = u_arg[1];
    int ok = code == 42 && u_arg[0] != 0 && dt >= 25 && dt <= 40 && t->fault_kind == 0;
    scat(cur_t->info, sizeof cur_t->info, "EXIT "); scatu(cur_t->info, sizeof cur_t->info, code);
    scat(cur_t->info, sizeof cur_t->info, " SLEEP25="); scatu(cur_t->info, sizeof cur_t->info, dt);
    finish(ok);
}

static void t_alloc(void)
{
    begin("PAGE ALLOCATOR");
    uint32_t f0 = pa_free_count();
    uint32_t a = pa_alloc(3), b = pa_alloc(1), c = pa_alloc(5);
    int ok = a && b && c && a != b && pa_free_count() == f0 - 9;
    ok = ok && pa_free(b, 1) == 0 && pa_free(b, 1) != 0;       /* double free refused */
    uint32_t d = pa_alloc(1);
    ok = ok && d == b;                                         /* first fit reuses the hole */
    ok = ok && pa_free(a, 3) == 0 && pa_free(c, 5) == 0 && pa_free(d, 1) == 0 && pa_free_count() == f0;
    scat(cur_t->info, sizeof cur_t->info, "FREE "); scatu(cur_t->info, sizeof cur_t->info, pa_free_count());
    finish(ok);
}

static void t_leak(void)
{
    begin("THREAD CREATE/EXIT x100");
    uint32_t f0 = pa_free_count();
    int ok = 1;
    for (uint32_t i = 0; i < 100 && ok; i++) {
        thread_t *t = uthread_create("leak", ut_exit7, 0, PRIO_NORMAL, 1, 0);
        if (!t || thread_join(t) != 7) ok = 0;
    }
    ok = ok && pa_free_count() == f0;
    scat(cur_t->info, sizeof cur_t->info, "PAGES LEAKED "); scatu(cur_t->info, sizeof cur_t->info, f0 - pa_free_count());
    finish(ok);
}

static void t_fair(void)
{
    begin("PREEMPT: 3 SPINNERS FAIR");
    thread_t *t[3];
    u_stop = 0;
    for (int i = 0; i < 3; i++) u_cnt[i] = 0;
    uint32_t s0 = sched_switches();
    for (int i = 0; i < 3; i++) t[i] = uthread_create("spin", ut_spin, (void *)(uintptr_t)i, PRIO_NORMAL, 1, 0);
    thread_sleep(600);
    u_stop = 1;
    for (int i = 0; i < 3; i++) if (t[i]) thread_join(t[i]);
    uint32_t mn = 0xFFFFFFFFu, mx = 0;
    for (int i = 0; i < 3; i++) { uint32_t v = u_cnt[i]; if (v < mn) mn = v; if (v > mx) mx = v; }
    uint32_t sw = sched_switches() - s0;
    int ok = t[0] && t[1] && t[2] && mn > 0 && mx <= mn * 2u && sw >= 40;
    scat(cur_t->info, sizeof cur_t->info, "SWITCHES "); scatu(cur_t->info, sizeof cur_t->info, sw);
    scat(cur_t->info, sizeof cur_t->info, " MAX/MIN<=2: "); scat(cur_t->info, sizeof cur_t->info, mx <= mn * 2u ? "Y" : "N");
    finish(ok);
}

static void t_strict(void)
{
    begin("STRICT PRIORITY");
    thread_t *hi, *lo;
    u_stop = 0; u_cnt[0] = u_cnt[1] = 0;
    hi = uthread_create("hi", ut_spin, (void *)0, 5, 1, 0);       /* 5/4, not 4/3: on the console the app thread runs at 4 and never blocks */
    lo = uthread_create("lo", ut_spin, (void *)1, 4, 1, 0);
    thread_sleep(200);
    uint32_t h = u_cnt[0], l = u_cnt[1];
    u_stop = 1;
    if (hi) thread_join(hi);
    if (lo) thread_join(lo);
    scat(cur_t->info, sizeof cur_t->info, "LOW PRIO RAN "); scatu(cur_t->info, sizeof cur_t->info, l);
    finish(hi && lo && h > 0 && l == 0);
}

static void t_latency(void)
{
    begin("WAKE LATENCY UNDER LOAD");
    thread_t *t[2];
    u_stop = 0; u_cnt[0] = u_cnt[1] = 0;
    for (int i = 0; i < 2; i++) t[i] = uthread_create("spin", ut_spin, (void *)(uintptr_t)i, PRIO_NORMAL, 1, 0);
    uint32_t worst = 0, worst_sleep = 0;
    for (int i = 0; i < 10; i++) {
        uint32_t t0 = arm11_ms;
        thread_sleep(20);
        uint32_t dt = arm11_ms - t0;
        if (dt > 20 && dt - 20 > worst) worst = dt - 20;
        if (dt < 20) worst_sleep = 1;                 /* woke early */
    }
    u_stop = 1;
    for (int i = 0; i < 2; i++) if (t[i]) thread_join(t[i]);
    scat(cur_t->info, sizeof cur_t->info, "WORST LATE MS "); scatu(cur_t->info, sizeof cur_t->info, worst);
    finish(t[0] && t[1] && worst <= 3 && !worst_sleep);
}

static mutex_t mtx;
static volatile uint32_t shared_safe, shared_racy;
static void spin_n(uint32_t n) { for (volatile uint32_t k = 0; k < n; k++) { } }
static void mworker(void *arg)
{
    (void)arg;
    for (uint32_t i = 0; i < 3000; i++) {
        mutex_lock(&mtx);
        uint32_t v = shared_safe; spin_n(20); shared_safe = v + 1;
        mutex_unlock(&mtx);
    }
    for (uint32_t i = 0; i < 3000; i++) { uint32_t v = shared_racy; spin_n(200); shared_racy = v + 1; }
}
static void t_mutex(void)
{
    begin("MUTEX: 2 THREADS EXACT COUNT");
    mutex_init(&mtx); shared_safe = shared_racy = 0;
    thread_t *a = kthread_create("mx1", mworker, 0, PRIO_NORMAL, 2, 0), *b = kthread_create("mx2", mworker, 0, PRIO_NORMAL, 2, 0);
    if (a) thread_join(a);
    if (b) thread_join(b);
    uint32_t lost = 6000u - shared_racy;
    scat(cur_t->info, sizeof cur_t->info, "OK; UNLOCKED LOST "); scatu(cur_t->info, sizeof cur_t->info, lost);
    finish(a && b && shared_safe == 6000u);
}

static sem_t items;
static volatile uint32_t ring_buf[1024], pc_sum, pc_done;
static void producer(void *a) { (void)a; for (uint32_t i = 0; i < 1000; i++) { ring_buf[i] = i + 1; sem_post(&items); if (!(i & 63u)) thread_yield(); } }
static void consumer(void *a) { (void)a; for (uint32_t i = 0; i < 1000; i++) { sem_wait(&items); pc_sum += ring_buf[i]; } pc_done = 1; }
static void t_prodcons(void)
{
    begin("SEMAPHORE PRODUCER/CONSUMER");
    sem_init(&items, 0); pc_sum = pc_done = 0;
    thread_t *c = kthread_create("cons", consumer, 0, PRIO_NORMAL, 2, 0), *p = kthread_create("prod", producer, 0, PRIO_NORMAL, 2, 0);
    if (p) thread_join(p);
    if (c) thread_join(c);
    scat(cur_t->info, sizeof cur_t->info, "SUM "); scatu(cur_t->info, sizeof cur_t->info, pc_sum);
    finish(c && p && pc_done && pc_sum == 500500u);
}

static void yielder(void *a) { (void)a; for (uint32_t i = 0; i < 10000; i++) thread_yield(); }
static void t_switch(void)
{
    begin("CONTEXT SWITCH RATE");
    uint32_t s0 = sched_switches(), t0 = arm11_ms;
    thread_t *a = kthread_create("y1", yielder, 0, PRIO_NORMAL, 2, 0), *b = kthread_create("y2", yielder, 0, PRIO_NORMAL, 2, 0);
    if (a) thread_join(a);
    if (b) thread_join(b);
    uint32_t sw = sched_switches() - s0, ms = arm11_ms - t0;
    scatu(cur_t->info, sizeof cur_t->info, sw); scat(cur_t->info, sizeof cur_t->info, " SW IN "); scatu(cur_t->info, sizeof cur_t->info, ms); scat(cur_t->info, sizeof cur_t->info, " MS");
    finish(a && b && sw >= 20000u);
}

static void t_syscall_rate(void)
{
    begin("SYSCALL RATE");
    u_arg[2] = 20000;
    uint32_t t0 = arm11_ms;
    thread_t *t = uthread_create("sysrate", ut_getid_loop, 0, PRIO_NORMAL, 1, 0);
    if (t) thread_join(t);
    uint32_t ms = arm11_ms - t0;
    scatu(cur_t->info, sizeof cur_t->info, 20000); scat(cur_t->info, sizeof cur_t->info, " CALLS IN "); scatu(cur_t->info, sizeof cur_t->info, ms); scat(cur_t->info, sizeof cur_t->info, " MS");
    finish(t != 0);
}

void ktest_thread(void *arg)
{
    (void)arg;
    klog("KTEST: start\n");
#ifdef KT_PANIC
    { volatile char big[3000]; for (;;) { big[0] = 1; (void)big; extern void recurse(void); recurse(); } }
#endif
    t_alloc();
    t_syscalls();
    t_faults();
    t_leak();
    t_fair();
    t_strict();
    t_latency();
    t_mutex();
    t_prodcons();
    t_switch();
    t_syscall_rate();
    begin("PXI UNDER PREEMPTION");
    { char inf[30]; inf[0] = 0; int r = ktest_hw(inf); uint32_t i = 0; while (inf[i] && i < 29) { cur_t->info[i] = inf[i]; i++; } cur_t->info[i] = 0; finish(r); }
    klog("KTEST: DONE pass="); { char b[12]; fmt_u32(b, npass); klog(b); klog(" fail="); fmt_u32(b, nfail); klog(b); klog("\n"); }
    (void)udiv;
    dbg_mark(34);
    ktest_done = 1 + nfail;       /* 1 = all passed, >1 = failures */
}

#ifdef KT_PANIC
static void (*volatile rp)(void);
void recurse(void) { volatile char pad[512]; pad[0] = 1; rp = recurse; rp(); pad[1] = pad[0]; }
#endif
