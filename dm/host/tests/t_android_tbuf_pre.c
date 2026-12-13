// The submission-start pre-refresh bookkeeping (dm/gfx/vk_android/vka_tbuf_pre.h; vka_tbuf.c
// DM_VK_TBUF_PREREFRESH): deduped (id, dim) observation keeping the earliest submission of the
// frame, frame rotation cur -> prev, per-submission sub increments, cap saturation, and the
// tentative-valid rule (same submission only; draw-confirmed always valid).
#include <stdio.h>
#include "../../gfx/vk_android/vka_tbuf_pre.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int find_ent(const vktp_ent *ents, int n, int id, uint8_t dim) {
    for (int i = 0; i < n; i++) if (ents[i].id == id && ents[i].dim == dim) return i;
    return -1;
}

int main(void) {
    static vktp_state s;
    vktp_init(&s);
    CHECK(s.cur_n == 0 && s.prev_n == 0 && s.cur_fr == 0 && s.sub == 0, "init empty");

    // Frame 1, submission 0: observe A(dim1), B(dim2), A again (dedup keeps sub 0)
    vktp_begin_sub(&s, 1);
    CHECK(s.sub == 0 && s.cur_fr == 1 && s.prev_n == 0, "frame 1 sub 0");
    CHECK(vktp_observe(&s, 10, 1) == 1 && vktp_observe(&s, 20, 2) == 1 && vktp_observe(&s, 10, 1) == 1, "observe A,B,A");
    CHECK(s.cur_n == 2, "deduped to 2");
    int ia = find_ent(s.cur, s.cur_n, 10, 1);
    CHECK(ia >= 0 && s.cur[ia].sub == 0, "A at sub 0");

    // Same frame, submission 1: B again (keeps sub 0), C first seen at sub 1
    vktp_begin_sub(&s, 1);
    CHECK(s.sub == 1, "sub increments within frame");
    CHECK(vktp_observe(&s, 20, 2) == 1 && vktp_observe(&s, 30, 1) == 1, "observe B again, C new");
    CHECK(s.cur_n == 3, "3 entries");
    int ib = find_ent(s.cur, s.cur_n, 20, 2), ic = find_ent(s.cur, s.cur_n, 30, 1);
    CHECK(ib >= 0 && s.cur[ib].sub == 0, "B keeps earliest sub 0");
    CHECK(ic >= 0 && s.cur[ic].sub == 1, "C at sub 1");
    // same id other dim is a distinct entry
    CHECK(vktp_observe(&s, 10, 2) == 1 && s.cur_n == 4, "same id, other dim: distinct");

    // Frame 2: rotation cur -> prev, sub resets; entries observed now land in cur at sub 0
    vktp_begin_sub(&s, 2);
    CHECK(s.sub == 0 && s.cur_fr == 2, "frame 2 sub 0");
    CHECK(s.prev_n == 4 && s.cur_n == 0, "rotated: prev 4, cur empty");
    CHECK(find_ent(s.prev, s.prev_n, 10, 1) >= 0 && s.prev[find_ent(s.prev, s.prev_n, 10, 1)].sub == 0, "prev A sub 0");
    CHECK(find_ent(s.prev, s.prev_n, 30, 1) >= 0 && s.prev[find_ent(s.prev, s.prev_n, 30, 1)].sub == 1, "prev C sub 1");
    CHECK(vktp_observe(&s, 10, 1) == 1 && s.cur_n == 1 && s.cur[0].sub == 0, "frame 2 observe starts fresh");

    // Frame 3 with an empty frame 2 tail: rotation replaces prev wholesale (no stale accumulation)
    vktp_begin_sub(&s, 3);
    CHECK(s.prev_n == 1 && find_ent(s.prev, s.prev_n, 10, 1) >= 0, "prev replaced by frame 2's cur");
    CHECK(find_ent(s.prev, s.prev_n, 30, 1) < 0, "frame-1-only entries pruned");

    // tentative_valid: draw-confirmed always; tentative only in its stamping submission
    CHECK(vktp_tentative_valid(0, 0, 0) == 1 && vktp_tentative_valid(0, 5, 9) == 1, "non-tentative always valid");
    CHECK(vktp_tentative_valid(1, 2, 2) == 1, "tentative same sub valid");
    CHECK(vktp_tentative_valid(1, 2, 3) == 0, "tentative later sub invalid");
    CHECK(vktp_tentative_valid(1, 2, 1) == 0, "tentative earlier sub invalid");

    // Cap saturation: distinct entries fill to VKTP_CAP, further observes refuse without overflow;
    // a repeat of a present entry still succeeds when full.
    static vktp_state t;
    vktp_init(&t);
    vktp_begin_sub(&t, 1);
    int refused = 0;
    for (int i = 0; i < VKTP_CAP + 37; i++) refused += !vktp_observe(&t, 1000 + i, 1);
    CHECK(t.cur_n == VKTP_CAP, "fills exactly to cap");
    CHECK(refused == 37, "overflow observes refused (%d)", refused);
    CHECK(vktp_observe(&t, 1000, 1) == 1, "present entry still ok when full");
    CHECK(find_ent(t.cur, t.cur_n, 1000 + VKTP_CAP - 1, 1) >= 0, "last in-cap entry present");
    CHECK(find_ent(t.cur, t.cur_n, 1000 + VKTP_CAP, 1) < 0, "first over-cap entry absent");
    printf("t_android_tbuf_pre: %d failures\n", fails);
    return fails != 0;
}
