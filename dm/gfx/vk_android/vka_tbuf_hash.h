// Streaming hash for buffer-texture contents (vka_tbuf.c, via vka_tex_gw_hash in vka_tex.c):
// four parallel mix lanes (vktb_hash_oneshot4's algorithm) computed over arbitrary chunk splits
// so buffers past the old 64 KiB cap hash without a whole-buffer copy. Plain C, no Vulkan:
// dm/host/tests/t_android_tbuf_hash.c checks chunked == one-shot == oneshot4 bit-for-bit.
#pragma once
#include <stdint.h>
#include <string.h>
#if defined(__aarch64__) && defined(__linux__)
#include <sys/auxv.h>
#ifndef HWCAP_CRC32
#define HWCAP_CRC32 (1u << 7)
#endif
static inline int vktb_has_crc32(void) {
    static int cached = -1;
    if (cached < 0) cached = (getauxval(AT_HWCAP) & HWCAP_CRC32) != 0;
    return cached;
}
// Hardware CRC32C bulk mixer for 32-byte blocks on ARM64: 4 parallel 32-bit CRC lanes (128 bits of state)
// running at DRAM bandwidth (~4-8x faster than scalar 64-bit multiply-rotate). Runtime-only in-process hashes;
// both streaming update() and oneshot4() call this exact helper so chunked == oneshot == oneshot4 stays exact.
__attribute__((noinline, target("crc")))
static void vktb_hash_bulk_32_crc(uint64_t h[4], const uint8_t *c, size_t nblocks) {
    uint32_t c0 = (uint32_t)h[0], c1 = (uint32_t)h[1], c2 = (uint32_t)h[2], c3 = (uint32_t)h[3];
    while (nblocks--) {
        uint64_t w0, w1, w2, w3;
        memcpy(&w0, c, 8);
        memcpy(&w1, c + 8, 8);
        memcpy(&w2, c + 16, 8);
        memcpy(&w3, c + 24, 8);
        c0 = __builtin_arm_crc32cd(c0, w0);
        c1 = __builtin_arm_crc32cd(c1, w1);
        c2 = __builtin_arm_crc32cd(c2, w2);
        c3 = __builtin_arm_crc32cd(c3, w3);
        c += 32;
    }
    h[0] = (h[0] & 0xffffffff00000000ull) | (uint64_t)c0;
    h[1] = (h[1] & 0xffffffff00000000ull) | (uint64_t)c1;
    h[2] = (h[2] & 0xffffffff00000000ull) | (uint64_t)c2;
    h[3] = (h[3] & 0xffffffff00000000ull) | (uint64_t)c3;
}
#endif

// Four independent accumulators over 32-byte strides (the same lanes and fold as
// vktb_hash_oneshot4 below, so arbitrary chunking through update() is bit-identical to
// vktb_hash_oneshot): the multiply-rotate latency of the mix chain is hidden by ILP instead of
// chaining per 8-byte word (~3-4x the serial mixer's throughput on ARM64). Runtime-only values
// (compared in-process, never persisted), so replacing the pre-Batch-3 serial mixer is safe.
// The tail holds the current incomplete 32-byte block; finish() folds a <32-byte remainder
// through lane 0 in order (whole words, then one zero-padded partial word), exactly as the
// one-shot remainder does.
typedef struct {
    uint64_t h[4];       // one mix state per lane (words 0,1,2,3 mod 4 of each 32-byte block)
    uint8_t tail[32];    // bytes of the current incomplete 32-byte block
    uint32_t tlen;       // 0..31
    uint64_t total;      // stream length the seeds were made from (kept for debugging)
} vktb_hash_st;

static inline uint64_t vktb_hash_mix_word(uint64_t h, uint64_t w) {
    h ^= w * 0x87c37b91114253d5ull;
    return ((h << 31) | (h >> 33)) * 0x4cf5ad432745937full;
}

static inline void vktb_hash_init(vktb_hash_st *st, uint64_t total_bytes) {
    st->h[0] = 0x9e3779b97f4a7c15ull ^ total_bytes;
    st->h[1] = 0xc2b2ae3d27d4eb4full ^ (total_bytes << 1) ^ 0x165667919e3779f9ull;
    st->h[2] = 0x85ebca77c2b2ae63ull ^ (total_bytes << 2) ^ 0x27d4eb2f165667c5ull;
    st->h[3] = 0xbf58476d1ce4e5b9ull ^ (total_bytes << 3) ^ 0x9fb21c651e98df25ull;
    st->tlen = 0;
    st->total = total_bytes;
}

static inline void vktb_hash_bulk_32(uint64_t h[4], const uint8_t *c, size_t nblocks) {
#if defined(__aarch64__) && defined(__linux__)
    if (vktb_has_crc32()) { vktb_hash_bulk_32_crc(h, c, nblocks); return; }
#endif
    uint64_t h0 = h[0], h1 = h[1], h2 = h[2], h3 = h[3];
    while (nblocks--) {
        uint64_t w0, w1, w2, w3;
        memcpy(&w0, c, 8);
        memcpy(&w1, c + 8, 8);
        memcpy(&w2, c + 16, 8);
        memcpy(&w3, c + 24, 8);
        h0 = vktb_hash_mix_word(h0, w0);
        h1 = vktb_hash_mix_word(h1, w1);
        h2 = vktb_hash_mix_word(h2, w2);
        h3 = vktb_hash_mix_word(h3, w3);
        c += 32;
    }
    h[0] = h0; h[1] = h1; h[2] = h2; h[3] = h3;
}

static inline void vktb_hash_block(vktb_hash_st *st, const uint8_t *c) {
    vktb_hash_bulk_32(st->h, c, 1);
}

static inline void vktb_hash_update(vktb_hash_st *st, const void *p, size_t n) {
    const uint8_t *c = (const uint8_t *)p;
    if (st->tlen) {   // top up the pending partial block first (only when one is pending)
        uint32_t take = 32u - st->tlen;
        if (take > n) take = (uint32_t)n;
        memcpy(st->tail + st->tlen, c, take);
        st->tlen += take;
        c += take;
        n -= take;
        if (st->tlen == 32) {
            vktb_hash_block(st, st->tail);
            st->tlen = 0;
        }
        if (st->tlen) return;   // the whole update went into the tail
    }
    size_t nblocks = n >> 5;
    if (nblocks) {
        vktb_hash_bulk_32(st->h, c, nblocks);
        c += nblocks << 5;
        n &= 31u;
    }
    if (n) {
        memcpy(st->tail, c, n);
        st->tlen = (uint32_t)n;
    }
}

static inline uint64_t vktb_hash_finish(vktb_hash_st *st) {
    const uint8_t *c = st->tail;
    size_t n = st->tlen;
    while (n >= 8) {   // the <32-byte remainder, folded through lane 0 in order
        uint64_t w;
        memcpy(&w, c, 8);
        st->h[0] = vktb_hash_mix_word(st->h[0], w);
        c += 8;
        n -= 8;
    }
    if (n) {
        uint64_t w = 0;
        memcpy(&w, c, n);   // the rest of the word reads as zero, as in the one-shot loop
        st->h[0] = vktb_hash_mix_word(st->h[0], w);
    }
    st->tlen = 0;
    uint64_t h = vktb_hash_mix_word(st->h[0], st->h[1] ^ 0xa0761d6478bd642full);
    h = vktb_hash_mix_word(h, st->h[2] ^ 0xe7037ed1a0b428dbull);
    h = vktb_hash_mix_word(h, st->h[3] ^ 0x8ebc6af09c88c6e3ull);
    h ^= h >> 29;   // final avalanche (murmur3-style), so every lane's bits reach every output bit
    h *= 0xbf58476d1ce4e5b9ull;
    h ^= h >> 32;
    return h;
}

static inline uint64_t vktb_hash_oneshot(const void *p, size_t n) {
    vktb_hash_st st;
    vktb_hash_init(&st, (uint64_t)n);
    vktb_hash_update(&st, p, n);
    return vktb_hash_finish(&st);
}

// DM_VK_GW_UNCHANGED_SKIP Tier 2 (vka_tex.c): four independent accumulators over 32-byte strides, so the
// multiply-rotate latency of vktb_hash_mix_word is hidden by ILP instead of chaining per 8-byte word
// (the single-accumulator chain measured ~1 B/cycle on ARM64 — hashing 5 MB/frame cost more CPU than
// the upload it skipped). Runtime-only value (stored and compared in the same process, never
// persisted). It is the same algorithm as the streaming hash above (identical seeds, lanes and
// fold), kept as its own entry point for the gw_hash callers. Distinct seeds per lane, length folded
// into every seed and again in the final avalanche: a flipped bit in any word changes its lane, and
// the fold propagates it to the result.
static inline uint64_t vktb_hash_oneshot4(const void *p, size_t n) {
    const uint8_t *c = (const uint8_t *)p;
    uint64_t hv[4] = {
        0x9e3779b97f4a7c15ull ^ (uint64_t)n,
        0xc2b2ae3d27d4eb4full ^ ((uint64_t)n << 1) ^ 0x165667919e3779f9ull,
        0x85ebca77c2b2ae63ull ^ ((uint64_t)n << 2) ^ 0x27d4eb2f165667c5ull,
        0xbf58476d1ce4e5b9ull ^ ((uint64_t)n << 3) ^ 0x9fb21c651e98df25ull,
    };
    size_t nblocks = n >> 5;
    if (nblocks) {
        vktb_hash_bulk_32(hv, c, nblocks);
        c += nblocks << 5;
        n &= 31u;
    }
    uint64_t h0 = hv[0], h1 = hv[1], h2 = hv[2], h3 = hv[3];
    while (n >= 8) {   // the <32-byte remainder, folded through lane 0 in order
        uint64_t w;
        memcpy(&w, c, 8);
        h0 = vktb_hash_mix_word(h0, w);
        c += 8;
        n -= 8;
    }
    if (n) {
        uint64_t w = 0;
        memcpy(&w, c, n);   // the rest of the word reads as zero, as in the one-shot loop
        h0 = vktb_hash_mix_word(h0, w);
    }
    uint64_t h = vktb_hash_mix_word(h0, h1 ^ 0xa0761d6478bd642full);
    h = vktb_hash_mix_word(h, h2 ^ 0xe7037ed1a0b428dbull);
    h = vktb_hash_mix_word(h, h3 ^ 0x8ebc6af09c88c6e3ull);
    h ^= h >> 29;   // final avalanche (murmur3-style), so every lane's bits reach every output bit
    h *= 0xbf58476d1ce4e5b9ull;
    h ^= h >> 32;
    return h;
}

// Fast-reject hash over a buffer's first and last bytes only (the first n1 bytes at first64 and
// the last n2 bytes at last64, n1/n2 <= 64 each; the two may overlap for small buffers): the same
// mixer over the conceptual stream first64[0..n1) ++ last64[0..n2) with total n1+n2. Stored with
// the full hash at copy time; a mismatch against the current head rejects without a full scan.
static inline uint64_t vktb_head_hash(const void *first64, size_t n1, const void *last64, size_t n2) {
    vktb_hash_st st;
    vktb_hash_init(&st, (uint64_t)(n1 + n2));
    vktb_hash_update(&st, first64, n1);
    vktb_hash_update(&st, last64, n2);
    return vktb_hash_finish(&st);
}

// May a timg refresh be skipped because its bytes provably match the copy in its image?
// dirty==0: the copy is known-current unless the frame expired it, and the hash (when the caller
// verified equality) proves the bytes unchanged. dirty==1: only when the dirtying GPU write is
// known landed (done_fence >= dirty_fence, the fence stamped when the write was recorded) and
// dirty-skipping is allowed; an in-flight or unsubmitted write (done < dirty_fence) must refresh.
static inline int vktb_can_skip_refresh(int dirty, uint64_t dirty_fence, uint64_t done_fence, int laid, int hash_ok, uint64_t bytes, uint64_t max_bytes, int allow_dirty) {
    if (dirty && (!allow_dirty || done_fence < dirty_fence)) return 0;
    return laid && hash_ok && bytes > 0 && bytes <= max_bytes;
}

// Adaptive hash backoff for large dynamic buffer textures (vka_tbuf.c, DM_VK_TBUF_HASH_ADAPT): a buffer
// that changed on VKTB_DYN_STREAK_TRIG consecutive hash checks is hashed only once per cooldown instead of
// every frame. Pure state machine (unit-tested in t_android_tbuf_hash.c); the caller keeps the state
// (streak/cool/last_fr, on the timg under g_mu) and acts on the decision.
enum { VKTB_DYN_MIN_BYTES = 65536 };   // buffers <= 64 KiB never enter cooldown (their hash is cheap)
enum { VKTB_DYN_STREAK_TRIG = 3 };     // consecutive changed checks that trigger a cooldown
enum { VKTB_DYN_HASH = 0, VKTB_DYN_SKIP_HASH = 1, VKTB_DYN_PROBE_HASH = 2 };   // vktb_dyn_decide outcomes
static inline int vktb_dyn_eligible(uint64_t bytes, int adapt_on) {   // may this buffer enter/serve cooldown?
    return adapt_on && bytes > (uint64_t)VKTB_DYN_MIN_BYTES;
}
static inline uint8_t vktb_dyn_cooldown(uint8_t streak) {   // bounded exponential schedule
    if (streak < VKTB_DYN_STREAK_TRIG) return 0;
    if (streak == 3) return 4;
    if (streak == 4) return 8;
    if (streak == 5) return 16;
    return 32;
}
static inline uint8_t vktb_dyn_streak_add(uint8_t streak) {   // saturating increment on a changed check
    return streak == 255u ? 255u : (uint8_t)(streak + 1u);
}
// One pending check's cooldown step: *cool/*last_fr are the caller's state (updated in place when the
// cooldown is decremented), fr the current frame. At most one decrement per frame (guarded by *last_fr),
// however often this is called within it. Returns VKTB_DYN_HASH when hashing should run normally (no
// cooldown, ineligible buffer, or adapt off), VKTB_DYN_SKIP_HASH while cooling (the caller still refreshes
// but must not hash: in pending that stores skip_hash in the memo, in refresh it skips the hash), and
// VKTB_DYN_PROBE_HASH on the frame the cooldown reaches 0 (the caller refreshes and hashes there, storing
// a fresh baseline the next frame's check compares against; repeated calls in that same frame stay PROBE).
static inline int vktb_dyn_decide(uint64_t bytes, int adapt_on, uint8_t *cool, uint64_t *last_fr, uint64_t fr) {
    if (!vktb_dyn_eligible(bytes, adapt_on)) return VKTB_DYN_HASH;
    if (!*cool)   // never cooling hashes normally; cooling that expired this frame (*last_fr == fr, set by the
        return (*last_fr && *last_fr == fr) ? VKTB_DYN_PROBE_HASH : VKTB_DYN_HASH;   // decrement) probes again if asked twice in it
    if (*last_fr != fr) { *last_fr = fr; (*cool)--; }
    return *cool ? VKTB_DYN_SKIP_HASH : VKTB_DYN_PROBE_HASH;
}
