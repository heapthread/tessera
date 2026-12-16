/* User-mode side of the system call interface. Convention: svc #0, syscall number in r7, arguments r0..r3, result in r0.
 * Pointer arguments (SYS_WRITE) are checked with vm_user_ok before the kernel touches them. */
#ifndef TESSERA_USYS_H
#define TESSERA_USYS_H
#include <stdint.h>

#define SYS_EXIT   0u
#define SYS_YIELD  1u
#define SYS_SLEEP  2u    /* r0 = ms */
#define SYS_TICKS  3u    /* -> ms since boot */
#define SYS_PUTC   4u    /* r0 = char, appended to the kernel log */
#define SYS_GETID  5u
#define SYS_WRITE  6u    /* r0 = pointer, r1 = length: app output; the pointer is validated against the page tables (kernel/vm.c vm_user_ok) */
#define SYS_KEYS   7u    /* -> pressed buttons mask */

#define USER_TEXT __attribute__((section(".utext"), noinline, used))
#define USER_DATA __attribute__((section(".udata"), used))
#define UINLINE static inline __attribute__((always_inline))

UINLINE uint32_t usys(uint32_t n, uint32_t a0)
{
    register uint32_t r0 __asm__("r0") = a0;
    register uint32_t r7 __asm__("r7") = n;
    __asm__ volatile("svc #0" : "+r"(r0) : "r"(r7) : "memory", "r1", "r2", "r3", "r12", "lr");
    return r0;
}
UINLINE void u_exit(uint32_t code) { usys(SYS_EXIT, code); for (;;) { } }

/* entered when a user thread's function returns (set as its initial lr) */
void u_thread_exit(void);
#endif
