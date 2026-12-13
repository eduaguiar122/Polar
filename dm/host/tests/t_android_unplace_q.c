// The async give-back queue (dm/gfx/vk_android/vka_unplace_q.h; vka_mem.c DM_VK_UNPLACE_ASYNC):
// FIFO order incl. wrap-around, byte accounting, both caps refusing (the caller's inline
// backpressure signal), and an oversized single job refused even into an empty ring.
#include <stdio.h>
#include <stdint.h>
#include "../../gfx/vk_android/vka_unplace_q.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void) {
    enum { CAP = 4 };
    static vkup_ent storage[CAP];
    static int items[16];
    vkup_ring q;
    vkup_init(&q, storage, CAP);
    uint64_t b = 999;

    CHECK(vkup_pop(&q, &b) == NULL && b == 0, "empty pop is NULL/0");
    CHECK(q.count == 0 && q.queued_bytes == 0, "empty accounting");

    // can_enqueue decision table
    CHECK(vkup_can_enqueue(0, CAP, 0, 100, 1000) == 1, "empty accepts");
    CHECK(vkup_can_enqueue(CAP, CAP, 0, 1, 1000) == 0, "count cap refuses");
    CHECK(vkup_can_enqueue(0, CAP, 900, 100, 1000) == 1, "exactly at byte cap accepts");
    CHECK(vkup_can_enqueue(0, CAP, 901, 100, 1000) == 0, "byte cap refuses");
    CHECK(vkup_can_enqueue(0, CAP, 0, 1001, 1000) == 0, "oversized single job refused even when empty");
    CHECK(vkup_can_enqueue(0, CAP, 0, 1000, 1000) == 1, "single job at max accepts when empty");
    CHECK(vkup_can_enqueue(0, CAP, UINT64_MAX - 100, 100, UINT64_MAX) == 1, "exactly filling to UINT64_MAX does not wrap");
    CHECK(vkup_can_enqueue(0, CAP, UINT64_MAX - 99, 100, UINT64_MAX) == 0, "one byte over UINT64_MAX refused, no wrap");
    CHECK(vkup_can_enqueue(0, CAP, UINT64_MAX - 10, 100, 1000) == 0, "queued over a small cap refuses");

    // FIFO with wrap-around: push 0,1,2,3 (full), pop 0, push 4, pop 1,2, push 5,6, drain 3,4,5,6
    for (int i = 0; i < 4; i++) CHECK(vkup_push(&q, &items[i], (uint64_t)(i + 1) * 100, 1000) == 1, "push %d", i);
    CHECK(q.count == CAP && q.queued_bytes == 1000, "full: count/bytes");
    CHECK(vkup_push(&q, &items[4], 1, 1000) == 0, "push into full ring refused (backpressure)");
    CHECK(vkup_pop(&q, &b) == &items[0] && b == 100, "pop head 0");
    CHECK(vkup_push(&q, &items[4], 500, 2000) == 1, "push after pop (wraps)");
    CHECK(vkup_pop(&q, &b) == &items[1] && b == 200, "pop 1");
    CHECK(vkup_pop(&q, &b) == &items[2] && b == 300, "pop 2");
    CHECK(vkup_push(&q, &items[5], 10, 2000) == 1 && vkup_push(&q, &items[6], 20, 2000) == 1, "push 5,6");
    CHECK(q.count == 4 && q.queued_bytes == 400 + 500 + 10 + 20, "accounting after wrap");
    const int want[4] = {3, 4, 5, 6};
    const uint64_t wantb[4] = {400, 500, 10, 20};
    for (int i = 0; i < 4; i++) CHECK(vkup_pop(&q, &b) == &items[want[i]] && b == wantb[i], "drain %d in FIFO order", want[i]);
    CHECK(q.count == 0 && q.queued_bytes == 0, "drained accounting");
    CHECK(vkup_pop(&q, &b) == NULL && b == 0, "empty again");

    // Byte-cap backpressure through push itself (cap 64 MiB default shape, small numbers here)
    CHECK(vkup_push(&q, &items[7], 800, 1000) == 1, "push 800");
    CHECK(vkup_push(&q, &items[8], 201, 1000) == 0, "byte cap refuses through push");
    CHECK(vkup_push(&q, &items[8], 200, 1000) == 1, "exactly filling accepts through push");
    CHECK(q.queued_bytes == 1000, "at byte cap");
    CHECK(vkup_pop(&q, NULL) == &items[7] && vkup_pop(&q, NULL) == &items[8], "pop without bytes_out");
    CHECK(vkup_push(&q, &items[9], 1001, 1000) == 0, "oversized refused through push (inline for caller)");

    // zero-byte job is queueable (a pool whose segments were all shared away still finalizes fb_gone)
    CHECK(vkup_push(&q, &items[10], 0, 1000) == 1, "zero-byte job queues");
    CHECK(vkup_pop(&q, &b) == &items[10] && b == 0, "zero-byte job pops");
    printf("t_android_unplace_q: %d failures\n", fails);
    return fails != 0;
}
