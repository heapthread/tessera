/* Tessera app SDK (M6): system calls and the entry glue. One translation unit per app: #include this, define
 * `uint32_t app_main(uint32_t arg)`; its return value is the exit code. Build rules: Makefile, target apps.
 * Convention: svc #0, number in r7, arguments r0..r3, result r0. No libc, no division, no unaligned access. */
#ifndef TESSERA_APP_H
#define TESSERA_APP_H
#include <stdint.h>

#define T_SYS_EXIT   0u
#define T_SYS_YIELD  1u
#define T_SYS_SLEEP  2u   /* r0 = ms */
#define T_SYS_TICKS  3u   /* -> ms since boot */
#define T_SYS_PUTC   4u
#define T_SYS_GETID  5u
#define T_SYS_WRITE  6u   /* r0 = pointer, r1 = length (max 256) to the app output; -> length or 0xFFFFFFFF if the pointer is not user memory */
#define T_SYS_KEYS   7u   /* -> pressed buttons (bit0 A, 1 B, 2 SELECT, 3 START, 4 RIGHT, 5 LEFT, 6 UP, 7 DOWN, 8 R, 9 L, 10 X, 11 Y) */

static inline uint32_t t_sys(uint32_t n, uint32_t a0, uint32_t a1)
{
    register uint32_t r0 __asm__("r0") = a0;
    register uint32_t r1 __asm__("r1") = a1;
    register uint32_t r7 __asm__("r7") = n;
    __asm__ volatile("svc #0" : "+r"(r0) : "r"(r1), "r"(r7) : "memory", "r2", "r3", "r12", "lr");
    return r0;
}
__attribute__((noreturn)) static inline void t_exit(uint32_t code) { t_sys(T_SYS_EXIT, code, 0); for (;;) { } }
static inline void t_sleep(uint32_t ms) { t_sys(T_SYS_SLEEP, ms, 0); }
static inline uint32_t t_ticks(void) { return t_sys(T_SYS_TICKS, 0, 0); }
static inline uint32_t t_keys(void) { return t_sys(T_SYS_KEYS, 0, 0); }
static inline uint32_t t_write(const void *p, uint32_t n) { return t_sys(T_SYS_WRITE, (uint32_t)(uintptr_t)p, n); }
static inline uint32_t t_strlen(const char *s) { uint32_t n = 0; while (s[n]) n++; return n; }
static inline void t_puts(const char *s) { t_write(s, t_strlen(s)); }
static inline void t_putu(uint32_t v)
{
    char b[12]; uint32_t i = 12;
    b[--i] = 0;
    do { uint32_t q = 0, r = 0; for (int k = 31; k >= 0; k--) { r = (r << 1) | ((v >> k) & 1u); q <<= 1; if (r >= 10u) { r -= 10u; q |= 1u; } } b[--i] = (char)('0' + r); v = q; } while (v);
    t_puts(&b[i]);
}

uint32_t app_main(uint32_t arg);
__attribute__((section(".text.start"), used, noreturn)) void _start(uint32_t arg) { t_exit(app_main(arg)); }
#endif
