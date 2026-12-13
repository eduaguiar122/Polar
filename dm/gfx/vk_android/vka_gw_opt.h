// Pure helpers for the GPU-write re-upload scan in vka_tex_prepare (vka_tex.c): coalescing
// landed gw_t ranges before the image scan, and the unchanged-skip decision. No Vulkan:
// dm/host/tests/t_android_gw_opt.c checks both.
#pragma once
#include <stdint.h>
#include <stdlib.h>

typedef struct { uint64_t lo, hi, seq; } vka_gwo_range;

static inline int vka_gwo_cmp(const void *a, const void *b) {
    const vka_gwo_range *x = (const vka_gwo_range *)a, *y = (const vka_gwo_range *)b;
    if (x->lo != y->lo) return x->lo < y->lo ? -1 : 1;
    if (x->hi != y->hi) return x->hi < y->hi ? -1 : 1;
    return 0;
}

// Sorts by lo and merges overlapping or adjacent ranges, keeping hi = max end and seq = max seq
// (the merged range covers every write the originals did, so stamping an image with the merged
// seq is at least as new). Returns the merged count.
static inline int vka_gwo_coalesce(vka_gwo_range *r, int n) {
    if (n <= 0) return 0;
    qsort(r, (size_t)n, sizeof *r, vka_gwo_cmp);
    int out = 0;
    for (int i = 1; i < n; i++) {
        if (r[i].lo <= r[out].hi) {
            if (r[i].hi > r[out].hi) r[out].hi = r[i].hi;
            if (r[i].seq > r[out].seq) r[out].seq = r[i].seq;
        } else {
            r[++out] = r[i];
        }
    }
    return out + 1;
}

enum { VKA_GWO_UPLOAD = 0, VKA_GWO_SKIP_MEMCMP = 1, VKA_GWO_SKIP_HASH = 2 };

// The gw scan's skip decision for one overlapping image: a pending (unlanded) write over it
// always uploads (its bytes are not final in guest memory). Otherwise exact bytes win first
// (Tier 1, last_mem retained), then the stored content hash (Tier 2, any size). memcmp_eq is
// only consulted when has_last_mem, hash_eq only when hash_ok (callers compute lazily).
static inline int vka_gwo_decide(int has_pending, int has_last_mem, int memcmp_eq, int hash_ok, int hash_eq) {
    if (has_pending) return VKA_GWO_UPLOAD;
    if (has_last_mem) return memcmp_eq ? VKA_GWO_SKIP_MEMCMP : VKA_GWO_UPLOAD;   // exact bytes proved different: never fall through to the hash tier
    if (hash_ok && hash_eq) return VKA_GWO_SKIP_HASH;
    return VKA_GWO_UPLOAD;
}
