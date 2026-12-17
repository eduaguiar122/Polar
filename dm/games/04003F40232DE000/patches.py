# Hyrule Warriors: Age of Imprisonment (04003F40232DE000): the rewriter's patches of this game's own builds.
# dm/tools/patch_nso.py loads every profile's patches.py; MATCH_STUBS as described there ("Registered patches").
from nso_asm import B


# Koei Tecmo's KTGL compressed stream reader splits a read into 16 KiB chunks and enqueues every CInflateTask before it enters its work-stealing
# drain loop. The tasks share one 16,000-slot slab (0x1f4000 / 0x80) whose callers do not check for NULL. With all six Switch 2 cores and fast
# storage (NVMe or a warm page cache), two concurrent shader-package loads of about 140-153 MB ask for 9,330 + 8,531 = 17,861 slots in one batch
# and dereference NULL while constructing a CInflateTask (the boot SIGSEGV at main+0x289bc). The stub caps each parallel batch at 512 chunks
# (8 MiB, at most 2,560 slots across 5 workers) and, after draining a batch, goes back to the parallel dispatch while full 16 KiB chunks remain.
# Ported from seedds/nxnative dm/tools/engine_patches.py ktgl_batch_inflate_tasks (MIT), where it is an engine-wide rule; here only this profile
# takes it, through MATCH_STUBS (Polar's engine_patches.py holds MATCH_CUTS only).
def ktgl_batch_inflate_tasks(ctx):
    cap_site = ctx.base + 0x84     # lsr x26, x24, #14
    loop_entry = ctx.base + 0x140  # ldr x24, [x20, #0x4030]
    next_site = ctx.base + 0x2a0   # subs x23, x23, x19
    ctx.site(cap_site, '1aff4ed3')
    ctx.site(loop_entry, '981a60f9')
    ctx.site(next_site, 'f70213eb')

    batch = 512
    lsr_x26_x24_14 = 0xd34eff1a
    cmp_x26_batch = 0xf100001f | (batch << 10) | (26 << 5)  # cmp x26, #512
    bls_skip_mov = 0x54000049                                # b.ls +8
    mov_w26_batch = 0x52800000 | (batch << 5) | 26           # mov w26, #512
    sub_x24_x23_x19 = 0xcb1302f8                             # sub x24, x23, x19
    subs_x23_x23_x19 = 0xeb1302f7                            # subs x23, x23, x19

    # Cap the first batch before the reader chooses between 0, 1 or parallel chunks
    cap_stub = ctx.here()
    ctx.emit(lsr_x26_x24_14)
    ctx.emit(cmp_x26_batch)
    ctx.emit(bls_skip_mov)
    ctx.emit(mov_w26_batch)
    ctx.emit(B(ctx.here(), cap_site + 4))

    # After draining a batch, loop while at least one full 16 KiB chunk remains
    next_stub = ctx.here()
    ctx.emit(sub_x24_x23_x19)
    ctx.emit(lsr_x26_x24_14)
    cbz_at = ctx.here()
    ctx.emit(0xb4000000 | (5 << 5) | 26)  # cbz x26, +20 (done)
    ctx.emit(cmp_x26_batch)
    ctx.emit(bls_skip_mov)
    ctx.emit(mov_w26_batch)
    ctx.emit(B(ctx.here(), loop_entry))
    assert ctx.here() == cbz_at + 20
    ctx.emit(subs_x23_x23_x19)
    ctx.emit(B(ctx.here(), next_site + 4))

    ctx.put(cap_site, [B(cap_site, cap_stub)], 'KTGL: cap parallel CInflateTask batch to 512 chunks')
    ctx.put(next_site, [B(next_site, next_stub)], 'KTGL: loop remaining 16 KiB chunks after draining CInflateTask batch')


MATCH_STUBS = {'main': [
    {'name': 'KTGL compressed stream parallel inflate batching',
     'size': 0x3b8,
     'fingerprints': ['79a55be4347acec26cd30842488e21ede0edb52068d8f4cf06493df296c2c1dc'],
     'stub': ktgl_batch_inflate_tasks},
]}

# How general each patch is and could be (dm/tools/docs_patches.py "Binding", listed in docs/agents/game-patches.md)
BINDING = [
    {'what': 'KTGL compressed stream parallel inflate batching', 'now': 'game', 'goal': 'engine', 'purpose': 'memory',
     'why': "KTGL's stream reader enqueues every 16 KiB CInflateTask of a read at once from a 16,000-slot slab it never checks; two large shader-package loads on fast storage overflow it",
     'blocked': "Polar's engine_patches.py has no engine-wide stub table yet, and no other KTGL game's reader has been reviewed against this fingerprint",
     'checked': "upstream seedds/nxnative's review of this build (function size and fingerprint, the 152.9 MB shader archive's batches); not yet run on Android"},
]
