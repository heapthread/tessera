#ifndef TESSERA_KTEST_H
#define TESSERA_KTEST_H
#include <stdint.h>
enum { KT_PENDING = 0, KT_RUNNING, KT_PASS, KT_FAIL, KT_SKIP };
#define KT_MAX 32u
typedef struct { const char *name; volatile uint8_t st; char info[30]; } ktest_res_t;
extern ktest_res_t ktest_res[KT_MAX];
extern volatile uint32_t ktest_count, ktest_done;       /* ktest_done: set when the whole run has finished */
void ktest_thread(void *arg);                           /* kernel thread entry */
/* platform tests (weak default: skipped). Return 1 pass, 0 fail, -1 skip; fill info (<= 29 chars). */
int ktest_hw(char *info);
#endif
