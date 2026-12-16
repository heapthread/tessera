/* Preemptive priority scheduler for the ARM11 (single core; New 3DS extra cores stay parked). Higher number = higher priority.
 * Equal priorities round-robin with a SLICE_MS time slice (private timer tick = 1 ms). IRQ-off critical sections protect all
 * kernel structures. No priority inheritance (documented limitation). Kernel threads run in SVC mode, user threads in USR mode. */
#ifndef TESSERA_SCHED_H
#define TESSERA_SCHED_H
#include <stdint.h>

#define NPRIO 8u
#define PRIO_IDLE 0u
#define PRIO_NORMAL 4u
#define MAX_THREADS 32u
#define SLICE_MS 10u
#define KSTACK_PAGES_DEFAULT 2u
#define FRAME_WORDS 17u

enum { T_FREE = 0, T_READY, T_RUN, T_BLOCKED, T_SLEEP, T_DEAD };
enum { FK_NONE = 0, FK_UNDEF = 1, FK_PABT = 3, FK_DABT = 4 };

struct thread;
typedef struct sem { int32_t count; struct thread *wq; } sem_t;

typedef struct thread {
    uint32_t *sp;                  /* saved frame (must stay first: asm-independent but kept stable) */
    struct thread *next;           /* ready / wait queue link */
    uint8_t state, prio, user, detached;
    uint16_t id;
    uint32_t slice, wake_ms;
    uint32_t kstack_pa, kstack_pages, ustack_pa, ustack_pages;
    const char *name;
    uint32_t cpu_ticks, exit_code;
    uint32_t fault_kind, fault_addr, fault_status, fault_pc;   /* set when a user thread was killed by an exception */
    sem_t join;
} thread_t;

typedef void (*kfn_t)(void *);

void      sched_init(void);                /* turn the boot context into the idle thread (id 0) */
void      sched_start(void);               /* enable preemption; call once, with IRQs about to be enabled */
void      sched_tick(void);                /* timer IRQ body: 1 ms accounting, wakeups */
thread_t *thread_self(void);
thread_t *kthread_create(const char *name, kfn_t fn, void *arg, uint32_t prio, uint32_t kstack_pages, int detached);
thread_t *uthread_create(const char *name, void (*entry)(void *), void *arg, uint32_t prio, uint32_t ustack_pages, int detached);
uint32_t  thread_join(thread_t *t);        /* blocks; returns exit code; frees the thread */
/* like thread_join; also returns how a faulting user thread died: fault[0..3] = kind (FK_*, 0 if none), address, status, pc */
uint32_t  thread_join_info(thread_t *t, uint32_t fault[4]);
/* Stops a user thread by id (it is READY or sleeping, never blocked in the kernel). Its exit code becomes THREAD_KILLED.
 * 0 on success, -1 if there is no such live user thread. Callable from any kernel thread. */
#define THREAD_KILLED 0xFFFFFFE0u
int       thread_kill(uint32_t id);
void      thread_exit(uint32_t code) __attribute__((noreturn));
void      thread_yield(void);
void      thread_sleep(uint32_t ms);
void      sched_idle_loop(void) __attribute__((noreturn));   /* boot context: reaps detached threads, wfi */

void sem_init(sem_t *s, int32_t n);
void sem_wait(sem_t *s);
int  sem_trywait(sem_t *s);
void sem_post(sem_t *s);
typedef sem_t mutex_t;
static inline void mutex_init(mutex_t *m) { sem_init(m, 1); }
static inline void mutex_lock(mutex_t *m) { sem_wait(m); }
static inline void mutex_unlock(mutex_t *m) { sem_post(m); }

/* statistics for the monitor */
typedef struct { const char *name; uint8_t state, prio, user; uint32_t cpu_ticks; } tinfo_t;
uint32_t sched_switches(void);
uint32_t sched_self_ticks(void);      /* CPU ms (timer ticks while running, interrupts included) the calling thread has used */
int      sched_thread_info(uint32_t idx, tinfo_t *o);   /* 0 if slot free */
uint32_t sched_faults(void);

static inline uint32_t irq_save(void)
{
    uint32_t f;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid i" : "=r"(f) :: "memory");
    return f;
}
static inline void irq_restore(uint32_t f)
{
    if (!(f & 0x80u)) __asm__ volatile("cpsie i" ::: "memory");
}

/* implemented by the platform */
void kpanic(const char *why, uint32_t a, uint32_t b, uint32_t c, const char *thread) __attribute__((noreturn));
void klog(const char *s);
void dbg_mark(uint32_t n);

#endif
