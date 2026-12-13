// Pure bookkeeping for submission-start buffer-texture pre-refresh (vka_tbuf.c
// DM_VK_TBUF_PREREFRESH): which (id, dim) buffer textures real draws actually used, per frame and
// per submission within the frame. No Vulkan, no pthread, no allocation: fixed-capacity tables the
// caller owns (zero-malloc; saturation drops new entries, never overflows).
//
// Model: during a frame, vktp_observe() records each buffer texture a real draw/dispatch reads
// (deduped by (id, dim), keeping the earliest submission index `sub` at which it was first used
// this frame). At the first submission of the next frame the lists rotate (cur -> prev) and the
// pre-refresh re-checks the prev entries whose sub matches the new submission index, refreshing
// the pending ones in one batch outside any render pass. Entries not observed again this frame
// self-prune at the next rotation. A pre-refreshed copy is only *tentative*: it may be trusted
// fast-path at a draw in the same submission it was stamped in, and must be re-proven by hash in
// any later submission of the frame (a CPU write between submissions is caught by the hash gate,
// never by the tentative copy) — vktp_tentative_valid encodes exactly that rule.
#pragma once
#include <stdint.h>
#include <string.h>

#define VKTP_CAP 512   // per-frame used-set capacity (steady mall working set is ~300 buffer textures)

typedef struct { int id; uint8_t dim; uint32_t sub; } vktp_ent;
typedef struct {
    vktp_ent cur[VKTP_CAP]; int cur_n;   // observed this frame (earliest sub kept per (id, dim))
    vktp_ent prev[VKTP_CAP]; int prev_n; // last frame's set, eligible for pre-refresh
    uint64_t cur_fr;                     // frame stamp of cur (0 = none yet; frames are counter+1)
    uint32_t sub;                        // submission index within cur_fr (0 at frame start)
} vktp_state;

static inline void vktp_init(vktp_state *s) { memset(s, 0, sizeof *s); }

// Record a real draw/dispatch use at the current (frame, sub). Deduped: an (id, dim) already in
// cur keeps its earliest sub. Returns 1 if recorded (or already present), 0 if the table is full.
static inline int vktp_observe(vktp_state *s, int id, uint8_t dim) {
    for (int i = 0; i < s->cur_n; i++) if (s->cur[i].id == id && s->cur[i].dim == dim) return 1;
    if (s->cur_n >= VKTP_CAP) return 0;
    s->cur[s->cur_n++] = (vktp_ent){id, dim, s->sub};
    return 1;
}

// Submission boundary: on frame advance rotate cur -> prev, clear cur, sub = 0; on further
// submissions within the same frame just increment sub. Called once per submission start
// (vka_tbuf_prerefresh, in vka_tex_prepare) — also when pre-refresh is switched off, so the
// observed sets stay live and toggling it on takes effect next frame.
static inline void vktp_begin_sub(vktp_state *s, uint64_t fr) {
    if (fr != s->cur_fr) {
        memcpy(s->prev, s->cur, sizeof(vktp_ent) * (size_t)s->cur_n);
        s->prev_n = s->cur_n;
        s->cur_n = 0;
        s->sub = 0;
        s->cur_fr = fr;
    } else {
        s->sub++;
    }
}

// A tentative (pre-refreshed) stamp may be trusted only in the submission that stamped it;
// a draw-confirmed entry (tentative == 0) is always valid.
static inline int vktp_tentative_valid(int tentative, uint32_t stamped_sub, uint32_t cur_sub) {
    return !tentative || stamped_sub == cur_sub;
}
