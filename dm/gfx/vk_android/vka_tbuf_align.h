#pragma once
#include <stdint.h>

// Whether an unaligned buffer texture read is copied into aligned scratch for its texel buffer view (vka_tbuf.c). A view must start at a multiple of the
// device's minTexelBufferOffsetAlignment, which NVN does not require of a pool offset. A copy cannot carry a write back to guest memory, so writes are
// never copied; a buffer too large for a per-draw snapshot reads as an empty one instead. Host only: no ABI or chain version changes with this rule.
static inline int vka_tbuf_copy(int writes, uint64_t bytes, uint64_t off, uint32_t al) {
    return al > 1 && off % al != 0 && !writes && bytes && bytes <= (1u << 20);
}
// Whether a 2D/1D vkCmdCopyBufferToImage buffer-texture refresh should be staged through a 64-byte-aligned
// device-local buffer first (DM_VK_TBUF_ALIGN64, vka_tbuf.c). Adreno 650 / Turnip mishandles unaligned
// bufferOffset (e.g. UE4 FGlobalDynamicReadBuffer Niagara slabs at +0x1e0 / +0x460 / +0xda8 / +0xfd0) on
// 16384-wide 2D copies. Capped at 4 MiB so the single reusable staging buffer stays bounded on 8 GB phones.
enum { VKA_TBUF_B2I_ALIGN_MAX = 4u << 20 };
static inline int vka_tbuf_b2i_align(uint64_t bytes, uint64_t off, uint64_t opt_al) {
    uint64_t al = opt_al > 64 ? opt_al : 64;
    return bytes > 0 && bytes <= VKA_TBUF_B2I_ALIGN_MAX && (off % al) != 0;
}
