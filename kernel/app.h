/* App loader and runner (M6): loads a position independent ELF (shared/elf.c) from any byte source into page pool memory, relocates it,
 * gives every page the right protection (text user RX, rodata user RO, data/bss user RW, never W+X), runs it as a user thread and
 * cleans up when it exits, faults or is stopped. One address space: apps are separated from the kernel, not from each other. */
#ifndef TESSERA_APP_H
#define TESSERA_APP_H
#include <stdint.h>

typedef struct app_src {
    int (*read)(void *ctx, uint32_t off, void *dst, uint32_t len);    /* 0 = ok */
    void *ctx;
    uint32_t size;
} app_src_t;

#define APP_MAX_SPAN (4u << 20)       /* largest footprint (text + data + bss) */
#define APP_STACK_PAGES 4u            /* 16 KiB user stack */
#define APP_PRIO PRIO_NORMAL

enum { APP_R_OK = 0, APP_R_FAULT = 1, APP_R_KILLED = 2, APP_R_LOADERR = 3, APP_R_NOMEM = 4, APP_R_IOERR = 5, APP_R_BUSY = 6 };
typedef struct {
    int result;                  /* APP_R_* */
    int elf_err;                 /* ELF_E_* when result == APP_R_LOADERR */
    uint32_t exit_code;
    uint32_t fault_kind, fault_addr, fault_status, fault_pc;   /* FK_*, when result == APP_R_FAULT; pc is the faulting instruction (load-base relative in rel_pc) */
    uint32_t base, span, rel_pc;
} app_result_t;

/* Loads and runs `src` to the end in the calling kernel thread (blocks). Only one app runs at a time (APP_R_BUSY otherwise).
 * `on_start`, if given, is called once the app thread exists (the launcher uses it to flip its status to "running"). */
int app_run(const char *name, const app_src_t *src, uint32_t arg, app_result_t *res, void (*on_start)(void));
/* Stops the running app (from any thread). 0 if one was stopped. */
int app_stop(void);
int app_running(void);

/* app output (SYS_WRITE): last 2 KiB, newest at the end; reset at the start of every run */
void     app_out_write(const char *p, uint32_t n);
void     app_out_reset(void);
uint32_t app_out_gen(void);                        /* increments on every write */
/* copies up to `max` of the most recent lines (oldest first) as NUL terminated strings of at most `w` chars; returns how many */
uint32_t app_out_lines(char *dst, uint32_t max, uint32_t w);
#endif
