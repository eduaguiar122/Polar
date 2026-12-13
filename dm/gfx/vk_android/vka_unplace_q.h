// Pure bounded FIFO for async pool give-back jobs (vka_mem.c DM_VK_UNPLACE_ASYNC): detached placed
// segments wait here for the single "vk-unplace" worker instead of blocking the finalizing thread in
// the fence wait. No Vulkan, no pthread: the caller owns all locking (vka_mem.c g_qmu) and the job
// lifetime; this header only tracks count + queued bytes against caps so a churn burst can never
// accumulate unbounded VkDeviceMemory behind the worker on an 8 GB device — the caller runs the
// give-back inline (backpressure) whenever a push is refused. Host-tested by t_android_unplace_q.c.
#pragma once
#include <stdint.h>
#include <stddef.h>

typedef struct { void *item; uint64_t bytes; } vkup_ent;
typedef struct { vkup_ent *ents; int cap, head, count; uint64_t queued_bytes; } vkup_ring;

// May a job of job_bytes be queued? Within both caps. A single job larger than max_bytes is never
// queued (even into an empty ring): it runs inline on the caller thread, so one huge pool cannot
// pin the byte cap forever. Overflow-safe: job_bytes <= max_bytes is established before the sum test.
static inline int vkup_can_enqueue(int count, int cap, uint64_t queued_bytes, uint64_t job_bytes, uint64_t max_bytes) {
    if (count >= cap) return 0;
    if (job_bytes > max_bytes) return 0;
    if (queued_bytes > max_bytes - job_bytes) return 0;
    return 1;
}

static inline void vkup_init(vkup_ring *q, vkup_ent *storage, int cap) {
    q->ents = storage;
    q->cap = cap > 0 ? cap : 0;
    q->head = 0;
    q->count = 0;
    q->queued_bytes = 0;
}

// 1 = queued (FIFO tail), 0 = refused (caller applies backpressure: run inline). Caller holds the lock.
static inline int vkup_push(vkup_ring *q, void *item, uint64_t bytes, uint64_t max_bytes) {
    if (!q->cap || !vkup_can_enqueue(q->count, q->cap, q->queued_bytes, bytes, max_bytes)) return 0;
    q->ents[(q->head + q->count) % q->cap] = (vkup_ent){item, bytes};
    q->count++;
    q->queued_bytes += bytes;
    return 1;
}

// FIFO head, or NULL when empty (*bytes_out = 0). Caller holds the lock; the item is the caller's
// to free/process after the lock is dropped.
static inline void *vkup_pop(vkup_ring *q, uint64_t *bytes_out) {
    if (!q->count) { if (bytes_out) *bytes_out = 0; return NULL; }
    vkup_ent e = q->ents[q->head];
    q->head = (q->head + 1) % q->cap;
    q->count--;
    q->queued_bytes -= e.bytes;
    if (bytes_out) *bytes_out = e.bytes;
    return e.item;
}
