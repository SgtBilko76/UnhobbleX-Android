// par_bl2_live_embers.c - RocketEmbers (the former tools/bl2_stress_scene.py) for the native BL2 Mode 3 bridge, step 4d of docs/BL2_NATIVE_EFFECTS.md.
// Cosmetic rocket-only bursts: when a rocket launcher's projectile explodes (WillowProjectile.Explode, before the original), a burst of fire
// cinders is spawned 8 units off the hit surface, facing along its normal.  The burst template is built once per process from the incendiary
// impact's spark emitter: six copies of that emitter (velocity stretch removed, so cinders rather than streaks) on a private independent-
// particle PhysX pool (1,920 particles), never SPH.  No shared impact or spark asset is edited.  Deduplicated per projectile and limited to
// three bursts a second.
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "par_bl2_live.h"

extern void logf_(const char* fmt, ...);

enum { COPIES = 6, MAX_CREATED = 128, MAX_SEEN = 128 };
static const char SOURCE[] = "FX_Bullet_Impacts_Elemental_Px.Particles.Inceniary.Part_Incendiary_ImpactFX_Px";
static const char HOOK[] = "WillowGame.WillowProjectile:Explode";

// one rooted template and pool per process: old bursts drain after Mode 3 closes, and toggles reuse them instead of allocating more pools
static struct { void *tmpl, *system; } g_cached;
static struct {
    int active, hooked;
    void *fn, *tmpl, *definition_fn;
    int p_location, p_normal, o_creation, o_suppress; unsigned suppress_mask;
    int o_psys, o_ingame; unsigned ingame_mask;
    double retry_at, last_sample, last_log;
    struct { void* obj; float created; double t; } seen[MAX_SEEN]; int nseen;
    double times[4]; int ntimes;
    const char* state; char error[128];
    unsigned observed, rocket_hits, spawned, skipped, deduplicated, limited, errors, particles, peak;
} R = { .state = "disabled" };

static void* prop(const char* cls, const char* name) { void* c = ue_find_class(cls); return c ? ue_find_prop(c, name) : NULL; }
static void* param_prop(void* f, const char* name) { unsigned char base; void* p = NULL; return ue_param(f, &base, name, &p) ? p : NULL; }

// a construct_object of obj's class (in `outer`, or obj's own) with obj's authored settings, recorded so a failure can unpin it
static void* clone(void* obj, void* outer, void** created, int* ncreated, LiveErr* e)
{
    char bad[64];
    if (*ncreated >= MAX_CREATED) { live_error(e, "too many rocket ember objects"); return NULL; }
    void* result = ue_construct(ue_class(obj), outer ? outer : ue_outer(obj), 0x4004, NULL);
    if (!result) { live_error(e, "Could not construct rocket ember object"); return NULL; }
    created[(*ncreated)++] = result;
    if (!ue_copy_authored(obj, result, bad, sizeof(bad))) { live_error(e, "rocket ember object: %s not copied", bad); return NULL; }
    return result;
}

static int build(void* source, void** created, int* ncreated, LiveErr* e)
{
    char lp[256], cn[64];
    live_lpath(source, lp, sizeof(lp));
    UeArray* emitters = live_arr(source, LO.ps_emitters);
    void* emitter = NULL;
    for (int m = 0; m < emitters->count && !emitter; ++m) {
        void* em = emitters->data[m];
        if (!em) continue;
        UeArray* lods = live_arr(em, LO.em_lods);
        int any = 0, all = 1;
        for (int l = 0; l < lods->count; ++l)
            if (lods->data[l] && live_lod_enabled(lods->data[l])) { any = 1; all &= sparks_fire_ember(lp, lods->data[l]); }
        if (any && all) emitter = em;
    }
    if (!emitter) return 1;                                            // not this donor's ember emitter: stays waiting
    UeArray* lods = live_arr(emitter, LO.em_lods);
    void* authored = NULL;
    for (int l = 0; l < lods->count && !authored; ++l)
        if (lods->data[l] && live_lod_enabled(lods->data[l])) authored = live_physx_system(UE_FIELD(lods->data[l], LO.lod_type, void*));
    if (!authored) return live_error(e, "no ember particle system");
    void* system = clone(authored, NULL, created, ncreated, e);
    if (!system) return 0;
    void *psys = prop("PhysXParticleSystem", "PSys"), *cascade = prop("PhysXParticleSystem", "CascadeScene"), *ingame = prop("PhysXParticleSystem", "bIsInGame");
    void *max1 = prop("PhysXParticleSystem", "MaxParticles1"), *max2 = prop("PhysXParticleSystem", "MaxParticles2"), *reserve = prop("PhysXParticleSystem", "ParticleSpawnReserve");
    if (!psys || !cascade || !ingame || !max1 || !max2 || !reserve) return live_error(e, "ember pool layout missing");
    if (UE_FIELD(system, ue_prop_offset(psys), void*) || UE_FIELD(system, ue_prop_offset(cascade), void*) ||
        (UE_FIELD(system, ue_prop_offset(ingame), unsigned) & (unsigned)(UINT_PTR)ue_prop_extra(ingame)))
        return live_error(e, "Rocket ember pool inherited live native state");
    UE_FIELD(system, LO.sys_method, unsigned char) = 1;                // UE enum: independent particles, never SPH
    UE_FIELD(system, ue_prop_offset(max1), int) = 1024; UE_FIELD(system, ue_prop_offset(max2), int) = 1920;
    UE_FIELD(system, ue_prop_offset(reserve), int) = 128;
    void* tmpl = clone(source, NULL, created, ncreated, e);
    if (!tmpl) return 0;
    void* new_emitters[COPIES];
    void *types_key[16], *types_val[16]; int ntypes = 0;
    for (int c = 0; c < COPIES; ++c) {
        void* new_emitter = clone(emitter, tmpl, created, ncreated, e);
        if (!new_emitter) return 0;
        void* new_lods[32]; int nlods = 0;
        for (int l = 0; l < lods->count && nlods < 32; ++l) {
            void* lod = lods->data[l];
            if (!lod) continue;
            void* new_lod = clone(lod, new_emitter, created, ncreated, e);
            if (!new_lod) return 0;
            void* typ = UE_FIELD(lod, LO.lod_type, void*);
            if (typ && live_physx_system(typ) == authored) {
                void* t = NULL;
                for (int k = 0; k < ntypes; ++k) if (types_key[k] == typ) t = types_val[k];
                if (!t) {
                    if (ntypes >= 16 || !(t = clone(typ, new_lod, created, ncreated, e))) return ntypes >= 16 ? live_error(e, "too many ember types") : 0;
                    UE_FIELD(t, LO.typ_sys, void*) = system;
                    types_key[ntypes] = typ; types_val[ntypes++] = t;
                }
                UE_FIELD(new_lod, LO.lod_type, void*) = t;
            }
            // the authored fire colour, lifetime and emission stay; without velocity stretch the sparks become cinders
            UeArray* modules = live_arr(lod, LO.lod_modules);
            void* kept[64]; int nkept = 0;
            for (int k = 0; k < modules->count && nkept < 64; ++k)
                if (modules->data[k] && strcmp(ue_name(ue_class(modules->data[k]), cn, sizeof(cn)), "ParticleModuleSizeMultiplyVelocity")) kept[nkept++] = modules->data[k];
            if (!ue_array_assign(live_arr(new_lod, LO.lod_modules), kept, nkept, sizeof(void*))) return live_error(e, "could not set ember modules");
            new_lods[nlods++] = new_lod;
        }
        if (!ue_array_assign(live_arr(new_emitter, LO.em_lods), new_lods, nlods, sizeof(void*))) return live_error(e, "could not set ember LODs");
        new_emitters[c] = new_emitter;
    }
    if (!ue_array_assign(live_arr(tmpl, LO.ps_emitters), new_emitters, COPIES, sizeof(void*))) return live_error(e, "could not set ember emitters");
    g_cached.tmpl = tmpl; g_cached.system = system;
    return 1;
}
static void prepare(void* source)
{
    char a[256], why[128]; LiveErr err = { why, sizeof(why) };
    if (!g_cached.tmpl && source) {
        void* created[MAX_CREATED]; int ncreated = 0;
        if (!build(source, created, &ncreated, &err)) {
            for (int i = ncreated - 1; i >= 0; --i) *ue_flags(created[i]) &= ~0x4000ull;
            R.state = "unavailable"; snprintf(R.error, sizeof(R.error), "%s", why); ++R.errors;
            return;
        }
    }
    if (!g_cached.tmpl) return;
    R.tmpl = g_cached.tmpl; R.state = "ready";
    logf_("bl2/live: embers: template %s, pool %s", ue_path(R.tmpl, a, sizeof(a)), ue_path(g_cached.system, why, sizeof(why)));
}

// WillowProjectile.Explode(HitLocation, HitNormal), before the original: rocket projectiles only (their definition is a launcher's), never the
// held weapon or a shared explosion asset
static int explode(void* obj, void* func, void* parms, void* result, void* ctx)
{
    char lp[256];
    if (!R.active) return 0;
    ++R.observed;
    unsigned char call[32] = { 0 };
    if (!R.definition_fn) R.definition_fn = ue_find_func(ue_class(obj), "GetProjectileDefinition");
    if (!R.definition_fn || ue_params_size(R.definition_fn) > (int)sizeof(call)) return 0;
    ue_call(obj, R.definition_fn, call);
    void* definition = *(void**)ue_return_value(R.definition_fn, call);
    if (strncmp(live_lpath(definition, lp, sizeof(lp)), "gd_weap_launchers.", 18)) { ++R.skipped; return 0; }
    if (R.o_suppress >= 0 && (UE_FIELD(obj, R.o_suppress, unsigned) & R.suppress_mask)) return 0;
    ++R.rocket_hits;
    if (!R.tmpl) return 0;
    const float* hit = (const float*)((unsigned char*)parms + R.p_location);
    const float* normal_in = (const float*)((unsigned char*)parms + R.p_normal);
    double xyz[3], normal[3];
    for (int i = 0; i < 3; ++i) { xyz[i] = hit[i]; normal[i] = normal_in[i]; if (!isfinite(xyz[i]) || !isfinite(normal[i])) return 0; }
    double now = live_now();
    float created = R.o_creation >= 0 ? UE_FIELD(obj, R.o_creation, float) : 0;
    int keep = 0;
    for (int i = 0; i < R.nseen; ++i) if (now - R.seen[i].t < 30) R.seen[keep++] = R.seen[i];
    R.nseen = keep;
    for (int i = 0; i < R.nseen; ++i) if (R.seen[i].obj == obj && R.seen[i].created == created) { ++R.deduplicated; return 0; }
    keep = 0;
    for (int i = 0; i < R.ntimes; ++i) if (now - R.times[i] < 1) R.times[keep++] = R.times[i];
    R.ntimes = keep;
    if (R.ntimes >= 3) { ++R.limited; return 0; }
    if (R.nseen >= MAX_SEEN) { memmove(R.seen, R.seen + 1, sizeof(R.seen[0]) * (MAX_SEEN - 1)); --R.nseen; }
    R.seen[R.nseen].obj = obj; R.seen[R.nseen].created = created; R.seen[R.nseen].t = now; ++R.nseen;
    R.times[R.ntimes++] = now;
    double n = sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
    if (n > 1e-6) for (int i = 0; i < 3; ++i) normal[i] /= n;
    else { normal[0] = normal[1] = 0; normal[2] = 1; }
    float position[3] = { (float)(xyz[0] + 8 * normal[0]), (float)(xyz[1] + 8 * normal[1]), (float)(xyz[2] + 8 * normal[2]) };
    int rotation[3] = { (int)(atan2(normal[2], hypot(normal[0], normal[1])) * 32768 / 3.141592653589793),
                        (int)(atan2(normal[1], normal[0]) * 32768 / 3.141592653589793), 0 };
    if (embers_spawn(obj, position, rotation)) ++R.spawned;
    else { ++R.errors; snprintf(R.error, sizeof(R.error), "Rocket ember pool returned no component"); }
    return 0;
}

// the burst through the projectile's world emitter pool
void* embers_spawn(void* actor, const float location[3], const int rotation[3])
{
    static void *world_prop, *pool_prop;
    unsigned char parms[64] = { 0 };
    if (!R.tmpl || !actor || !live_effects_requested()) return NULL;
    if (!world_prop) { world_prop = prop("Actor", "WorldInfo"); pool_prop = prop("WorldInfo", "MyEmitterPool"); }
    void* world = world_prop ? UE_FIELD(actor, ue_prop_offset(world_prop), void*) : NULL;
    void* pool = world && pool_prop ? UE_FIELD(world, ue_prop_offset(pool_prop), void*) : NULL;
    void* f = pool ? ue_find_func(ue_class(pool), "SpawnEmitter") : NULL;
    if (!f || ue_params_size(f) > (int)sizeof(parms)) return NULL;
    *(void**)ue_param(f, parms, "EmitterTemplate", NULL) = R.tmpl;
    memcpy(ue_param(f, parms, "SpawnLocation", NULL), location, 12);
    memcpy(ue_param(f, parms, "SpawnRotation", NULL), rotation, 12);
    ue_call(pool, f, parms);
    void** component = (void**)ue_return_value(f, parms);
    return component ? *component : NULL;
}
void* embers_template(void) { return R.tmpl; }

void embers_install(const LiveSystems* systems)
{
    char lp[256];
    R.fn = ue_find_object("Function", HOOK);
    void *loc = R.fn ? param_prop(R.fn, "HitLocation") : NULL, *normal = R.fn ? param_prop(R.fn, "HitNormal") : NULL;
    if (!loc || !normal) { R.state = "unsupported_signature"; return; }
    R.p_location = ue_prop_offset(loc); R.p_normal = ue_prop_offset(normal);
    void *creation = prop("Actor", "CreationTime"), *suppress = prop("WillowProjectile", "bSuppressExplosionFX");
    R.o_creation = creation ? ue_prop_offset(creation) : -1;
    R.o_suppress = suppress ? ue_prop_offset(suppress) : -1; R.suppress_mask = suppress ? (unsigned)(UINT_PTR)ue_prop_extra(suppress) : 0;
    void *psys = prop("PhysXParticleSystem", "PSys"), *ingame = prop("PhysXParticleSystem", "bIsInGame");
    R.o_psys = psys ? ue_prop_offset(psys) : -1; R.o_ingame = ingame ? ue_prop_offset(ingame) : -1;
    R.ingame_mask = ingame ? (unsigned)(UINT_PTR)ue_prop_extra(ingame) : 0;
    if (!R.hooked) {                                                   // one registration per process; R.active gates it
        if (!ue_add_hook(R.fn, UE_PROCESS_EVENT | UE_CALL_FUNCTION | UE_ARGS, explode, NULL, NULL, "live.RocketEmbers")) { R.state = "unavailable"; return; }
        R.hooked = 1;
    }
    R.active = 1; R.state = "waiting_for_fire_donor";
    for (int i = 0; i < systems->n; ++i)
        if (!strcmp(live_lpath(systems->v[i], lp, sizeof(lp)), "fx_bullet_impacts_elemental_px.particles.inceniary.part_incendiary_impactfx_px")) { prepare(systems->v[i]); break; }
    if (!R.tmpl && g_cached.tmpl) prepare(NULL);
}

// the pool's published particle count (stats), the donor retry every 2 s, and a status line every 10 s
void embers_update(double now)
{
    if (R.active && R.tmpl && now - R.last_sample >= .25 && R.o_psys >= 0) {
        R.last_sample = now; R.particles = 0;
        unsigned char* p = UE_FIELD(g_cached.system, R.o_psys, unsigned char*);
        unsigned count = 0;
        if (p && (UE_FIELD(g_cached.system, R.o_ingame, unsigned) & R.ingame_mask)) {
            __try { count = *(unsigned*)(p + 0x28); } __except (EXCEPTION_EXECUTE_HANDLER) { count = 0; }
            if (count <= 2048) { R.particles = count; if (count > R.peak) R.peak = count; }
        }
    }
    if (R.active && !R.tmpl && now >= R.retry_at) {
        R.retry_at = now + 2;
        void* source = g_cached.tmpl ? NULL : live_find_effect(SOURCE);
        if (source || g_cached.tmpl) prepare(source);
    }
    if (R.active && now - R.last_log >= 10) {
        logf_("bl2/live: embers: state=%s; observed=%u; rocket hits=%u; spawned=%u; skipped (not rockets)=%u; deduplicated=%u; limited=%u; errors=%u; particles=%u (peak %u)%s%s",
              R.state, R.observed, R.rocket_hits, R.spawned, R.skipped, R.deduplicated, R.limited, R.errors, R.particles, R.peak, R.error[0] ? "; " : "", R.error);
        R.last_log = now;
    }
}
// cached native particles finish naturally
void embers_close(void)
{
    if (R.active) logf_("bl2/live: embers: stopped; rocket hits=%u; spawned=%u", R.rocket_hits, R.spawned);
    R.active = 0; R.tmpl = NULL; R.state = "stopped"; R.error[0] = 0; R.retry_at = 0; R.last_log = 0;
    R.nseen = R.ntimes = 0;
    R.observed = R.rocket_hits = R.spawned = R.skipped = R.deduplicated = R.limited = R.errors = R.particles = R.peak = 0;
}
