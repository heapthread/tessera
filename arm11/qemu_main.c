/* Kernel self-test for QEMU realview-eb-mpcore (ARM11 MPCore): make qemu-test. No screens, no PXI; output on UART0. */
#include <stdint.h>
#include "plat.h"
#include "../kernel/vm.h"
#include "../kernel/palloc.h"
#include "../kernel/sched.h"
#include "../kernel/ktest.h"
#include "hw/mpcore.h"
#include "launcher.h"

void gic_init(void);
uint32_t gfx_selftest_hash(uint8_t *scratch);
uint32_t gfx_ms(void) { return 0; }
void gfx_sleep_ms(uint32_t ms) { (void)ms; }
uint32_t gfx_us(void) { return 0; }
void arm11_timer_init(void);
void klog(const char *s);

#define UART0 (*(volatile uint32_t *)0x10009000u)
void plat_putc(char c) { UART0 = (uint32_t)(uint8_t)c; }

static void hex(uint32_t v) { for (int i = 28; i >= 0; i -= 4) plat_putc("0123456789ABCDEF"[(v >> i) & 15u]); }

void kpanic(const char *why, uint32_t a, uint32_t b, uint32_t c, const char *thread)
{
    klog("\nPANIC: "); klog(why); klog(" thread="); klog(thread);
    klog(" pc="); hex(a); klog(" addr="); hex(b); klog(" status="); hex(c); klog("\n");
    for (;;) __asm__ volatile("wfi");
}

/* launcher back end without an SD card: scan reports the missing card, the built-in app is listed, launches and runs through app_run */
static volatile int lt_done, lt_ok;
static int streq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static void lt_thread(void *arg)
{
    (void)arg;
    const home_apps_t *v = launcher_view();
    int ok = 1;
    launcher_scan();
    for (int i = 0; i < 400 && (v->scan == APPS_SCAN_NONE || v->scan == APPS_SCAN_RUNNING); i++) thread_sleep(5);
    ok &= v->scan == APPS_SCAN_FAILED && v->n == 1 && streq(v->rows[0].name, "Hello (built-in)") && v->rows[0].launchable && streq(v->scan_msg, "No SD card in QEMU");
    ok &= launcher_launch(7) == -2;
    ok &= launcher_launch(0) == 0;
    ok &= launcher_launch(0) == -1;                          /* busy */
    for (int i = 0; i < 1000 && (v->run == APPS_RUN_IDLE || v->run == APPS_RUN_LOADING || v->run == APPS_RUN_RUNNING); i++) thread_sleep(5);
    launcher_poll();
    int found = 0;
    for (uint32_t i = 0; i < v->nout; i++) if (streq(v->out[i], "42 = 42 ok")) found = 1;
    ok &= v->run == APPS_RUN_OK && found && v->nout >= 3 && streq(v->run_msg, "Hello (built-in) finished");
    if (!ok) { klog("scan="); plat_putc((char)('0' + v->scan)); klog(" n="); plat_putc((char)('0' + v->n)); klog(" run="); plat_putc((char)('0' + v->run)); klog(" nout="); plat_putc((char)('0' + v->nout)); klog(" msg="); klog(v->run_msg); klog(" / "); klog(v->run_msg2); klog(" scanmsg="); klog(v->scan_msg); klog("\n"); }
    klog(ok ? "PASS LAUNCHER (NO SD): LIST, RUN, OUTPUT\n" : "FAIL LAUNCHER (NO SD)\n");
    lt_ok = ok; lt_done = 1;
}

static void qemu_exit(void)
{
    register uint32_t r0 __asm__("r0") = 0x18, r1 __asm__("r1") = 0x20026;   /* semihosting: SYS_EXIT, ADP_Stopped_ApplicationExit */
    __asm__ volatile("svc #0x123456" :: "r"(r0), "r"(r1) : "memory");
}

void arm11_main(void)
{
    static const vm_plat_t plat = {
        .sec = { { 0x10000000u, 256 } },
        .so_base = PLAT_SO_BASE, .so_end = PLAT_SO_END,
        .pool_base = PLAT_POOL_BASE, .pool_pages = PLAT_POOL_PAGES,
    };
    klog("TESSERA KTEST (QEMU)\n");
    vm_init(&plat, 1);
    klog("MMU ON\n");
    gic_init();
    arm11_timer_init();
    pa_init(PLAT_POOL_BASE, PLAT_POOL_PAGES);
    sched_init();
    kthread_create("ktest", ktest_thread, 0, 5, 4, 0);
    sched_start();
    __asm__ volatile("cpsie i");
    thread_yield();
    while (!ktest_done) __asm__ volatile("wfi");
    kthread_create("lt", lt_thread, 0, 5, 4, 0);
    while (!lt_done) __asm__ volatile("wfi");
    klog("GFXHASH "); hex(gfx_selftest_hash((uint8_t *)(PLAT_POOL_BASE + 0xC00000u))); klog("\n");
    klog(ktest_done == 1 && lt_ok ? "RESULT: PASS\n" : "RESULT: FAIL\n");
    qemu_exit();
    for (;;) __asm__ volatile("wfi");
}
