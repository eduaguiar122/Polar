// Unreal console variables named in main's fixups (dm_ue_cvar: the rewriter's ue_cvar.py finds them; dm/tools/tests/test_ue_cvar.py tests the search) and the texture pool raise
// (dm_ue_cvar_tick): the values the host raises, keeps and leaves, and a main without the variable
#include "../hle_uecvar.c"
#include <assert.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

static module_t test_modules[1];
module_t *g_mod = test_modules;
int g_nmod;
static int writes;
void dm_guest_write_prepare(void *p, size_t n) { (void)p; assert(n == 4); writes++; }

enum { SIZE = 0x30000 };
static void cvar(const char *name, uint64_t off) { strcpy(g_mod[0].ue_cvar[g_mod[0].n_ue_cvar].name, name); g_mod[0].ue_cvar[g_mod[0].n_ue_cvar++].off = off; }

static void check(int which) {
    uint8_t *base = mmap(NULL, SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0); assert(base != MAP_FAILED);
    g_nmod = 1; strcpy(g_mod[0].name, "main"); g_mod[0].base = base; g_mod[0].size = SIZE;
    uint64_t obj = 0x205c8;
    cvar("t.MaxFPS", 0x20100);
    if (which != 1) cvar("r.Streaming.PoolSize", obj);                  // 1: the rewriter found no such variable (not registered, or registered twice)
    int32_t vals[2] = {200, 200};
    *(uintptr_t *)(base + obj + 0x10) = (uintptr_t)vals;
    setenv("DM_UE_TEXTURE_POOL", which == 2 ? "0" : "1000", 1);
    if (which == 1) { assert(!dm_ue_cvar("r.Streaming.PoolSize")); dm_ue_cvar_tick(); assert(vals[0] == 200 && writes == 0); return; }
    if (which == 2) { dm_ue_cvar_tick(); assert(vals[0] == 200 && vals[1] == 200 && writes == 0); return; }
    if (which == 3) {
        uint64_t obj_sp = 0x20600, obj_sh = 0x20640;
        cvar("r.ScreenPercentage", obj_sp);
        cvar("r.ShadowQuality", obj_sh);
        float sp_vals[2] = {100.0f, 100.0f};
        int32_t sh_vals[2] = {3, 3};
        *(uintptr_t *)(base + obj_sp + 0x10) = (uintptr_t)sp_vals;
        *(uintptr_t *)(base + obj_sh + 0x10) = (uintptr_t)sh_vals;
        setenv("DM_UE_TEXTURE_POOL", "0", 1);
        setenv("DM_UE_PERF", "1", 1);
        setenv("DM_UE_CVARS", "r.ScreenPercentage=70", 1);
        dm_ue_cvar_tick();
        assert(sp_vals[0] == 70.0f && sp_vals[1] == 70.0f);
        assert(sh_vals[0] == 2 && sh_vals[1] == 2);
        assert(writes == 4);
        dm_ue_cvar_tick(); assert(writes == 4);                        // idempotent
        sp_vals[0] = 100.0f; dm_ue_cvar_tick(); assert(sp_vals[0] == 70.0f && writes == 5);
        munmap(base, SIZE); return;
    }
    if (which == 4) {   // DM_UE_PERF=3 (extreme): ScreenPercentage 50, shadows off (MaxResolution 0 included), a float and a scale variable
        uint64_t obj_sp = 0x20600, obj_sh = 0x20640, obj_gm = 0x20680, obj_vd = 0x206c0, obj_mr = 0x20700;
        cvar("r.ScreenPercentage", obj_sp);
        cvar("r.ShadowQuality", obj_sh);
        cvar("r.TonemapperGamma", obj_gm);
        cvar("r.ViewDistanceScale", obj_vd);
        cvar("r.Shadow.MaxResolution", obj_mr);
        float sp_vals[2] = {100.0f, 100.0f}, gm_vals[2] = {2.2f, 2.2f}, vd_vals[2] = {1.0f, 1.0f};
        int32_t sh_vals[2] = {3, 3}, mr_vals[2] = {1024, 1024};
        *(uintptr_t *)(base + obj_sp + 0x10) = (uintptr_t)sp_vals;
        *(uintptr_t *)(base + obj_sh + 0x10) = (uintptr_t)sh_vals;
        *(uintptr_t *)(base + obj_gm + 0x10) = (uintptr_t)gm_vals;
        *(uintptr_t *)(base + obj_vd + 0x10) = (uintptr_t)vd_vals;
        *(uintptr_t *)(base + obj_mr + 0x10) = (uintptr_t)mr_vals;
        setenv("DM_UE_TEXTURE_POOL", "0", 1);
        setenv("DM_UE_PERF", "3", 1);
        unsetenv("DM_UE_CVARS");
        dm_ue_cvar_tick();
        assert(sp_vals[0] == 50.0f && sp_vals[1] == 50.0f);
        assert(sh_vals[0] == 0 && sh_vals[1] == 0);
        assert(gm_vals[0] == 2.0f && gm_vals[1] == 2.0f);
        assert(vd_vals[0] == 0.25f && vd_vals[1] == 0.25f);
        assert(mr_vals[0] == 0 && mr_vals[1] == 0);
        assert(writes == 10);
        dm_ue_cvar_tick(); assert(writes == 10);                        // idempotent
        mr_vals[0] = 1024; dm_ue_cvar_tick(); assert(writes == 11);     // the game set its own again
        munmap(base, SIZE); return;
    }
    assert(dm_ue_cvar("r.Streaming.PoolSize") == obj && dm_ue_cvar("t.MaxFPS") == 0x20100);
    assert(!dm_ue_cvar("r.Streaming.LimitPoolSizeToVRAM"));            // not named
    dm_ue_cvar_tick(); assert(vals[0] == 1000 && vals[1] == 1000 && writes == 2);
    dm_ue_cvar_tick(); assert(writes == 2);                            // already raised
    vals[0] = vals[1] = 200; dm_ue_cvar_tick(); assert(vals[0] == 1000 && writes == 4);   // the game set its device profile again
    vals[0] = 2000; vals[1] = -1; dm_ue_cvar_tick(); assert(vals[0] == 2000 && vals[1] == -1 && writes == 4);   // a larger pool and no pool size stay
    munmap(base, SIZE);
}

int main(void) {
    // Each process starts the one-time lookup with fresh state
    for (int i = 0; i < 5; i++) {
        pid_t p = fork(); assert(p >= 0);
        if (!p) { check(i); _exit(0); }
        int status; assert(waitpid(p, &status, 0) == p); assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }
    puts("Unreal console variables: named by the rewriter, the texture pool raised, kept and left as set, a missing variable left alone");
}
