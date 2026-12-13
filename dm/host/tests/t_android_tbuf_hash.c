// The buffer-texture content hash (dm/gfx/vk_android/vka_tbuf_hash.h; vka_tbuf.c via
// vka_tex_gw_hash in vka_tex.c): streaming in arbitrary chunks equals the one-shot hash the
// pre-Batch-1 tbuf_hash computed over a contiguous buffer; the head hash covers first+last
// bytes; the skip decision never fires for an in-flight GPU write (done < dirty fence).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../gfx/vk_android/vka_tbuf_hash.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// The Batch 3 four-lane algorithm, restated directly (independent loop over the same lanes/seeds/fold
// as vka_tbuf_hash.h; the chunked==oneshot checks and the oneshot4 cross-check below pin the two
// implementations to each other and to this reference).
static uint64_t ref_mix(uint64_t h, uint64_t w) {
    h ^= w * 0x87c37b91114253d5ull;
    return ((h << 31) | (h >> 33)) * 0x4cf5ad432745937full;
}
static uint64_t ref_hash(const uint8_t *p, size_t n0) {
    size_t n = n0;
    uint64_t h[4];
    h[0] = 0x9e3779b97f4a7c15ull ^ (uint64_t)n;
    h[1] = 0xc2b2ae3d27d4eb4full ^ ((uint64_t)n << 1) ^ 0x165667919e3779f9ull;
    h[2] = 0x85ebca77c2b2ae63ull ^ ((uint64_t)n << 2) ^ 0x27d4eb2f165667c5ull;
    h[3] = 0xbf58476d1ce4e5b9ull ^ ((uint64_t)n << 3) ^ 0x9fb21c651e98df25ull;
    size_t i = 0;
    for (; i + 32 <= n; i += 32)
        for (int l = 0; l < 4; l++) { uint64_t w; memcpy(&w, p + i + 8 * l, 8); h[l] = ref_mix(h[l], w); }
    for (; i + 8 <= n; i += 8) { uint64_t w; memcpy(&w, p + i, 8); h[0] = ref_mix(h[0], w); }
    if (i < n) { uint64_t w = 0; memcpy(&w, p + i, n - i); h[0] = ref_mix(h[0], w); }
    uint64_t hh = ref_mix(h[0], h[1] ^ 0xa0761d6478bd642full);
    hh = ref_mix(hh, h[2] ^ 0xe7037ed1a0b428dbull);
    hh = ref_mix(hh, h[3] ^ 0x8ebc6af09c88c6e3ull);
    hh ^= hh >> 29;
    hh *= 0xbf58476d1ce4e5b9ull;
    hh ^= hh >> 32;
    return hh;
}

int main(void) {
    static uint8_t buf[1048577 + 8];
    uint64_t s = 0x123456789abcdef0ull;
    for (size_t i = 0; i < sizeof buf; i++) { s = s * 6364136223846793005ull + 1442695040888963407ull; buf[i] = (uint8_t)(s >> 56); }

    const size_t sizes[] = {0, 1, 7, 8, 9, 15, 31, 32, 33, 63, 64, 65, 127, 65535, 65536, 65537, 262144, 1048577};
    const size_t splits[] = {1, 3, 7, 8, 9, 13, 31, 32, 33, 63, 64, 65, 127, 4096, 65536};
    for (size_t si = 0; si < sizeof sizes / sizeof *sizes; si++) {
        size_t n = sizes[si];
        uint64_t want = ref_hash(buf, n);
        CHECK(vktb_hash_oneshot(buf, n) == want, "oneshot n=%zu", n);
        CHECK(vktb_hash_oneshot(buf, n) == vktb_hash_oneshot4(buf, n), "oneshot == oneshot4 n=%zu", n);
        for (size_t ci = 0; ci < sizeof splits / sizeof *splits; ci++) {
            size_t chunk = splits[ci];
            vktb_hash_st st;
            vktb_hash_init(&st, n);
            for (size_t off = 0; off < n; off += chunk) {
                size_t take = n - off < chunk ? n - off : chunk;
                vktb_hash_update(&st, buf + off, take);
            }
            CHECK(vktb_hash_finish(&st) == want, "chunked n=%zu chunk=%zu", n, chunk);
        }
        // irregular split sequence
        vktb_hash_st st;
        vktb_hash_init(&st, n);
        size_t off = 0, k = 0;
        const size_t steps[] = {1, 63, 8, 4097, 2, 65536, 5};
        while (off < n) { size_t take = steps[k++ % 7]; if (take > n - off) take = n - off; vktb_hash_update(&st, buf + off, take); off += take; }
        CHECK(vktb_hash_finish(&st) == want, "irregular n=%zu", n);
    }
    // distinct buffers differ (sanity: the mix is not length-only); an empty update is a no-op
    CHECK(vktb_hash_oneshot(buf, 64) != vktb_hash_oneshot(buf + 1, 64), "content sensitivity");
    { vktb_hash_st st; vktb_hash_init(&st, 9); vktb_hash_update(&st, buf, 0); vktb_hash_update(&st, buf, 9);
      CHECK(vktb_hash_finish(&st) == ref_hash(buf, 9), "empty update"); }

    // head hash: first64 ++ last64, its own stream; sensitive to both ends, blind to the middle
    {   // n = 8192: first64 = buf[0..64), last64 = buf[n-64..n)
        uint64_t h1 = vktb_head_hash(buf, 64, buf + 8192 - 64, 64);
        uint64_t h1b = vktb_head_hash(buf, 64, buf + 8192 - 64, 64);
        CHECK(h1 == h1b, "head stable");
        uint8_t save = buf[8192 - 1];
        buf[8192 - 1] ^= 0xff;
        CHECK(vktb_head_hash(buf, 64, buf + 8192 - 64, 64) != h1, "head sees last byte");
        buf[8192 - 1] = save;
        save = buf[0];
        buf[0] ^= 0xff;
        CHECK(vktb_head_hash(buf, 64, buf + 8192 - 64, 64) != h1, "head sees first byte");
        buf[0] = save;
        save = buf[4096];
        buf[4096] ^= 0xff;
        CHECK(vktb_head_hash(buf, 64, buf + 8192 - 64, 64) == h1, "head blind to middle");
        buf[4096] = save;
        // the head stream is exactly oneshot over the concatenated 128 bytes
        uint8_t cat[128];
        memcpy(cat, buf, 64);
        memcpy(cat + 64, buf + 8192 - 64, 64);
        CHECK(h1 == ref_hash(cat, 128), "head == oneshot(first++last)");
        // short buffers: n1/n2 below 64 both feed
        CHECK(vktb_head_hash(buf, 10, buf + 10, 10) == ref_hash(buf, 20), "head short concat");
        CHECK(vktb_head_hash(buf, 0, buf, 0) == vktb_hash_oneshot(buf, 0), "head empty");
    }

    // skip decision: the critical fence rule first
    CHECK(!vktb_can_skip_refresh(1, 10, 9, 1, 1, 100, 4096ull << 10, 1), "dirty in-flight (done<dirty_fence) never skips");
    CHECK(!vktb_can_skip_refresh(1, 10, 0, 1, 1, 100, 4096ull << 10, 1), "dirty unsubmitted never skips");
    CHECK(vktb_can_skip_refresh(1, 10, 10, 1, 1, 100, 4096ull << 10, 1), "dirty landed (done==dirty_fence) may skip");
    CHECK(vktb_can_skip_refresh(1, 10, 11, 1, 1, 100, 4096ull << 10, 1), "dirty landed (done>dirty_fence) may skip");
    CHECK(!vktb_can_skip_refresh(1, 10, 10, 1, 1, 100, 4096ull << 10, 0), "allow_dirty=0 forbids dirty skip");
    CHECK(vktb_can_skip_refresh(0, 999, 0, 1, 1, 100, 4096ull << 10, 1), "clean ignores fences");
    CHECK(vktb_can_skip_refresh(0, 0, 0, 1, 1, 100, 4096ull << 10, 0), "clean with allow_dirty=0 still skips");
    CHECK(!vktb_can_skip_refresh(0, 0, 0, 0, 1, 100, 4096ull << 10, 1), "not laid");
    CHECK(!vktb_can_skip_refresh(0, 0, 0, 1, 0, 100, 4096ull << 10, 1), "no hash");
    CHECK(!vktb_can_skip_refresh(0, 0, 0, 1, 1, 0, 4096ull << 10, 1), "empty never skips");
    CHECK(vktb_can_skip_refresh(0, 0, 0, 1, 1, 4096ull << 10, 4096ull << 10, 1), "at cap");
    CHECK(!vktb_can_skip_refresh(0, 0, 0, 1, 1, (4096ull << 10) + 1, 4096ull << 10, 1), "over cap");
    CHECK(!vktb_can_skip_refresh(0, 0, 0, 1, 1, 100, 0, 1), "cap 0 = hashing off");
    // vktb_hash_oneshot4 (the gw_hash Tier 2 mixer, vka_tex.c): deterministic, non-zero, and sensitive
    // to any single-bit flip at the start, middle and end of every size (each lane must reach the
    // fold); shifted slices of the same buffer hash distinctly (no length-only degeneracy). The mixer
    // is runtime-only (stored and compared in-process), so no reference equality with oneshot is owed.
    {
        const size_t sizes4[] = {0, 1, 7, 8, 15, 31, 32, 33, 63, 64, 65, 127, 4096, 65537, 262144};
        for (size_t si = 0; si < sizeof sizes4 / sizeof *sizes4; si++) {
            size_t n = sizes4[si];
            uint64_t h = vktb_hash_oneshot4(buf, n);
            CHECK(h == vktb_hash_oneshot4(buf, n), "oneshot4 deterministic n=%zu", n);
            CHECK(h != 0, "oneshot4 non-zero n=%zu", n);
            if (!n) continue;
            const size_t poss[] = {0, n / 2, n - 1};
            for (size_t pi = 0; pi < 3; pi++) {
                uint8_t save = buf[poss[pi]];
                buf[poss[pi]] ^= 0x01u;
                CHECK(vktb_hash_oneshot4(buf, n) != h, "oneshot4 bit flip n=%zu pos=%zu", n, poss[pi]);
                buf[poss[pi]] = (uint8_t)(save ^ 0x80u);
                CHECK(vktb_hash_oneshot4(buf, n) != h, "oneshot4 high-bit flip n=%zu pos=%zu", n, poss[pi]);
                buf[poss[pi]] = save;
            }
            if (n >= 4096) {
                CHECK(vktb_hash_oneshot4(buf, n) != vktb_hash_oneshot4(buf + 1, n - 1), "oneshot4 shifted slice n=%zu", n);
                CHECK(vktb_hash_oneshot4(buf, n) != vktb_hash_oneshot4(buf + 4096, n - 4096), "oneshot4 far slice n=%zu", n);
            }
        }
        CHECK(vktb_hash_oneshot4(buf, 64) != vktb_hash_oneshot4(buf, 65), "oneshot4 length sensitivity");
        CHECK(vktb_hash_oneshot4(buf, 33) != vktb_hash_oneshot4(buf + 32, 33), "oneshot4 lane-content sensitivity");
    }
    printf("t_android_tbuf_hash: %d failures\n", fails);
    return fails != 0;
}
