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
