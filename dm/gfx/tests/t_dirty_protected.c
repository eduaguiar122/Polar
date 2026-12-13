// nvn_dirty_span_all_protected (dm/gfx/nvn/nvn_dirty.c): the lockless fast path behind the gw
// unchanged-skip's stamp-protect-read (vka_tex.c). 1 only when every covered page is strictly
// PG_PROT through the kept span handle; 0 for unprotected/released pages, a missing handle, or a
// range the handle does not hold (every 0 makes the caller fall back to nvn_dirty_protect).
#include "../nvn/nvn_dirty.h"
#include "../../host/dm.h"
#include <sys/mman.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

module_t *g_mod;
int g_nmod;
module_t *module_of(const void *p) { (void)p; return NULL; }
void crash_install(void);

static int g_fail;
#define EXPECT(name, want, got) do { \
    long long want_ = (long long)(want), got_ = (long long)(got); \
    printf("%-52s expected %-4lld → got %-4lld %s\n", name, want_, got_, want_ == got_ ? "✓" : "✗"); \
    if (want_ != got_) g_fail++; \
} while (0)

int main(void) {
    crash_install();
    alarm(30);
    size_t pg = (size_t)getpagesize();
    uint8_t *p = mmap(NULL, 4 * pg, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED) { perror("mmap"); exit(2); }
    nvn_dirty_add_range(p, 4 * pg);
    const void *span = nvn_dirty_span(p, 4 * pg);
    EXPECT("span found", 1, span != NULL);
    EXPECT("nothing protected yet", 0, nvn_dirty_span_all_protected(span, p, 4 * pg));
    EXPECT("NULL handle never protected", 0, nvn_dirty_span_all_protected(NULL, p, 4 * pg));
    EXPECT("empty range never protected", 0, nvn_dirty_span_all_protected(span, p, 0));
    EXPECT("past the handle's end", 0, nvn_dirty_span_all_protected(span, p + 3 * pg, 2 * pg));
    EXPECT("before the handle's start", 0, nvn_dirty_span_all_protected(span, p - pg, pg));

    nvn_dirty_protect(p, 4 * pg);
    EXPECT("all pages protected", 1, nvn_dirty_span_all_protected(span, p, 4 * pg));
    EXPECT("protected subrange", 1, nvn_dirty_span_all_protected(span, p + pg, 2 * pg));
    EXPECT("protected single page", 1, nvn_dirty_span_all_protected(span, p + 3 * pg, pg));
    EXPECT("unaligned tail page", 1, nvn_dirty_span_all_protected(span, p + 3 * pg + 1, pg - 1));

    // A host pre-write releases exactly the written page (no fault run): the whole range is no
    // longer all-protected, the untouched prefix still is.
    uint64_t stamp = nvn_dirty_now();
    dm_guest_write_prepare(p + 2 * pg, pg);
    p[2 * pg] = 0x5a;
    EXPECT("host write seen by since_span", 1, nvn_dirty_since_span(span, p, 4 * pg, stamp));
    EXPECT("released page breaks all-protected", 0, nvn_dirty_span_all_protected(span, p, 4 * pg));
    EXPECT("untouched prefix still protected", 1, nvn_dirty_span_all_protected(span, p, 2 * pg));

    // Re-protect, then a direct write faults: the fault releases its run, so all-protected drops.
    nvn_dirty_protect(p, 4 * pg);
    EXPECT("re-protected", 1, nvn_dirty_span_all_protected(span, p, 4 * pg));
    p[0] = 0x63;
    EXPECT("faulting write seen by since_span", 1, nvn_dirty_since_span(span, p, 4 * pg, stamp));
    EXPECT("fault released the range", 0, nvn_dirty_span_all_protected(span, p, 4 * pg));

    nvn_dirty_protect(p, 4 * pg);
    EXPECT("protected again", 1, nvn_dirty_span_all_protected(span, p, 4 * pg));
    nvn_dirty_remove_range(p);
    EXPECT("retired range never protected", 0, nvn_dirty_span_all_protected(span, p, 4 * pg));
    printf("t_dirty_protected: %s (%d failures)\n", g_fail ? "FAIL" : "PASS", g_fail);
    return g_fail != 0;
}
