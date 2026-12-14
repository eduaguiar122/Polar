// Unreal console variables found by their registered names: the texture streaming pool (ue_texture_pool / DM_UE_TEXTURE_POOL) and general UE4/UE5 renderer performance overrides
// (DM_UE_PERF=1|2|3 presets and DM_UE_CVARS="name=val,...").
// The rewriter finds each TAutoConsoleVariable the host may write in main (dm/tools/ue_cvar.py: its static constructor's registration, in any Unreal 4 / 5 build) and names it in main's
// fixups (UE_CVAR:<name>); the object holds at +0x10 the pointer to the variable's value, the game thread's copy, then the render thread's. Called on every present (hle_nvn.c)
#include "hle.h"
#include <math.h>

static int rd(uint64_t a, void *out, size_t n) { return a >= 0x1000 && !plat_mem_read(a, out, n); }

// main's offset of the TAutoConsoleVariable registered under `name`, 0 if the rewriter found none (not an Unreal main, not one of ue_cvar.py's NAMES, or registered at two objects)
uint64_t dm_ue_cvar_ex(const char *name, uint8_t *is_ref) {
    if (is_ref) *is_ref = 0;
    for (int i = 0; i < g_nmod; i++) if (!strcmp(g_mod[i].name, "main"))
        for (int k = 0; k < g_mod[i].n_ue_cvar; k++) if (!strcmp(g_mod[i].ue_cvar[k].name, name)) {
            if (is_ref) *is_ref = g_mod[i].ue_cvar[k].is_ref;
            return g_mod[i].ue_cvar[k].off;
        }
    return 0;
}
uint64_t dm_ue_cvar(const char *name) { return dm_ue_cvar_ex(name, NULL); }

static uint8_t *main_base(void) {
    for (int i = 0; i < g_nmod; i++) if (!strcmp(g_mod[i].name, "main")) return g_mod[i].base;
    return NULL;
}

// General UE4/UE5 direct-renderer CVar overrides: DM_UE_PERF=1 (balanced / less heat), =2 (performance) or =3 (extreme: a PC "potato" Engine.ini's values, see the preset below), plus DM_UE_CVARS="name=val,..." (overrides preset or works standalone).
enum { UE_I32 = 0, UE_F32 = 1 };
typedef struct { const char *name; uint8_t kind; float lo, hi; } ue_spec_t;
static const ue_spec_t k_ue_specs[] = {
    { "r.ScreenPercentage",                 UE_F32, 25.0f,  200.0f },
    { "r.DynamicRes.OperationMode",         UE_I32,  0.0f,    2.0f },
    { "r.DynamicRes.MinScreenPercentage",   UE_F32, 25.0f,  200.0f },
    { "r.DynamicRes.MaxScreenPercentage",   UE_F32, 25.0f,  200.0f },
    { "r.ShadowQuality",                    UE_I32,  0.0f,    5.0f },
    { "r.Shadow.MaxResolution",             UE_I32, 0.0f, 4096.0f },
    { "r.Shadow.CSM.MaxCascades",           UE_I32,  0.0f,    8.0f },
    { "r.Shadow.DistanceScale",             UE_F32,  0.0f,    4.0f },
    { "r.AmbientOcclusionLevels",           UE_I32,  0.0f,    3.0f },
    { "r.BloomQuality",                     UE_I32,  0.0f,    5.0f },
    { "r.DepthOfFieldQuality",              UE_I32,  0.0f,    4.0f },
    { "r.MotionBlurQuality",                UE_I32,  0.0f,    4.0f },
    { "r.AntiAliasingMethod",               UE_I32,  0.0f,    4.0f },
    { "r.Fog",                              UE_I32,  0.0f,    1.0f },
    { "r.ViewDistanceScale",                UE_F32,  0.1f,    4.0f },
    { "foliage.LODDistanceScale",           UE_F32,  0.1f,    4.0f },
    { "r.StaticMeshLODDistanceScale",       UE_F32,  0.1f,    4.0f },
    // the DM_UE_PERF=3 extremes (ue_cvar.py NAMES): kinds are the variables' UE
    // types where known; a variable written 0 by the preset reads the same bits
    // either way, so its kind only shapes the log text and the accepted range
    { "r.SecondaryScreenPercentage.GameViewport", UE_F32, 25.0f, 200.0f },
    { "r.Upscale.Quality",                  UE_I32,  0.0f,    6.0f },
    { "r.PostProcessAAQuality",             UE_I32,  0.0f,    6.0f },
    { "r.LensFlareQuality",                 UE_I32,  0.0f,    6.0f },
    { "r.FastBlurThreshold",                UE_F32,  0.0f,   10.0f },
    { "r.EyeAdaptationQuality",             UE_I32,  0.0f,    6.0f },
    { "r.SceneColorFringeQuality",          UE_I32,  0.0f,    6.0f },
    { "r.Tonemapper.Quality",               UE_I32,  0.0f,    6.0f },
    { "r.TonemapperGamma",                  UE_F32,  0.1f,    5.0f },
    { "r.Tonemapper.GrainQuantization",     UE_F32,  0.0f,    1.0f },
    { "r.AmbientOcclusionRadiusScale",      UE_F32,  0.0f,    4.0f },
    { "r.SSR.Quality",                      UE_I32,  0.0f,    6.0f },
    { "r.SSS.Scale",                        UE_F32,  0.0f,    4.0f },
    { "r.SSS.SampleSet",                    UE_I32,  0.0f,    6.0f },
    { "r.SSS.Filter",                       UE_I32,  0.0f,    6.0f },
    { "r.SeparateTranslucency",             UE_I32,  0.0f,    1.0f },
    { "r.RefractionQuality",                UE_I32,  0.0f,    6.0f },
    { "r.ReflectionEnvironment",            UE_I32,  0.0f,    6.0f },
    { "r.DoTiledReflections",               UE_I32,  0.0f,    1.0f },
    { "r.Water.SingleLayer.Reflection",     UE_I32,  0.0f,    1.0f },
    { "r.LightFunctionQuality",             UE_I32,  0.0f,    6.0f },
    { "r.ParticleLightQuality",             UE_I32,  0.0f,    6.0f },
    { "r.EmitterSpawnRateScale",            UE_F32,  0.0f,    5.0f },
    { "r.DetailMode",                       UE_I32,  0.0f,    6.0f },
    { "r.MaxAnisotropy",                    UE_I32,  0.0f,   16.0f },
    { "r.MipMapLODBias",                    UE_F32, -2.0f,    8.0f },
    { "r.Streaming.MipBias",                UE_F32, -2.0f,    8.0f },
    { "r.Streaming.Boost",                  UE_F32,  0.0f,    5.0f },
    { "r.Shadow.MaxCSMResolution",          UE_I32,  0.0f, 4096.0f },
    { "r.Shadow.CSM.TransitionScale",       UE_F32,  0.0f,    1.0f },
    { "r.Shadow.FadeExponent",              UE_F32,  0.0f,   10.0f },
    { "r.Shadow.PreshadowExpand",           UE_F32,  0.0f,    4.0f },
    { "r.Shadow.Preshadows",                UE_I32,  0.0f,    1.0f },
    { "r.Shadow.SpotLightTransitionScale",  UE_F32,  0.0f,    1.0f },
    { "r.Shadow.SpotLightDepthBias",        UE_F32,  0.0f,    2.0f },
    { "r.Shadow.TexelsPerPixel",            UE_F32,  0.0f,    4.0f },
    { "r.Shadow.PerObject",                 UE_I32,  0.0f,    1.0f },
    { "r.Shadow.PerObjectCastDistanceRadiusScale", UE_F32, 0.0f, 4.0f },
    { "r.ParallelShadows",                  UE_I32,  0.0f,    1.0f },
    { "r.ContactShadows",                   UE_I32,  0.0f,    1.0f },
    { "r.CompileShadersForDevelopment",     UE_I32,  0.0f,    1.0f },
    { "r.UniformBufferPooling",             UE_I32,  0.0f,    1.0f },
    { "r.RayTracing",                       UE_I32,  0.0f,    2.0f },
    { "r.AllowStaticLighting",              UE_I32,  0.0f,    1.0f },
    { "fx.Niagara.QualityLevel",            UE_I32,  0.0f,    4.0f },
    { "fx.NiagaraGlobalSpawnCountScale",    UE_F32,  0.0f,    5.0f },
    { "fx.MaxNiagaraGPUParticlesSpawnPerFrame", UE_I32, 0.0f, 1000000.0f },
    { "fx.NiagaraAllowGPUParticles",        UE_I32,  0.0f,    1.0f },
    { "fx.NiagaraAllowComputeShaders",      UE_I32,  0.0f,    1.0f },
};
enum { UE_NSPEC = (int)(sizeof k_ue_specs / sizeof *k_ue_specs) };

typedef struct {
    const ue_spec_t *spec;
    uint64_t obj_off;
    int32_t ival;
    float fval;
    int nlog;
    int active;
    uint8_t is_ref;
} ue_ov_t;

static ue_ov_t g_ue_ov[UE_NSPEC];

static int ue_spec_idx(const char *name) {
    for (int i = 0; i < UE_NSPEC; i++) if (!strcmp(k_ue_specs[i].name, name)) return i;
    return -1;
}

static void ue_ov_set(const char *name, double raw, const char *src) {
    int i = ue_spec_idx(name);
    if (i < 0) { LOG("[RED] main: unknown Unreal CVar %s in %s", name, src); return; }
    const ue_spec_t *sp = &k_ue_specs[i];
    if (!(raw == raw) || raw < (double)sp->lo || raw > (double)sp->hi) {
        LOG("[RED] main: Unreal %s=%.3g out of range [%.3g, %.3g] (%s)", name, raw, sp->lo, sp->hi, src);
        return;
    }
    g_ue_ov[i].spec = sp;
    if (sp->kind == UE_I32) g_ue_ov[i].ival = (int32_t)llround(raw);
    else g_ue_ov[i].fval = (float)raw;
    g_ue_ov[i].active = 1;
}

static void ue_ov_init(void) {
    const char *pe = getenv("DM_UE_PERF");
    int perf = pe && *pe ? atoi(pe) : 0;
    if (perf == 1) {
        ue_ov_set("r.DynamicRes.OperationMode", 0, "DM_UE_PERF=1");
        ue_ov_set("r.ScreenPercentage", 75, "DM_UE_PERF=1");
        ue_ov_set("r.ShadowQuality", 2, "DM_UE_PERF=1");
        ue_ov_set("r.Shadow.MaxResolution", 512, "DM_UE_PERF=1");
        ue_ov_set("r.Shadow.CSM.MaxCascades", 2, "DM_UE_PERF=1");
        ue_ov_set("r.AmbientOcclusionLevels", 0, "DM_UE_PERF=1");
        ue_ov_set("r.DepthOfFieldQuality", 0, "DM_UE_PERF=1");
        ue_ov_set("r.MotionBlurQuality", 0, "DM_UE_PERF=1");
    } else if (perf == 2) {
        ue_ov_set("r.DynamicRes.OperationMode", 0, "DM_UE_PERF=2");
        ue_ov_set("r.ScreenPercentage", 65, "DM_UE_PERF=2");
        ue_ov_set("r.ShadowQuality", 1, "DM_UE_PERF=2");
        ue_ov_set("r.Shadow.MaxResolution", 256, "DM_UE_PERF=2");
        ue_ov_set("r.Shadow.CSM.MaxCascades", 1, "DM_UE_PERF=2");
        ue_ov_set("r.Shadow.DistanceScale", 0.5, "DM_UE_PERF=2");
        ue_ov_set("r.AmbientOcclusionLevels", 0, "DM_UE_PERF=2");
        ue_ov_set("r.BloomQuality", 0, "DM_UE_PERF=2");
        ue_ov_set("r.DepthOfFieldQuality", 0, "DM_UE_PERF=2");
        ue_ov_set("r.MotionBlurQuality", 0, "DM_UE_PERF=2");
        ue_ov_set("r.AntiAliasingMethod", 1, "DM_UE_PERF=2");
        ue_ov_set("r.ViewDistanceScale", 0.6, "DM_UE_PERF=2");
        ue_ov_set("foliage.LODDistanceScale", 0.5, "DM_UE_PERF=2");
    } else if (perf >= 3) {
        // Extreme: the values a PC potato Engine.ini sets (Persona 3 Reload's,
        // measured on its Switch 2 build, is the set this was checked against):
        // half resolution, shadows and post/reflection features off, a quarter
        // view distance. Deliberately not in it: r.RayTracing (a Switch 2
        // build's ray-tracing modules have no translator here yet; DM_UE_CVARS
        // can still try it), r.MipMapLODBias (its CVar type is not settled; the
        // written float bits would be a huge bias if it is an int) and
        // r.Streaming.PoolSize (the texture pool above, raise-only with its
        // own memory judgement). foliage.LODDistanceScale stands in for the
        // ini's grass.DensityScale, which this main does not register.
        ue_ov_set("r.DynamicRes.OperationMode", 0, "DM_UE_PERF=3");
        ue_ov_set("r.ScreenPercentage", 50, "DM_UE_PERF=3");
        ue_ov_set("r.SecondaryScreenPercentage.GameViewport", 83.33, "DM_UE_PERF=3");
        ue_ov_set("r.Upscale.Quality", 0, "DM_UE_PERF=3");
        ue_ov_set("r.ShadowQuality", 0, "DM_UE_PERF=3");
        ue_ov_set("r.Shadow.MaxResolution", 0, "DM_UE_PERF=3");
        ue_ov_set("r.Shadow.MaxCSMResolution", 0, "DM_UE_PERF=3");
        ue_ov_set("r.Shadow.CSM.MaxCascades", 0, "DM_UE_PERF=3");
        ue_ov_set("r.Shadow.CSM.TransitionScale", 0, "DM_UE_PERF=3");
        ue_ov_set("r.Shadow.DistanceScale", 0, "DM_UE_PERF=3");
        ue_ov_set("r.Shadow.FadeExponent", 1, "DM_UE_PERF=3");
        ue_ov_set("r.Shadow.PreshadowExpand", 0, "DM_UE_PERF=3");
        ue_ov_set("r.Shadow.Preshadows", 0, "DM_UE_PERF=3");
        ue_ov_set("r.Shadow.SpotLightTransitionScale", 0, "DM_UE_PERF=3");
        ue_ov_set("r.Shadow.SpotLightDepthBias", 0, "DM_UE_PERF=3");
        ue_ov_set("r.Shadow.TexelsPerPixel", 0, "DM_UE_PERF=3");
        ue_ov_set("r.Shadow.PerObject", 0, "DM_UE_PERF=3");
        ue_ov_set("r.Shadow.PerObjectCastDistanceRadiusScale", 0, "DM_UE_PERF=3");
        ue_ov_set("r.ParallelShadows", 0, "DM_UE_PERF=3");
        ue_ov_set("r.ContactShadows", 0, "DM_UE_PERF=3");
        ue_ov_set("r.PostProcessAAQuality", 0, "DM_UE_PERF=3");
        ue_ov_set("r.LensFlareQuality", 0, "DM_UE_PERF=3");
        ue_ov_set("r.BloomQuality", 0, "DM_UE_PERF=3");
        ue_ov_set("r.MotionBlurQuality", 0, "DM_UE_PERF=3");
        ue_ov_set("r.DepthOfFieldQuality", 0, "DM_UE_PERF=3");
        ue_ov_set("r.FastBlurThreshold", 0, "DM_UE_PERF=3");
        ue_ov_set("r.EyeAdaptationQuality", 0, "DM_UE_PERF=3");
        ue_ov_set("r.SceneColorFringeQuality", 0, "DM_UE_PERF=3");
        ue_ov_set("r.Tonemapper.Quality", 0, "DM_UE_PERF=3");
        ue_ov_set("r.TonemapperGamma", 2, "DM_UE_PERF=3");
        ue_ov_set("r.Tonemapper.GrainQuantization", 0, "DM_UE_PERF=3");
        ue_ov_set("r.AmbientOcclusionLevels", 0, "DM_UE_PERF=3");
        ue_ov_set("r.AmbientOcclusionRadiusScale", 0, "DM_UE_PERF=3");
        ue_ov_set("r.SSR.Quality", 0, "DM_UE_PERF=3");
        ue_ov_set("r.SSS.Scale", 0, "DM_UE_PERF=3");
        ue_ov_set("r.SSS.SampleSet", 0, "DM_UE_PERF=3");
        ue_ov_set("r.SSS.Filter", 0, "DM_UE_PERF=3");
        ue_ov_set("r.SeparateTranslucency", 0, "DM_UE_PERF=3");
        ue_ov_set("r.RefractionQuality", 0, "DM_UE_PERF=3");
        ue_ov_set("r.ReflectionEnvironment", 0, "DM_UE_PERF=3");
        ue_ov_set("r.DoTiledReflections", 0, "DM_UE_PERF=3");
        ue_ov_set("r.Water.SingleLayer.Reflection", 0, "DM_UE_PERF=3");
        ue_ov_set("r.LightFunctionQuality", 0, "DM_UE_PERF=3");
        ue_ov_set("r.ParticleLightQuality", 0, "DM_UE_PERF=3");
        ue_ov_set("r.EmitterSpawnRateScale", 0, "DM_UE_PERF=3");
        ue_ov_set("r.Fog", 0, "DM_UE_PERF=3");
        ue_ov_set("r.DetailMode", 0, "DM_UE_PERF=3");
        ue_ov_set("r.ViewDistanceScale", 0.25, "DM_UE_PERF=3");
        ue_ov_set("r.StaticMeshLODDistanceScale", 3, "DM_UE_PERF=3");
        ue_ov_set("r.MaxAnisotropy", 0, "DM_UE_PERF=3");
        ue_ov_set("foliage.LODDistanceScale", 0.25, "DM_UE_PERF=3");
        ue_ov_set("r.Streaming.MipBias", 2, "DM_UE_PERF=3");
        ue_ov_set("r.Streaming.Boost", 0.1, "DM_UE_PERF=3");
        ue_ov_set("r.CompileShadersForDevelopment", 0, "DM_UE_PERF=3");
        ue_ov_set("r.UniformBufferPooling", 1, "DM_UE_PERF=3");
        ue_ov_set("fx.Niagara.QualityLevel", 0, "DM_UE_PERF=3");
        ue_ov_set("fx.NiagaraGlobalSpawnCountScale", 0, "DM_UE_PERF=3");
        ue_ov_set("fx.MaxNiagaraGPUParticlesSpawnPerFrame", 0, "DM_UE_PERF=3");
        ue_ov_set("fx.NiagaraAllowGPUParticles", 0, "DM_UE_PERF=3");
        ue_ov_set("fx.NiagaraAllowComputeShaders", 0, "DM_UE_PERF=3");
    }
    const char *ce = getenv("DM_UE_CVARS");
    if (ce && *ce) {
        const char *p = ce;
        while (*p) {
            while (*p == ' ' || *p == ',' || *p == ';') p++;
            if (!*p) break;
            const char *eq = strchr(p, '=');
            const char *sep = p;
            while (*sep && *sep != ',' && *sep != ';') sep++;
            if (eq && eq < sep) {
                char nm[48]; size_t nl = (size_t)(eq - p);
                while (nl && p[nl - 1] == ' ') nl--;
                if (nl > 0 && nl < sizeof nm) {
                    memcpy(nm, p, nl); nm[nl] = 0;
                    char *end = NULL; double v = strtod(eq + 1, &end);
                    if (end && end > eq + 1) ue_ov_set(nm, v, "DM_UE_CVARS");
                }
            }
            p = *sep ? sep + 1 : sep;
        }
    }
    int nfound = 0, nmiss = 0;
    for (int i = 0; i < UE_NSPEC; i++) {
        if (!g_ue_ov[i].active) continue;
        g_ue_ov[i].obj_off = dm_ue_cvar_ex(g_ue_ov[i].spec->name, &g_ue_ov[i].is_ref);
        if (g_ue_ov[i].obj_off) nfound++;
        else { g_ue_ov[i].active = 0; nmiss++; }
    }
    if (nfound || nmiss) LOG("main: Unreal CVar overrides active: %d applied, %d not in main.fixups (DM_UE_PERF=%d%s%s)", nfound, nmiss, perf, ce && *ce ? ", DM_UE_CVARS=" : "", ce && *ce ? ce : "");
}

static void ue_ov_tick(uint8_t *base) {
    for (int i = 0; i < UE_NSPEC; i++) {
        ue_ov_t *o = &g_ue_ov[i];
        if (!o->active) continue;
        uint64_t val = 0;
        int ncopy = 2;
        if (o->is_ref) {
            val = (uint64_t)(uintptr_t)(base + o->obj_off);
            ncopy = 1;
        } else {
            if (!rd((uint64_t)(uintptr_t)(base + o->obj_off + 0x10), &val, sizeof val) || !val) continue;
        }
        for (int c = 0; c < ncopy; c++) {
            uint32_t *p = (uint32_t *)(uintptr_t)(val + 4 * (uint64_t)c);
            uint32_t cur_bits = 0, want_bits = 0;
            if (!rd((uint64_t)(uintptr_t)p, &cur_bits, sizeof cur_bits)) continue;
            if (o->spec->kind == UE_I32) memcpy(&want_bits, &o->ival, 4);
            else memcpy(&want_bits, &o->fval, 4);
            if (cur_bits == want_bits) continue;
            dm_guest_write_prepare(p, sizeof *p);
            __atomic_store_n(p, want_bits, __ATOMIC_RELAXED);
            if (o->nlog < 4) {
                o->nlog++;
                if (o->spec->kind == UE_I32) {
                    int32_t cur_i; memcpy(&cur_i, &cur_bits, 4);
                    LOG("main: Unreal %s (%s) %d → %d", o->spec->name, o->is_ref ? "ref" : c ? "render thread" : "game thread", cur_i, o->ival);
                } else {
                    float cur_f; memcpy(&cur_f, &cur_bits, 4);
                    LOG("main: Unreal %s (%s) %.2f → %.2f", o->spec->name, o->is_ref ? "ref" : c ? "render thread" : "game thread", cur_f, o->fval);
                }
            }
        }
    }
}

// ue_texture_pool: r.Streaming.PoolSize, the megabytes Unreal's texture streamer keeps resident; past it the streamer drops the top mips of the textures in view. The game's
// device profile sets it (DRAGON QUEST VII Reimagined: 200 on the Switch, 1000 on Windows) and the streaming manager reads it again whenever it changes. The host raises a smaller
// value the game sets to the target, whenever the game sets it back; a larger one, or -1 (no pool size: the engine sizes its pool otherwise), stays. The profile key applies on the
// Mac; on iOS only DM_UE_TEXTURE_POOL turns it on (Documents/env.txt), until an iPhone run shows the memory fits. DM_UE_TEXTURE_POOL=0 leaves the game's value
void dm_ue_cvar_tick(void) {
    static int state = -1, ov_init, target, nlog; static uint64_t obj_off; static const char *src;
    if (!ov_init) { ov_init = 1; ue_ov_init(); }
    uint8_t *base = main_base();
    if (base) ue_ov_tick(base);
    if (!state) return;
    if (state < 0) {
        state = 0;
        const char *e = getenv("DM_UE_TEXTURE_POOL");
        target = e ? atoi(e) : PLAT_IOS ? 0 : DM_GAME_UE_TEXTURE_POOL; src = e ? "DM_UE_TEXTURE_POOL" : "game profile ue_texture_pool";
        if (target <= 0) { if (DM_GAME_UE_TEXTURE_POOL) LOG("main: Unreal r.Streaming.PoolSize left as the game sets it (%s)", e ? src : "iOS without DM_UE_TEXTURE_POOL"); return; }
        obj_off = dm_ue_cvar("r.Streaming.PoolSize");
        if (!obj_off) { LOG("[RED] main: Unreal r.Streaming.PoolSize not found in main by the rewriter (ue_cvar.py; %s %d MB not applied)", src, target); return; }
        LOG("main: Unreal r.Streaming.PoolSize at main+%#llx, raised to %d MB (%s)", (unsigned long long)obj_off, target, src);
        state = 1;
    }
    uint64_t val;
    if (!base || !rd((uint64_t)(uintptr_t)(base + obj_off + 0x10), &val, sizeof val) || !val) return;   // not created yet
    for (int c = 0; c < 2; c++) {
        int32_t cur, *p = (int32_t *)(uintptr_t)(val + 4 * (uint64_t)c);
        if (!rd((uint64_t)(uintptr_t)p, &cur, sizeof cur) || cur <= 0 || cur >= target) continue;
        dm_guest_write_prepare(p, sizeof *p); __atomic_store_n(p, target, __ATOMIC_RELAXED);
        if (nlog < 8) { nlog++; LOG("main: Unreal r.Streaming.PoolSize (%s thread) %d → %d MB (%s)", c ? "render" : "game", cur, target, src); }
    }
}
