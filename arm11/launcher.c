#include <stdint.h>
#include "launcher.h"
#include "sdfs.h"
#include "apps.h"
#include "../kernel/app.h"
#include "elf.h"
#include "../kernel/sched.h"
#include "../kernel/vm.h"
#include "../kernel/palloc.h"
#include "../gfx/ui.h"

extern volatile uint32_t arm11_ms;
extern const uint8_t builtin_hello_start[], builtin_hello_end[];

static home_apps_t view;
static app_list_t list;
static home_app_row_t *rows;
static char (*subs)[48], (*extras)[40];
static int inited, init_failed;
static volatile int job;                     /* 0 idle, 1 scan, 2 launch */
static uint32_t out_seen;
static uint32_t t_start;

static void scpy(char *d, uint32_t cap, const char *s) { d[0] = 0; ui_cat(d, cap, s); }

static int init_mem(void)
{
    if (inited) return 0;
    if (init_failed) return -1;
    uint32_t ent_b = APPS_MAX * (uint32_t)sizeof(app_ent_t), ic_b = APPS_MAX * APP_ICON_PIXELS * 2u, row_b = APPS_MAX * (uint32_t)sizeof(home_app_row_t),
             sub_b = APPS_MAX * 48u, ex_b = APPS_MAX * 40u;
    ent_b = (ent_b + 3u) & ~3u; row_b = (row_b + 3u) & ~3u;
    uint32_t total = ent_b + ic_b + row_b + sub_b + ex_b, pages = (total + PAGE_SIZE - 1u) / PAGE_SIZE;
    uint32_t f = irq_save();
    uint32_t pa = pa_alloc(pages);
    irq_restore(f);
    if (!pa) { init_failed = 1; return -1; }
    volatile uint32_t *z = (volatile uint32_t *)(uintptr_t)pa;
    for (uint32_t i = 0; i < (pages * PAGE_SIZE) >> 2; i++) z[i] = 0;
    uint8_t *p = (uint8_t *)(uintptr_t)pa;
    apps_init(&list, (app_ent_t *)p, (uint16_t *)(void *)(p + ent_b));
    rows = (home_app_row_t *)(void *)(p + ent_b + ic_b);
    subs = (char (*)[48])(void *)(p + ent_b + ic_b + row_b);
    extras = (char (*)[40])(void *)(p + ent_b + ic_b + row_b + sub_b);
    inited = 1;
    return 0;
}

const home_apps_t *launcher_view(void) { return &view; }
int launcher_busy(void) { return job != 0; }
const char *launcher_entry_name(uint32_t i) { return inited && i < list.n ? list.e[i].name : ""; }

static void size_str(char *d, uint32_t cap, uint32_t sz)
{
    d[0] = 0;
    if (sz < 10240u) { ui_catu(d, cap, sz); ui_cat(d, cap, " bytes"); }
    else if (sz < (10u << 20)) { ui_catu(d, cap, sz >> 10); ui_cat(d, cap, " KB"); }
    else { ui_catu(d, cap, sz >> 20); ui_cat(d, cap, " MB"); }
}

static void build_rows(void)
{
    view.n_tessera = view.n_3dsx = view.n_title = 0;
    for (uint32_t i = 0; i < list.n; i++) {
        const app_ent_t *e = &list.e[i];
        home_app_row_t *r = &rows[i];
        char sz[24];
        size_str(sz, sizeof sz, e->size);
        subs[i][0] = 0; extras[i][0] = 0;
        if (e->kind == APPK_TITLE) {
            ui_cat(subs[i], 48, e->tid_hi == 0x00040002u ? "Installed demo" : "Installed game");
            ui_cat(extras[i], 40, "Title ID "); ui_cath(extras[i], 40, e->tid_hi); ui_cath(extras[i], 40, e->tid_lo);
            view.n_title++;
        } else if (e->kind == APPK_3DSX) {
            ui_cat(subs[i], 48, "Homebrew  "); ui_cat(subs[i], 48, sz);
            ui_cat(extras[i], 40, sz);
            view.n_3dsx++;
        } else {
            if (e->builtin) { ui_cat(subs[i], 48, "Tessera app  built in"); ui_cat(extras[i], 40, "Part of the firmware image"); }
            else { ui_cat(subs[i], 48, "Tessera app  "); ui_cat(subs[i], 48, sz); ui_cat(extras[i], 40, sz); }
            view.n_tessera++;
        }
        r->name = e->name; r->sub = subs[i]; r->kind = apps_kind_name(e->kind); r->path = e->path; r->extra = extras[i];
        r->icon565 = e->has_icon ? list.icons + (uint32_t)e->icon_slot * APP_ICON_PIXELS : 0;
        r->kind_id = e->kind; r->launchable = e->kind == APPK_TESSERA;
    }
    view.rows = rows; view.n = list.n;
}

static void scan_main(void *arg)
{
    (void)arg;
    apps_init(&list, list.e, list.icons);
    apps_add_builtin(&list, "Hello (built-in)", "builtin:hello");
    int rc = sdfs_mount();
    if (rc == 0) {
        apps_scan(sdfs_fat(), &list);
        build_rows();
        scpy(view.scan_msg, sizeof view.scan_msg, "");
        ui_catu(view.scan_msg, sizeof view.scan_msg, list.n); ui_cat(view.scan_msg, sizeof view.scan_msg, list.n == 1 ? " entry" : " entries");
        if (list.truncated) ui_cat(view.scan_msg, sizeof view.scan_msg, " (list is full)");
        if (list.errors) ui_cat(view.scan_msg, sizeof view.scan_msg, ", some folders unreadable");
        view.scan = APPS_SCAN_DONE;
    } else {
        build_rows();                                              /* the built-in app is still there */
        scpy(view.scan_msg, sizeof view.scan_msg, sdfs_error());
        view.scan = APPS_SCAN_FAILED;
    }
    view.gen++;
    job = 0;
}

void launcher_scan(void)
{
    if (job || init_mem()) return;
    job = 1;
    view.n = 0;                                                       /* the list is rebuilt: show "Scanning" instead of half-updated rows */
    view.scan = APPS_SCAN_RUNNING; scpy(view.scan_msg, sizeof view.scan_msg, "Scanning the SD card...");
    view.gen++;
    if (!kthread_create("scan", scan_main, 0, PRIO_NORMAL, 8, 1)) {
        job = 0; view.scan = APPS_SCAN_FAILED; scpy(view.scan_msg, sizeof view.scan_msg, "No thread for the scan"); view.gen++;
    }
}

/* ---- launching ---- */
static fat_file_t lfile;
static int mem_rd(void *ctx, uint32_t off, void *dst, uint32_t len)
{
    const uint8_t *s = ctx; uint8_t *d = dst;
    for (uint32_t i = 0; i < len; i++) d[i] = s[off + i];
    return 0;
}
static int sd_rd(void *ctx, uint32_t off, void *dst, uint32_t len)
{
    (void)ctx;
    return fat_fread(&lfile, off, dst, len) == (int32_t)len ? 0 : 1;
}

static void on_start(void)
{
    scpy(view.run_msg, sizeof view.run_msg, "Running ");
    ui_cat(view.run_msg, sizeof view.run_msg, view.run_msg2);       /* run_msg2 holds the name until the app is up */
    scpy(view.run_msg2, sizeof view.run_msg2, "Press B to stop it");
    view.run = APPS_RUN_RUNNING; view.gen++;
    t_start = arm11_ms;
}

static void launch_main(void *arg)
{
    uint32_t idx = (uint32_t)(uintptr_t)arg;
    app_ent_t e = list.e[idx];
    app_src_t src; app_result_t res;
    int ok = 1;
    scpy(view.run_msg2, sizeof view.run_msg2, e.name);              /* picked up by on_start */
    if (e.builtin) { src.read = mem_rd; src.ctx = (void *)(uintptr_t)builtin_hello_start; src.size = (uint32_t)(builtin_hello_end - builtin_hello_start); }
    else {
        fat_ent_t fe;
        fe.size = 0;
        if (sdfs_mount() || fat_lookup(sdfs_fat(), e.path, &fe) != FAT_OK || (fe.attr & FAT_ATTR_DIR) || fat_open(sdfs_fat(), &fe, &lfile) != FAT_OK) ok = 0;
        src.read = sd_rd; src.ctx = 0; src.size = fe.size;
    }
    if (!ok) {
        scpy(view.run_msg, sizeof view.run_msg, "Cannot open "); ui_cat(view.run_msg, sizeof view.run_msg, e.name);
        scpy(view.run_msg2, sizeof view.run_msg2, "SD read error"); view.run = APPS_RUN_FAILED; view.gen++; job = 0;
        return;
    }
    app_run(e.name, &src, 0, &res, on_start);
    uint32_t ms = arm11_ms - t_start;
    char *m = view.run_msg, *m2 = view.run_msg2;
    int cap = sizeof view.run_msg;
    int st = APPS_RUN_FAILED;                                       /* published last, so the UI never sees a state with half written text */
    scpy(m, cap, e.name); scpy(m2, cap, "");
    switch (res.result) {
    case APP_R_OK:
        st = APPS_RUN_OK; ui_cat(m, cap, " finished");
        ui_cat(m2, cap, "exit code "); ui_catu(m2, cap, res.exit_code); ui_cat(m2, cap, ", ran "); ui_catu(m2, cap, ms); ui_cat(m2, cap, " ms");
        break;
    case APP_R_KILLED:
        st = APPS_RUN_OK; ui_cat(m, cap, " stopped"); ui_cat(m2, cap, "ran "); ui_catu(m2, cap, ms); ui_cat(m2, cap, " ms");
        break;
    case APP_R_FAULT:
        ui_cat(m, cap, " crashed (the system is fine)");
        ui_cat(m2, cap, res.fault_kind == FK_DABT ? ((res.fault_status & 0xFu) == FSR_PERM_PAGE ? "forbidden data access at " : "bad data access at ")
                      : res.fault_kind == FK_PABT ? "forbidden code jump to " : "undefined instruction at ");
        ui_cath(m2, cap, res.fault_kind == FK_UNDEF ? res.fault_pc : res.fault_addr);
        break;
    case APP_R_LOADERR: ui_cat(m, cap, " cannot be loaded"); ui_cat(m2, cap, elf_strerror(res.elf_err)); break;
    case APP_R_NOMEM:   ui_cat(m, cap, " needs more memory"); break;
    case APP_R_IOERR:   ui_cat(m, cap, " could not be read"); ui_cat(m2, cap, "SD read error"); break;
    default:            ui_cat(m, cap, " did not start"); break;
    }
    view.run = st;
    view.gen++;
    job = 0;
}

int launcher_launch(uint32_t idx)
{
    if (!inited || idx >= list.n) return -2;
    if (job) return -1;
    if (list.e[idx].kind != APPK_TESSERA) return 1;
    job = 2;
    scpy(view.run_msg, sizeof view.run_msg, "Loading "); ui_cat(view.run_msg, sizeof view.run_msg, list.e[idx].name);
    view.run_msg2[0] = 0; view.nout = 0;
    view.run = APPS_RUN_LOADING; view.gen++;
    if (!kthread_create("launch", launch_main, (void *)(uintptr_t)idx, PRIO_NORMAL, 8, 1)) { job = 0; view.run = APPS_RUN_IDLE; view.gen++; return -1; }
    return 0;
}

void launcher_stop(void) { if (job == 2) app_stop(); }

void launcher_poll(void)
{
    uint32_t g = app_out_gen();
    if (g != out_seen) {
        out_seen = g;
        view.nout = app_out_lines(&view.out[0][0], HOME_OUT_LINES, HOME_OUT_W);
        view.gen++;
    }
}
