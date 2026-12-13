// Streaming hash for buffer-texture contents (vka_tbuf.c, via vka_tex_gw_hash in vka_tex.c):
// the same 64-bit mix tbuf_hash() used on a contiguous buffer, computed over arbitrary chunk
// splits so buffers past the old 64 KiB cap hash without a whole-buffer copy. Plain C, no
// Vulkan: dm/host/tests/t_android_tbuf_hash.c checks chunked == one-shot.
#pragma once
#include <stdint.h>
#include <string.h>

typedef struct {
    uint64_t h;        // mix state over whole 8-byte words so far
    uint8_t tail[8];   // bytes of the current incomplete word
    uint32_t tailn;    // 0..7
} vktb_hash_st;

static inline uint64_t vktb_hash_mix_word(uint64_t h, uint64_t w) {
    h ^= w * 0x87c37b91114253d5ull;
    return ((h << 31) | (h >> 33)) * 0x4cf5ad432745937full;
}

static inline void vktb_hash_init(vktb_hash_st *st, uint64_t total_bytes) {
    st->h = 0x9e3779b97f4a7c15ull ^ total_bytes;
    st->tailn = 0;
}

static inline void vktb_hash_update(vktb_hash_st *st, const void *p, size_t n) {
    const uint8_t *c = (const uint8_t *)p;
    if (st->tailn) {   // top up the pending partial word first (only when one is pending)
        uint32_t take = 8u - st->tailn;
        if (take > n) take = (uint32_t)n;
        memcpy(st->tail + st->tailn, c, take);
        st->tailn += take;
        c += take;
        n -= take;
        if (st->tailn == 8) {
            uint64_t w;
            memcpy(&w, st->tail, 8);
            st->h = vktb_hash_mix_word(st->h, w);
            st->tailn = 0;
        }
        if (st->tailn) return;   // the whole update went into the tail
    }
    uint64_t h = st->h;
    while (n >= 8) {
        uint64_t w;
        memcpy(&w, c, 8);
        h = vktb_hash_mix_word(h, w);
        c += 8;
        n -= 8;
    }
    st->h = h;
    if (n) {
        memcpy(st->tail, c, n);
        st->tailn = (uint32_t)n;
    }
}

static inline uint64_t vktb_hash_finish(vktb_hash_st *st) {
    if (st->tailn) {
        uint64_t w = 0;
        memcpy(&w, st->tail, st->tailn);   // the rest of the word reads as zero, as in the one-shot loop
        st->h = vktb_hash_mix_word(st->h, w);
        st->tailn = 0;
    }
    return st->h;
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
// persisted), so its mixer need not match vktb_hash_oneshot. Distinct seeds per lane, length folded
// into every seed and again in the final avalanche: a flipped bit in any word changes its lane, and
// the fold propagates it to the result.
static inline uint64_t vktb_hash_oneshot4(const void *p, size_t n) {
    const uint8_t *c = (const uint8_t *)p;
    uint64_t h0 = 0x9e3779b97f4a7c15ull ^ (uint64_t)n;
    uint64_t h1 = 0xc2b2ae3d27d4eb4full ^ ((uint64_t)n << 1) ^ 0x165667919e3779f9ull;
    uint64_t h2 = 0x85ebca77c2b2ae63ull ^ ((uint64_t)n << 2) ^ 0x27d4eb2f165667c5ull;
    uint64_t h3 = 0xbf58476d1ce4e5b9ull ^ ((uint64_t)n << 3) ^ 0x9fb21c651e98df25ull;
    while (n >= 32) {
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
        n -= 32;
    }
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
