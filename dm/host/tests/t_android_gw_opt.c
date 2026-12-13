// The gw re-upload scan helpers (dm/gfx/vk_android/vka_gw_opt.h; vka_tex.c vka_tex_prepare):
// landed-range coalescing keeps the max seq of merged writes; the skip decision uploads whenever
// a write is pending, prefers the exact Tier 1 memcmp, then the Tier 2 content hash.
#include <stdio.h>
#include "../../gfx/vk_android/vka_gw_opt.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void expect(const vka_gwo_range *r, int i, uint64_t lo, uint64_t hi, uint64_t seq) {
    CHECK(r[i].lo == lo && r[i].hi == hi && r[i].seq == seq, "range %d = [%#llx,%#llx] seq %llu, want [%#llx,%#llx] seq %llu",
          i, (unsigned long long)r[i].lo, (unsigned long long)r[i].hi, (unsigned long long)r[i].seq,
          (unsigned long long)lo, (unsigned long long)hi, (unsigned long long)seq);
}

int main(void) {
    CHECK(vka_gwo_coalesce(NULL, 0) == 0, "empty");
    {   // single, untouched
        vka_gwo_range r[] = {{0x1000, 0x2000, 7}};
        CHECK(vka_gwo_coalesce(r, 1) == 1, "single count");
        expect(r, 0, 0x1000, 0x2000, 7);
    }
    {   // overlapping merges, max seq and max hi; unsorted input sorts by lo
        vka_gwo_range r[] = {{0x3000, 0x3800, 3}, {0x1000, 0x2800, 9}, {0x2000, 0x3400, 5}};
        CHECK(vka_gwo_coalesce(r, 3) == 1, "overlap count");
        expect(r, 0, 0x1000, 0x3800, 9);
    }
    {   // adjacent (hi == next lo) merges
        vka_gwo_range r[] = {{0x2000, 0x3000, 4}, {0x1000, 0x2000, 2}};
        CHECK(vka_gwo_coalesce(r, 2) == 1, "adjacent count");
        expect(r, 0, 0x1000, 0x3000, 4);
    }
    {   // disjoint stays split, ordered by lo, seqs preserved per range
        vka_gwo_range r[] = {{0x5000, 0x6000, 1}, {0x1000, 0x2000, 8}, {0x3000, 0x4000, 2}};
        CHECK(vka_gwo_coalesce(r, 3) == 3, "disjoint count");
        expect(r, 0, 0x1000, 0x2000, 8);
        expect(r, 1, 0x3000, 0x4000, 2);
        expect(r, 2, 0x5000, 0x6000, 1);
    }
    {   // containment: inner range absorbed, outer hi/seq kept
        vka_gwo_range r[] = {{0x1000, 0x9000, 1}, {0x2000, 0x3000, 12}, {0x8000, 0x8100, 3}};
        CHECK(vka_gwo_coalesce(r, 3) == 1, "contained count");
        expect(r, 0, 0x1000, 0x9000, 12);
    }
    {   // a chain merging only after sorting joins all three; a gap of 1 byte does not merge
        vka_gwo_range r[] = {{0x3000, 0x4000, 1}, {0x1000, 0x2000, 2}, {0x2000, 0x3000, 3}, {0x4001, 0x5000, 4}};
        CHECK(vka_gwo_coalesce(r, 4) == 2, "chain+gap count");
        expect(r, 0, 0x1000, 0x4000, 3);
        expect(r, 1, 0x4001, 0x5000, 4);
    }
    {   // max seq wins even when it is not the widest range
        vka_gwo_range r[] = {{0x1000, 0x5000, 1}, {0x4000, 0x6000, 99}};
        CHECK(vka_gwo_coalesce(r, 2) == 1, "seq count");
        expect(r, 0, 0x1000, 0x6000, 99);
    }

    // decision matrix: pending always uploads, whatever the comparisons say
    CHECK(vka_gwo_decide(1, 1, 1, 1, 1) == VKA_GWO_UPLOAD, "pending beats tier1+tier2");
    CHECK(vka_gwo_decide(1, 0, 0, 1, 1) == VKA_GWO_UPLOAD, "pending beats hash");
    // tier 1 exact
    CHECK(vka_gwo_decide(0, 1, 1, 0, 0) == VKA_GWO_SKIP_MEMCMP, "memcmp equal, no hash");
    CHECK(vka_gwo_decide(0, 1, 1, 1, 1) == VKA_GWO_SKIP_MEMCMP, "memcmp preferred over hash");
    CHECK(vka_gwo_decide(0, 1, 0, 0, 0) == VKA_GWO_UPLOAD, "memcmp differs, no hash");
    // tier 2 hash (the >128 KiB / BC case: no last_mem retained)
    CHECK(vka_gwo_decide(0, 0, 0, 1, 1) == VKA_GWO_SKIP_HASH, "hash equal, no last_mem");
    CHECK(vka_gwo_decide(0, 1, 0, 1, 1) == VKA_GWO_UPLOAD, "memcmp proved different: hash tier never consulted");
    CHECK(vka_gwo_decide(0, 0, 0, 1, 0) == VKA_GWO_UPLOAD, "hash differs");
    CHECK(vka_gwo_decide(0, 0, 0, 0, 0) == VKA_GWO_UPLOAD, "neither proof");
    CHECK(vka_gwo_decide(0, 1, 0, 0, 1) == VKA_GWO_UPLOAD, "hash_eq without hash_ok ignored");
    printf("t_android_gw_opt: %d failures\n", fails);
    return fails != 0;
}
