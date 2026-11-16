// par_bl2_live_sparks.c - EnhancedEffects' sprite side (the former tools/bl2_stress_scene.py) for the native BL2 Mode 3 bridge, step 4c of
// docs/BL2_NATIVE_EFFECTS.md.  Three parts, as the Python runs them:
//   records   simple sprite emitters of the bullet impact and weapon explosion assets get their fixed spawn rate and bursts scaled with the frame
//             budget (sparks at least by PXPAR_BL2_SPARK_MULTIPLIER, incendiary embers by PXPAR_BL2_EMBER_MULTIPLIER); curves and anything
//             outside the vetted module list stay stock
//   links     corrosive impacts without goo get the authored corrosive goo emitter (already on the enhanced goo buffer) appended
//   overlay   with PXPAR_BL2_SPARK_SURFACES=1, every ground or elemental bullet impact the emitter pool spawns gets a spark burst (a spark-only
//             copy of a metal impact) at the same place, deduplicated and rate-limited
//   goo hits  the game plays its corrosive impact (and so the goo) only on some hits; the rest get only a physical surface impact.  While the
//             player holds the trigger of a corrosive weapon, each physical bullet impact the emitter pool spawns also gets the goo donor
//             effect at the same place, as a splash of several tilted blobs (PXPAR_BL2_GOO_SPLASH), deduplicated and rate-limited.  (BL2's
//             impact code is native: no script hook sees a hit.)
// Everything edited is pinned until restored; restore puts back every table and emitter list.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "par_bl2_live.h"

extern void logf_(const char* fmt, ...);

enum { MAX_RECORDS = 1024, MAX_SET = 1024, MAX_LINKS = 128, MAX_PINS = 4096, MAX_LATE = 256 };

static const char* const ROOTS[] = { "fx_bulletimpacts_", "fx_bullet_impacts.", "fx_bullet_impacts_px.", "fx_bullet_impacts_elemental.",
    "fx_bullet_impacts_elemental_px.", "fx_bullet_impacts_elem_fld_px.", "fx_wep_explosions.", "fx_wep_explosions_px.", "fx_wep_explosions_fluid_px.", NULL };
static const char* const MODULES[] = { "ParticleModuleLifetime", "ParticleModuleSize", "ParticleModuleSizeMultiplyLife", "ParticleModuleColor",
    "ParticleModuleColorOverLife", "ParticleModuleColorScaleOverLife", "ParticleModuleSizeScale", "ParticleModuleRotation", "ParticleModuleRotationRate",
    "ParticleModuleVelocity", "ParticleModuleAcceleration", "ParticleModuleAccelerationOverLifetime", NULL };
// Conventional sprite collision and animation do not turn a spark into a fluid; PhysX type data, events and beams stay excluded.
static const char* const SPARK_MODULES[] = { "ParticleModuleSubUV", "ParticleModuleCollision", "ParticleModuleVelocityOverLifetime",
    "ParticleModuleVelocityInheritParent", "ParticleModuleRotationRateMultiplyLife", "ParticleModuleLocation", "ParticleModuleLocationPrimitiveCylinder",
    "ParticleModuleLocationPrimitiveSphere", "ParticleModuleParameterDynamic", NULL };
static const char INCENDIARY[] = "fx_bullet_impacts_elemental_px.particles.inceniary.part_incendiary_impactfx_px";
static const char CORROSIVE_DONOR[] = "fx_bullet_impacts_elem_fld_px.particles.corrosive.part_corrosive_impactfx";

typedef struct { LiveSpawn s; } Record;
typedef struct { void* effect; void** original; int n; } Link;

static LivePin g_pins[MAX_PINS];
static struct {
    Record records[MAX_RECORDS]; int nrecords;
    void* spark_set[MAX_SET]; int nspark;                             // spawn modules of sparks / embers (also ones recorded by another LOD)
    void* ember_set[MAX_SET]; int nember;
    Link links[MAX_LINKS]; int nlinks;
    void *donor_effect, *donor_emitter;                               // the corrosive goo donor
    LivePins pins;
    double spark_multiplier, ember_multiplier;
    int dirty;
    // the impact overlay
    int overlay_on, overlay_busy;
    void *pool, *spawn_fn, *tmpl;
    int p_template, p_location, p_rotation, p_attach, has_attach;
    double retry_at, last_log;
    void* late[MAX_LATE]; int nlate;
    struct { double t; float xyz[3]; } physical[128]; int nphysical;
    struct { double t; int key[3]; } last[256]; int nlast;
    double times[64]; int ntimes;
    const char* state; char error[128];
    unsigned observed, ground_hits, spawned, deduplicated, limited, errors, attached_skipped, fallback_hits;
    // diagnostics for a test scene's report: every effect the emitter pool spawned while the overlay ran, how often, attached to an actor
    // (an enemy) how often, and whether it carries goo after linking
    struct { void* effect; char lp[128]; unsigned n, attached; int goo; } seen[64]; int nseen;
    // goo hits: the player's trigger (held, or released when), the last weapon's element (cached), recent blobs, and counters
    int goo_on, trigger; double released;
    void *last_weapon; int last_corrosive; char last_damage[128];
    struct { double t; float xyz[3]; } goo_last[32]; int ngoo_last;
    double goo_times[64]; int ngoo_times;
    unsigned hits, corrosive_hits, goo_added, goo_present, goo_limited, goo_blobs;
    int goo_splash;
} S = { .pins = { g_pins, 0, MAX_PINS }, .state = "disabled" };

static int env_is(const char* name, const char* value) { char e[16]; return GetEnvironmentVariableA(name, e, sizeof(e)) && !strcmp(e, value); }
static double env_mult(const char* name, double fallback) { char e[32]; double v = GetEnvironmentVariableA(name, e, sizeof(e)) ? atof(e) : fallback; return fmax(1, fmin(16, v)); }
static int starts_any(const char* s, const char* const* list) { for (; *list; ++list) if (!strncmp(s, *list, strlen(*list))) return 1; return 0; }
static int in_list(const char* s, const char* const* list) { for (; *list; ++list) if (!strcmp(s, *list)) return 1; return 0; }
static int set_has(void* const* set, int n, void* p) { for (int i = 0; i < n; ++i) if (set[i] == p) return 1; return 0; }
static void set_add(void** set, int* n, void* p) { if (!set_has(set, *n, p) && *n < MAX_SET) set[(*n)++] = p; }

// ------------------------------------------------------------------------------------------------ classification (as the Python's statics)
static int impact_asset(const char* lp) { return !strncmp(lp, "fx_bullet_impacts", 17) || !strncmp(lp, "fx_bulletimpacts_", 17); }
static const char* spark_family(const char* lp)
{
    if (strstr(lp, "slag")) return "slag";
    if (strstr(lp, "corros")) return "corrosive";
    if (strstr(lp, "shock") || strstr(lp, "electric")) return "shock";
    if (strstr(lp, "fire") || strstr(lp, "incend")) return "fire";
    return "neutral";
}
static int ground_impact(const char* lp)
{
    static const char* const words[] = { "concrete", "cement", "stone", "rock", "brick", "wood", "glass", "dirt", "sand", "ground", "cloth", "fabric", "carpet", "rubber", NULL };
    if (!impact_asset(lp) || strstr(lp, "metal")) return 0;
    for (const char* const* w = words; *w; ++w) if (strstr(lp, *w)) return 1;
    return 0;
}
static int elemental_impact(const char* lp)
{
    return (!strncmp(lp, "fx_bullet_impacts_elemental.", 28) || !strncmp(lp, "fx_bullet_impacts_elemental_px.", 31) ||
            !strncmp(lp, "fx_bullet_impacts_elem_fld_px.", 30)) && strstr(lp, "impactfx");
}
// A spark emitter by its own (leaf) name or its material and up to three parent materials: an effect's path would also classify its flash and
// smoke emitters, which commonly share the asset.
static int spark_lod(void* emitter, void* lod)
{
    char buf[256];
    if (emitter) { ue_name(emitter, buf, sizeof(buf)); _strlwr(buf); if (strstr(buf, "spark")) return 1; }
    void* material = live_lod_material(lod);
    if (strstr(live_lpath(material, buf, sizeof(buf)), "spark")) return 1;
    for (int i = 0; i < 3 && material; ++i) {
        void* parent = ue_find_prop(ue_class(material), "Parent");
        material = parent ? UE_FIELD(material, ue_prop_offset(parent), void*) : NULL;
        if (material && strstr(live_lpath(material, buf, sizeof(buf)), "spark")) return 1;
    }
    return 0;
}
// the incendiary impact's spark emitter on an independent-particle (not SPH) PhysX buffer
static int fire_ember(const char* lp, void* lod)
{
    char buf[256], cn[64];
    if (strcmp(lp, INCENDIARY)) return 0;
    void* typ = UE_FIELD(lod, LO.lod_type, void*);
    void* system = typ ? live_physx_system(typ) : NULL;
    return typ && !strcmp(ue_name(ue_class(typ), cn, sizeof(cn)), "ParticleModuleTypeDataPhysX") && system &&
           UE_FIELD(system, LO.sys_method, unsigned char) == 1 && strstr(live_lpath(live_lod_material(lod), buf, sizeof(buf)), "spark");
}
static int eligible(const char* lp, void* lod)
{
    char cn[64];
    if (!starts_any(lp, ROOTS) || !live_lod_enabled(lod) || !UE_FIELD(lod, LO.lod_spawn, void*)) return 0;
    int ember = fire_ember(lp, lod), spark = spark_lod(NULL, lod);
    if (UE_FIELD(lod, LO.lod_type, void*) && !ember) return 0;
    UeArray* modules = live_arr(lod, LO.lod_modules);
    for (int i = 0; i < modules->count; ++i) {
        void* m = modules->data[i];
        if (!m) return 0;
        ue_name(ue_class(m), cn, sizeof(cn));
        if (!in_list(cn, MODULES) && !(spark && in_list(cn, SPARK_MODULES)) && !(ember && !strcmp(cn, "ParticleModuleSizeMultiplyVelocity"))) return 0;
    }
    return 1;
}

// ------------------------------------------------------------------------------------------------ records
static int record(void* spawn)
{
    if (S.nrecords >= MAX_RECORDS || !live_pin(&S.pins, spawn)) return 0;
    live_spawn_save(spawn, &S.records[S.nrecords++].s);
    return 1;
}
static int recorded(void* spawn) { for (int i = 0; i < S.nrecords; ++i) if (S.records[i].s.spawn == spawn) return 1; return 0; }

// ------------------------------------------------------------------------------------------------ links (link_combat_effects)
static int append_emitter(void* effect, void* donor_effect, void* emitter, LiveErr* e)
{
    UeArray* emitters = live_arr(effect, LO.ps_emitters);
    if (S.nlinks >= MAX_LINKS) return live_error(e, "too many combat links");
    Link* k = &S.links[S.nlinks];
    k->original = (void**)malloc(sizeof(void*) * (emitters->count + 1));
    if (!k->original) return live_error(e, "out of memory");
    memcpy(k->original, emitters->data, sizeof(void*) * emitters->count);
    k->n = emitters->count; k->effect = effect;
    if (!live_pin(&S.pins, effect) || !live_pin(&S.pins, donor_effect) || !live_pin(&S.pins, emitter)) { free(k->original); return live_error(e, "too many pins"); }
    k->original[k->n] = emitter;                                      // (scratch: the new list is the original plus the donor)
    if (!ue_array_assign(emitters, k->original, k->n + 1, sizeof(void*))) { free(k->original); return live_error(e, "could not grow an emitter list"); }
    ++S.nlinks;
    return 1;
}
static int effect_has_goo(void* effect, void* clone)
{
    UeArray* emitters = live_arr(effect, LO.ps_emitters);
    for (int m = 0; m < emitters->count; ++m) {
        if (!emitters->data[m]) continue;
        UeArray* lods = live_arr(emitters->data[m], LO.em_lods);
        for (int l = 0; l < lods->count; ++l)
            if (lods->data[l] && live_lod_enabled(lods->data[l]) && live_physx_system(UE_FIELD(lods->data[l], LO.lod_type, void*)) == clone) return 1;
    }
    return 0;
}
// Corrosive impacts without goo get the authored corrosive goo emitter: reversible, sharing the existing (enhanced) goo budget, never a full
// flash and smoke system or a second simulation.
static int link_combat_effects(void* const* effects, int n, LiveErr* e)
{
    char lp[256], mp[256];
    void* clone = liquid_clone();
    for (int i = 0; i < n && clone; ++i) {
        if (strcmp(live_lpath(effects[i], lp, sizeof(lp)), CORROSIVE_DONOR)) continue;
        UeArray* emitters = live_arr(effects[i], LO.ps_emitters);
        for (int m = 0; m < emitters->count; ++m) {
            if (!emitters->data[m]) continue;
            UeArray* lods = live_arr(emitters->data[m], LO.em_lods);
            int enabled = 0, all = 1;
            for (int l = 0; l < lods->count; ++l) {
                void* lod = lods->data[l];
                if (!lod || !live_lod_enabled(lod)) continue;
                ++enabled;
                all &= live_physx_system(UE_FIELD(lod, LO.lod_type, void*)) == clone && strstr(live_lpath(live_lod_material(lod), mp, sizeof(mp)), "corrosive_fluid") != NULL;
            }
            if (enabled && all) { S.donor_effect = effects[i]; S.donor_emitter = emitters->data[m]; break; }
        }
    }
    for (int i = 0; i < n; ++i) {
        live_lpath(effects[i], lp, sizeof(lp));
        if (!S.donor_effect || !impact_asset(lp) || strcmp(spark_family(lp), "corrosive")) continue;
        // an impact that already has goo must not get another goo emitter
        if (!effect_has_goo(effects[i], clone) && !append_emitter(effects[i], S.donor_effect, S.donor_emitter, e)) return 0;
    }
    return 1;
}

// ------------------------------------------------------------------------------------------------ the impact overlay
// the best neutral spark donor among metal impacts: an emitter whose enabled LODs are all eligible sparks, a math-based spark material first
static int neutral_donor(void* const* effects, int n, void** effect_out, void** emitter_out)
{
    char lp[256], mp[256];
    int best = 0;
    for (int i = 0; i < n; ++i) {
        live_lpath(effects[i], lp, sizeof(lp));
        if (!impact_asset(lp) || !strstr(lp, "metal") || strcmp(spark_family(lp), "neutral")) continue;
        UeArray* emitters = live_arr(effects[i], LO.ps_emitters);
        for (int m = 0; m < emitters->count; ++m) {
            void* emitter = emitters->data[m];
            if (!emitter) continue;
            UeArray* lods = live_arr(emitter, LO.em_lods);
            void* first = NULL; int all = 1;
            for (int l = 0; l < lods->count; ++l) {
                void* lod = lods->data[l];
                if (!lod || !live_lod_enabled(lod)) continue;
                if (!first) first = lod;
                all &= eligible(lp, lod) && spark_lod(emitter, lod);
            }
            if (!first || !all) continue;
            int score = strstr(live_lpath(live_lod_material(first), mp, sizeof(mp)), "math_based_spark") ? 2 : 1;
            if (score > best) { best = score; *effect_out = effects[i]; *emitter_out = emitter; }
        }
    }
    return best > 0;
}
// a spark-only copy of the donor effect (its authored settings, the one spark emitter), pinned until restore
static void prepare_overlay(void* source, void* emitter)
{
    char bad[64], a[256];
    void* clone = ue_construct(ue_class(source), ue_outer(source), 0x4, NULL);
    if (!clone || !live_pin(&S.pins, clone)) { S.state = "unavailable"; snprintf(S.error, sizeof(S.error), "Could not construct spark-only effect"); return; }
    if (!ue_copy_authored(source, clone, bad, sizeof(bad)) || !ue_array_assign(live_arr(clone, LO.ps_emitters), &emitter, 1, sizeof(void*))) {
        S.state = "unavailable"; snprintf(S.error, sizeof(S.error), "spark-only effect: %s not copied", bad); return;
    }
    if (!live_pin(&S.pins, source) || !live_pin(&S.pins, emitter)) { S.state = "unavailable"; snprintf(S.error, sizeof(S.error), "too many pins"); return; }
    S.tmpl = clone; S.state = "installed";
    logf_("bl2/live: sparks: overlay template %s from %s", ue_path(clone, a, sizeof(a)), ue_path(emitter, bad, sizeof(bad)));
}
// an impact first seen in the overlay: its combat link and spark records, as at discovery
static void discover_late_impact(void* effect)
{
    char lp[256], why[128]; LiveErr err = { why, sizeof(why) };
    if (set_has(S.late, S.nlate, effect) || S.nlate >= MAX_LATE) return;
    S.late[S.nlate++] = effect;
    if (!link_combat_effects(&effect, 1, &err)) { ++S.errors; snprintf(S.error, sizeof(S.error), "%s", why); }
    live_lpath(effect, lp, sizeof(lp));
    UeArray* emitters = live_arr(effect, LO.ps_emitters);
    for (int m = 0; m < emitters->count; ++m) {
        void* emitter = emitters->data[m];
        if (!emitter) continue;
        UeArray* lods = live_arr(emitter, LO.em_lods);
        for (int l = 0; l < lods->count; ++l) {
            void* lod = lods->data[l];
            if (!lod || !spark_lod(emitter, lod) || !eligible(lp, lod)) continue;
            void* spawn = UE_FIELD(lod, LO.lod_spawn, void*);
            if (recorded(spawn) || !live_spawn_scalable(spawn) || !record(spawn)) continue;
            set_add(S.spark_set, &S.nspark, spawn);
            if (fire_ember(lp, lod)) set_add(S.ember_set, &S.nember, spawn);
            S.dirty = 1;
        }
    }
}
static void spawn_overlay(void* pool, const unsigned char* args)
{
    unsigned char parms[64] = { 0 };
    if (ue_params_size(S.spawn_fn) > (int)sizeof(parms)) return;
    *(void**)(parms + S.p_template) = S.tmpl;
    memcpy(parms + S.p_location, args + S.p_location, 12);
    memcpy(parms + S.p_rotation, args + S.p_rotation, 12);
    if (S.has_attach) *(void**)(parms + S.p_attach) = *(void* const*)(args + S.p_attach);
    S.overlay_busy = 1;
    ue_call(pool, S.spawn_fn, parms);
    S.overlay_busy = 0;
    void** component = (void**)ue_return_value(S.spawn_fn, parms);
    if (component && *component) ++S.spawned;
    else { ++S.errors; snprintf(S.error, sizeof(S.error), "Emitter pool returned no component"); }
}
static void goo_hit(void* effect, const unsigned char* args);
// EmitterPool.SpawnEmitter, after the original: a spark burst for ground and elemental bullet impacts (impact_overlay)
static void impact_overlay(void* obj, void* func, void* parms, void* result, void* ctx)
{
    char lp[256];
    const unsigned char* args = (const unsigned char*)parms;
    if (S.overlay_busy || !live_effects_requested()) return;
    void* effect = *(void* const*)(args + S.p_template);
    if (S.goo_on && effect && effect != S.tmpl && effect != S.donor_effect) goo_hit(effect, args);
    if (!S.overlay_on) return;
    ++S.observed;
    if (!effect || effect == S.tmpl) return;
    live_lpath(effect, lp, sizeof(lp));
    int at = 0;
    while (at < S.nseen && S.seen[at].effect != effect) ++at;
    if (at == S.nseen && S.nseen < 64) { S.seen[at].effect = effect; snprintf(S.seen[at].lp, sizeof(S.seen[at].lp), "%s", lp); ++S.nseen; }
    if (at < S.nseen) { ++S.seen[at].n; S.seen[at].attached += S.has_attach && *(void* const*)(args + S.p_attach) != NULL; }
    if (!impact_asset(lp)) return;
    discover_late_impact(effect);
    if (at < S.nseen) S.seen[at].goo = liquid_clone() && effect_has_goo(effect, liquid_clone());
    if (!S.tmpl) {
        void *de, *dm;
        if (neutral_donor(&effect, 1, &de, &dm)) prepare_overlay(de, dm);
        if (!S.tmpl) return;
    }
    if (!strcmp(spark_family(lp), "fire")) return;                    // the authored fire impact stays as it is
    int fallback = elemental_impact(lp), surface = ground_impact(lp);
    if (fallback && S.has_attach && *(void* const*)(args + S.p_attach)) { ++S.attached_skipped; return; }
    int physical = !strncmp(lp, "fx_bulletimpacts_", 17);
    if (!surface && !fallback && !physical) return;
    const float* xyz = (const float*)(args + S.p_location);
    if (!isfinite(xyz[0]) || !isfinite(xyz[1]) || !isfinite(xyz[2])) return;
    double now = live_now();
    int keep = 0;
    for (int i = 0; i < S.nphysical; ++i) if (now - S.physical[i].t < .035) S.physical[keep++] = S.physical[i];
    S.nphysical = keep;
    if (physical) {
        if (S.nphysical == 128) { memmove(S.physical, S.physical + 1, sizeof(S.physical[0]) * 127); --S.nphysical; }
        S.physical[S.nphysical].t = now; memcpy(S.physical[S.nphysical].xyz, xyz, 12); ++S.nphysical;
    }
    if (fallback)
        for (int i = 0; i < S.nphysical; ++i) {
            double dx = xyz[0] - S.physical[i].xyz[0], dy = xyz[1] - S.physical[i].xyz[1], dz = xyz[2] - S.physical[i].xyz[2];
            if (dx * dx + dy * dy + dz * dz <= 64) { ++S.deduplicated; return; }
        }
    if (!surface && !fallback) return;
    ++S.ground_hits;
    if (fallback) ++S.fallback_hits;
    int key[3] = { (int)nearbyint(xyz[0] / 4), (int)nearbyint(xyz[1] / 4), (int)nearbyint(xyz[2] / 4) };
    for (int i = 0; i < S.nlast; ++i)
        if (!memcmp(S.last[i].key, key, sizeof(key)) && now - S.last[i].t < .035) { ++S.deduplicated; return; }
    keep = 0;
    for (int i = 0; i < S.ntimes; ++i) if (now - S.times[i] < 1) S.times[keep++] = S.times[i];
    S.ntimes = keep;
    if (S.ntimes >= 50) { ++S.limited; return; }
    keep = 0;
    for (int i = 0; i < S.nlast; ++i) if (now - S.last[i].t < .1 && memcmp(S.last[i].key, key, sizeof(key))) S.last[keep++] = S.last[i];
    S.nlast = keep;
    if (S.nlast < 256) { S.last[S.nlast].t = now; memcpy(S.last[S.nlast].key, key, sizeof(key)); ++S.nlast; }
    S.times[S.ntimes++] = now;
    spawn_overlay(obj, args);
}
static void* param_prop(void* f, const char* name) { unsigned char base; void* prop = NULL; return ue_param(f, &base, name, &prop) ? prop : NULL; }
// The world's emitter pool and its SpawnEmitter hook (impact_overlay), for the overlay and goo hits; 0 with S.state saying why.
static int hook_pool(void* world)
{
    static void* hooked;
    void* pool_prop = world ? ue_find_prop(ue_class(world), "MyEmitterPool") : NULL;
    S.pool = pool_prop ? UE_FIELD(world, ue_prop_offset(pool_prop), void*) : NULL;
    S.spawn_fn = S.pool ? ue_find_func(ue_class(S.pool), "SpawnEmitter") : NULL;
    if (!S.spawn_fn) { S.state = "unavailable"; snprintf(S.error, sizeof(S.error), "no emitter pool"); return 0; }
    void *pt = param_prop(S.spawn_fn, "EmitterTemplate"), *pl = param_prop(S.spawn_fn, "SpawnLocation"), *pr = param_prop(S.spawn_fn, "SpawnRotation");
    void* pa = param_prop(S.spawn_fn, "AttachToActor");
    if (!pt || !pl || !pr) { S.state = "unsupported_spawn_signature"; return 0; }
    S.p_template = ue_prop_offset(pt); S.p_location = ue_prop_offset(pl); S.p_rotation = ue_prop_offset(pr);
    S.has_attach = pa != NULL; S.p_attach = pa ? ue_prop_offset(pa) : 0;
    // one registration per process (hooks are not removed); the flags gate it
    if (hooked != S.spawn_fn) {
        if (!ue_add_hook(S.spawn_fn, UE_PROCESS_EVENT | UE_CALL_FUNCTION | UE_ARGS, NULL, impact_overlay, NULL, "live.SparkOverlay")) {
            S.state = "unavailable"; snprintf(S.error, sizeof(S.error), "SpawnEmitter not hooked"); return 0;
        }
        hooked = S.spawn_fn;
    }
    return 1;
}
static void install_overlay(void* const* effects, int n, void* world)
{
    if (!hook_pool(world)) return;
    S.overlay_on = 1; S.state = "waiting_for_metal_donor";
    void *de, *dm;
    if (neutral_donor(effects, n, &de, &dm)) prepare_overlay(de, dm);
}

// ------------------------------------------------------------------------------------------------ goo hits
// A weapon is corrosive when one of its instant-hit damage types (Engine.Weapon.InstantHitDamageTypeDefinitions) or the damage type of its
// default firing mode names corrosive.  Cached per weapon object; the last damage type is kept for the report.
static int corrosive_weapon(void* weapon)
{
    static void* p_types; static void* f_mode;
    char lp[256];
    if (weapon == S.last_weapon) return S.last_corrosive;
    S.last_weapon = weapon; S.last_corrosive = 0; S.last_damage[0] = 0;
    if (!weapon) return 0;
    if (!p_types) p_types = ue_find_prop(ue_find_class("Weapon"), "InstantHitDamageTypeDefinitions");
    if (p_types) {
        UeArray* types = (UeArray*)((unsigned char*)weapon + ue_prop_offset(p_types));
        for (int i = 0; i < types->count; ++i) {
            if (!types->data[i]) continue;
            live_lpath(types->data[i], lp, sizeof(lp));
            snprintf(S.last_damage, sizeof(S.last_damage), "%s", lp);
            if (strstr(lp, "corros")) return S.last_corrosive = 1;
        }
    }
    if (!f_mode) f_mode = ue_find_func(ue_class(weapon), "GetDamageTypeDefinitionForFiringMode");
    unsigned char parms[32] = { 0 };
    if (f_mode && ue_params_size(f_mode) <= (int)sizeof(parms)) {
        ue_call(weapon, f_mode, parms);
        void** type = (void**)ue_return_value(f_mode, parms);
        if (type && *type) {
            live_lpath(*type, lp, sizeof(lp));
            snprintf(S.last_damage, sizeof(S.last_damage), "%s", lp);
            if (strstr(lp, "corros")) return S.last_corrosive = 1;
        }
    }
    return 0;
}
static void* player_weapon(void)
{
    static void* p_weapon;
    void* pawn = live_pawn(live_player());
    if (!pawn) return NULL;
    if (!p_weapon) p_weapon = ue_find_prop(ue_find_class("Pawn"), "Weapon");
    return p_weapon ? UE_FIELD(pawn, ue_prop_offset(p_weapon), void*) : NULL;
}
// The player's trigger, from the controller's StartFire / StopFire (script calls, unlike the hits); ctx 1 = pressed.
static void trigger_post(void* obj, void* func, void* parms, void* result, void* ctx)
{
    if (obj != live_player()) return;
    S.trigger = ctx != NULL;
    if (!S.trigger) S.released = live_now();
}
// A take replay presses the trigger through unhooked calls: it reports the state here, so replays splash goo as played.
void sparks_trigger(int down) { trigger_post(live_player(), NULL, NULL, NULL, down ? (void*)1 : NULL); }
// From impact_overlay, for every effect the pool spawns: a physical bullet impact while the player fires a corrosive weapon gets goo, unless
// the game's own corrosive impact (which has goo) landed there a moment ago.
static void goo_hit(void* effect, const unsigned char* args)
{
    char lp[256];
    unsigned char spawn[64] = { 0 };
    live_lpath(effect, lp, sizeof(lp));
    if (!impact_asset(lp)) return;
    const float* xyz = (const float*)(args + S.p_location);
    if (!isfinite(xyz[0]) || !isfinite(xyz[1]) || !isfinite(xyz[2])) return;
    double now = live_now();
    int keep = 0;
    for (int i = 0; i < S.ngoo_last; ++i) if (now - S.goo_last[i].t < .05) S.goo_last[keep++] = S.goo_last[i];
    S.ngoo_last = keep;
    if (liquid_clone() && effect_has_goo(effect, liquid_clone())) {     // the game's corrosive impact: its goo is there already
        ++S.goo_present;
        if (S.ngoo_last < 32) { S.goo_last[S.ngoo_last].t = now; memcpy(S.goo_last[S.ngoo_last].xyz, xyz, 12); ++S.ngoo_last; }
        return;
    }
    if (strncmp(lp, "fx_bulletimpacts_", 17)) return;                  // physical surface impacts only
    ++S.hits;
    if (!S.trigger && now - S.released > .25) return;                   // not the player's shot (enemies', or long after it)
    if (!corrosive_weapon(player_weapon())) return;
    ++S.corrosive_hits;
    for (int i = 0; i < S.ngoo_last; ++i) {                            // pellets of one shot, or the game's own goo: one blob
        double dx = xyz[0] - S.goo_last[i].xyz[0], dy = xyz[1] - S.goo_last[i].xyz[1], dz = xyz[2] - S.goo_last[i].xyz[2];
        if (dx * dx + dy * dy + dz * dz <= 64) { ++S.goo_limited; return; }
    }
    keep = 0;
    for (int i = 0; i < S.ngoo_times; ++i) if (now - S.goo_times[i] < 1) S.goo_times[keep++] = S.goo_times[i];
    S.ngoo_times = keep;
    if (S.ngoo_times >= 40) { ++S.goo_limited; return; }
    if (ue_params_size(S.spawn_fn) > (int)sizeof(spawn)) return;
    // The splash: the main blob on the impact's own orientation (out of the surface it hit), then sprays tilted around it, a little off the
    // surface, so one hit throws goo in several directions.  PXPAR_BL2_GOO_SPLASH: blobs per hit (1-6, default 3; 1 = the main blob only).
    int rotation[3]; memcpy(rotation, args + S.p_rotation, 12);
    if (!rotation[0] && !rotation[1]) rotation[0] = 16384;              // no orientation given: straight up
    double pitch = rotation[0] * (6.283185307179586 / 65536), yaw = rotation[1] * (6.283185307179586 / 65536);
    float normal[3] = { (float)(cos(pitch) * cos(yaw)), (float)(cos(pitch) * sin(yaw)), (float)sin(pitch) };
    static const int tilt[6][2] = { { 0, 0 }, { 3600, 4200 }, { -2400, -4800 }, { 5200, -1500 }, { -4400, 2600 }, { 1800, 5600 } };
    int blobs = S.goo_splash, added = 0;
    unsigned turn = S.goo_added * 2654435761u;                          // a different spray pattern from hit to hit
    for (int b = 0; b < blobs; ++b) {
        int k = b ? 1 + (int)((turn >> (3 * b)) + b) % 5 : 0;
        float at[3] = { xyz[0] + normal[0] * (b ? 6.f : 0), xyz[1] + normal[1] * (b ? 6.f : 0), xyz[2] + normal[2] * (b ? 6.f : 0) };
        int r[3] = { rotation[0] + tilt[k][0], rotation[1] + tilt[k][1], rotation[2] };
        memset(spawn, 0, sizeof(spawn));
        *(void**)(spawn + S.p_template) = S.donor_effect;
        memcpy(spawn + S.p_location, at, 12);
        memcpy(spawn + S.p_rotation, r, 12);
        S.overlay_busy = 1;
        ue_call(S.pool, S.spawn_fn, spawn);
        S.overlay_busy = 0;
        void** component = (void**)ue_return_value(S.spawn_fn, spawn);
        if (component && *component) ++added;
    }
    if (!added) { ++S.errors; snprintf(S.error, sizeof(S.error), "Emitter pool returned no goo component"); return; }
    ++S.goo_added; S.goo_blobs += added;
    S.goo_times[S.ngoo_times++] = now;
    if (S.ngoo_last < 32) { S.goo_last[S.ngoo_last].t = now; memcpy(S.goo_last[S.ngoo_last].xyz, xyz, 12); ++S.ngoo_last; }
}
// The splash's speed and spread: the donor emitter's start velocity (ParticleModuleVelocity StartVelocity, StartVelocityRadial) and its
// spawn sphere (ParticleModuleLocationPrimitiveSphere StartRadius), scaled while goo hits run and put back by restore.  The authored goo
// leaves in a narrow column (StartVelocity uniform: x and y -50..50, z 50..400), so the sideways components widen by PXPAR_BL2_GOO_SPRAY
// (default 6) and the main one by PXPAR_BL2_GOO_SPEED (default 2.25); the radius by PXPAR_BL2_GOO_SPREAD (default 1.5).  Baked tables only
// (no distribution object), each once (the LODs share modules).  A table holds its overall min and max, then min/max samples (vector: 6
// floats each); scaling per component keeps it consistent, and the overall range is recomputed.  This edits the authored donor, so the
// game's own corrosive impact goo flies the same way.
enum { SPLASH_TABLES = 8, SPLASH_FLOATS = 32 };
static struct { float* table; int n; float saved[SPLASH_FLOATS]; } g_scaled[SPLASH_TABLES]; static int g_nscaled;
static void scale_dist(void* module, const char* name, int vector, const double factor[3], char* note, int cap)
{
    char part[96];
    void* prop = ue_find_prop(ue_class(module), name);
    void* st = prop ? ue_prop_extra(prop) : NULL;
    void *dp = st ? ue_find_prop(st, "Distribution") : NULL, *tp = st ? ue_find_prop(st, "LookupTable") : NULL;
    if (!dp || !tp || g_nscaled >= SPLASH_TABLES) return;
    unsigned char* d = (unsigned char*)module + ue_prop_offset(prop);
    UeArray* t = (UeArray*)(d + ue_prop_offset(tp));
    float* v = (float*)t->data;
    for (int i = 0; i < g_nscaled; ++i) if (g_scaled[i].table == v) return;  // shared by another LOD: done
    snprintf(part, sizeof(part), " %s[%d]%s", name, t->count, *(void**)(d + ue_prop_offset(dp)) ? " (curve object)" : "");
    if (strlen(note) + strlen(part) < (size_t)cap) strcat(note, part);
    for (int i = 0; v && i < t->count && i < 8; ++i) { snprintf(part, sizeof(part), " %.1f", v[i]); if (strlen(note) + strlen(part) < (size_t)cap) strcat(note, part); }
    int width = vector ? 3 : 1;
    if (*(void**)(d + ue_prop_offset(dp)) || !v || t->count < 2 + 2 * width || t->count > SPLASH_FLOATS || (t->count - 2) % (2 * width)) return;
    for (int i = 0; i < t->count; ++i) if (!isfinite(v[i])) return;
    g_scaled[g_nscaled].table = v; g_scaled[g_nscaled].n = t->count; memcpy(g_scaled[g_nscaled].saved, v, sizeof(float) * t->count); ++g_nscaled;
    float low = INFINITY, high = -INFINITY;
    for (int i = 2; i < t->count; ++i) {
        v[i] = (float)(v[i] * factor[vector ? (i - 2) % 3 : 2]);
        low = fminf(low, v[i]); high = fmaxf(high, v[i]);
    }
    v[0] = low; v[1] = high;
}
static void restore_splash(void)
{
    for (int i = g_nscaled - 1; i >= 0; --i) memcpy(g_scaled[i].table, g_scaled[i].saved, sizeof(float) * g_scaled[i].n);
    int bad=0;
    for(int i=0;i<g_nscaled;++i) bad+=memcmp(g_scaled[i].table,g_scaled[i].saved,sizeof(float)*g_scaled[i].n)!=0;
    if(g_nscaled) logf_("bl2/live: splash restore audit: %d velocity/radius tables, %d mismatches",g_nscaled,bad);
    g_nscaled = 0;
}
static double env_factor(const char* name, double fallback) { char e[32]; double v = GetEnvironmentVariableA(name, e, sizeof(e)) ? atof(e) : fallback; return fmax(.25, fmin(16, v)); }
static void scale_splash(void)
{
    char cn[64], note[768] = { 0 };
    restore_splash();
    double spray = env_factor("PXPAR_BL2_GOO_SPRAY", 6), speed = env_factor("PXPAR_BL2_GOO_SPEED", 2.25), spread = env_factor("PXPAR_BL2_GOO_SPREAD", 1.5);
    const double velocity[3] = { spray, spray, speed }, radius[3] = { spread, spread, spread };
    UeArray* lods = live_arr(S.donor_emitter, LO.em_lods);
    for (int l = 0; l < lods->count; ++l) {
        UeArray* modules = lods->data[l] ? live_arr(lods->data[l], LO.lod_modules) : NULL;
        for (int k = 0; modules && k < modules->count; ++k) {
            void* m = modules->data[k];
            if (!m) continue;
            ue_name(ue_class(m), cn, sizeof(cn));
            if (!strcmp(cn, "ParticleModuleVelocity")) { scale_dist(m, "StartVelocity", 1, velocity, note, sizeof(note)); scale_dist(m, "StartVelocityRadial", 0, velocity, note, sizeof(note)); }
            else if (!strcmp(cn, "ParticleModuleLocationPrimitiveSphere")) scale_dist(m, "StartRadius", 0, radius, note, sizeof(note));
        }
    }
    logf_("bl2/live: goo hits: splash sideways x%.2f, outward x%.2f, radius x%.2f; %d tables scaled; original:%s", spray, speed, spread, g_nscaled, note);
}
static void install_goo_hits(void* world)
{
    static int hooked;
    static const char* const fire[] = { "WillowGame.WillowPlayerController:StartFire", "Engine.PlayerController:StartFire",
                                        "WillowGame.WillowPlayerController:StopFire", "Engine.PlayerController:StopFire" };
    if (!S.donor_effect || !hook_pool(world)) return;
    if (!hooked) {
        for (int i = 0; i < 4; ++i) {
            void* f = ue_find_object("Function", fire[i]);
            if (f) hooked |= ue_add_hook(f, UE_PROCESS_EVENT | UE_CALL_FUNCTION, NULL, trigger_post, i < 2 ? (void*)1 : NULL, "live.GooTrigger");
        }
        if (!hooked) { logf_("bl2/live: goo hits: the fire controls could not be hooked"); return; }
    }
    S.goo_on = 1; S.trigger = 0; S.released = 0; S.last_weapon = NULL;
    char e[16]; S.goo_splash = GetEnvironmentVariableA("PXPAR_BL2_GOO_SPLASH", e, sizeof(e)) ? atoi(e) : 3;
    S.goo_splash = S.goo_splash < 1 ? 1 : S.goo_splash > 6 ? 6 : S.goo_splash;
    // once: the donor emitter's modules, for tuning the splash itself (its speed and spread)
    static int dumped;
    if (!dumped++) {
        char cn[64], line[512] = { 0 };
        UeArray* lods = live_arr(S.donor_emitter, LO.em_lods);
        UeArray* modules = lods->count && lods->data[0] ? live_arr(lods->data[0], LO.lod_modules) : NULL;
        for (int k = 0; modules && k < modules->count; ++k)
            if (modules->data[k] && strlen(line) + 66 < sizeof(line)) { strcat(line, " "); strcat(line, ue_name(ue_class(modules->data[k]), cn, sizeof(cn))); }
        logf_("bl2/live: goo hits: %d blobs per hit; donor emitter modules:%s", S.goo_splash, line);
    }
    scale_splash();
}

// ------------------------------------------------------------------------------------------------ the module
int sparks_discover(const LiveSystems* systems, void* world, LiveErr* e)
{
    char lp[256];
    if (!live_resolve(e)) return 0;
    S.spark_multiplier = env_mult("PXPAR_BL2_SPARK_MULTIPLIER", 1);
    S.ember_multiplier = env_mult("PXPAR_BL2_EMBER_MULTIPLIER", 2);
    if (!link_combat_effects(systems->v, systems->n, e)) return 0;
    if (env_is("PXPAR_BL2_SPARK_SURFACES", "1")) install_overlay(systems->v, systems->n, world);
    if (!env_is("PXPAR_BL2_GOO_HITS", "0")) install_goo_hits(world);
    for (int i = 0; i < systems->n; ++i) {
        void* effect = systems->v[i];
        live_lpath(effect, lp, sizeof(lp));
        if (!starts_any(lp, ROOTS)) continue;
        int impact = impact_asset(lp);
        int sprite_only = !strncmp(lp, "fx_bulletimpacts_", 17) || !strncmp(lp, "fx_bullet_impacts.", 18) || !strncmp(lp, "fx_bullet_impacts_px.", 21);
        UeArray* emitters = live_arr(effect, LO.ps_emitters);
        for (int m = 0; m < emitters->count; ++m) {
            void* emitter = emitters->data[m];
            if (!emitter) continue;
            UeArray* lods = live_arr(emitter, LO.em_lods);
            for (int l = 0; l < lods->count; ++l) {
                void* lod = lods->data[l];
                if (!lod || !eligible(lp, lod)) continue;
                int spark = impact && spark_lod(emitter, lod);
                if (sprite_only && !spark) continue;                  // plain impacts: only their sparks
                void* spawn = UE_FIELD(lod, LO.lod_spawn, void*);
                if (spark) set_add(S.spark_set, &S.nspark, spawn);
                if (fire_ember(lp, lod)) set_add(S.ember_set, &S.nember, spawn);
                if (recorded(spawn) || !live_spawn_scalable(spawn)) continue;
                if (!record(spawn)) return live_error(e, "too many sprite spawn modules");
            }
        }
    }
    logf_("bl2/live: sparks: %d spawn modules (%d spark, %d ember), %d combat links, overlay %s", S.nrecords, S.nspark, S.nember, S.nlinks, S.state);
    return 1;
}

// Only future emission changes; existing particles expire naturally.  Rate-only impact emitters multiply the count each impact emits; an ember
// emitter with authored bursts keeps its continuous rate.
void sparks_apply(float multiplier, int* emitters, int* writes)
{
    *emitters = *writes = 0;
    for (int i = 0; i < S.nrecords; ++i) {
        LiveSpawn* s = &S.records[i].s;
        int ember = set_has(S.ember_set, S.nember, s->spawn);
        double emission = set_has(S.spark_set, S.nspark, s->spawn) ? fmax(multiplier, S.spark_multiplier) : multiplier;
        if (ember) emission = S.ember_multiplier;
        float* lookup = live_rate(s->spawn);
        int changed = 0;
        for (int k = 0; k < 4; ++k) {
            double desired = ember && s->nbursts ? s->table[k] : s->table[k] * emission;
            if ((double)lookup[k] != desired) { lookup[k] = (float)desired; ++*writes; changed = 1; }
        }
        for (int b = 0; b < s->nbursts; ++b) {
            int count = s->count[b], low = s->low[b];
            int new_count = max(count, (int)fmin(2048, nearbyint(count * emission)));
            int new_low = low < 0 ? low : max(low, (int)fmin(2048, nearbyint(low * emission)));
            if (*live_burst(s->spawn, b, 0) != new_count) { *live_burst(s->spawn, b, 0) = new_count; ++*writes; changed = 1; }
            if (*live_burst(s->spawn, b, 1) != new_low) { *live_burst(s->spawn, b, 1) = new_low; ++*writes; changed = 1; }
        }
        *emitters += changed;
    }
}

// retry_impact_overlay (targeted lookups every 2 s, never the full walk again) and the status line the Python bridge logs every 10 s
void sparks_update(double now)
{
    static const char* const suffixes[] = { "LargeCal", "MediumCal", "SmallCal" };
    if (S.overlay_on && !S.tmpl && now >= S.retry_at) {
        S.retry_at = now + 2;
        for (int i = 0; i < 3; ++i) {
            char path[128]; void *de, *dm;
            snprintf(path, sizeof(path), "FX_BulletImpacts_Metal.Particles.Part_Impact_Metal_%s", suffixes[i]);
            void* effect = ue_find_object("ParticleSystem", path);
            if (effect && neutral_donor(&effect, 1, &de, &dm)) { discover_late_impact(effect); prepare_overlay(de, dm); break; }
        }
    }
    if (S.overlay_on && now - S.last_log >= 10) {
        logf_("bl2/live: sparks: state=%s; observed=%u; ground hits=%u (elemental %u); spawned=%u; deduplicated=%u; limited=%u; errors=%u%s%s",
              S.state, S.observed, S.ground_hits, S.fallback_hits, S.spawned, S.deduplicated, S.limited, S.errors, S.error[0] ? "; " : "", S.error);
        S.last_log = now;
    }
}
void sparks_stats(LiveSparkStats* o)
{
    o->state = S.state; o->spark_modules = S.nspark; o->ember_modules = S.nember; o->spark_multiplier = S.spark_multiplier; o->ember_multiplier = S.ember_multiplier;
    o->ground_hits = S.ground_hits; o->spawned = S.spawned; o->fallback_hits = S.fallback_hits; o->errors = S.errors;
}
void sparks_goo_hits(LiveGooHits* o)
{
    o->on = S.goo_on; o->hits = S.hits; o->corrosive_hits = S.corrosive_hits; o->goo_present = S.goo_present; o->goo_added = S.goo_added;
    o->limited = S.goo_limited; o->blobs = S.goo_blobs; o->last_damage = S.last_damage;
}
int sparks_seen(int i, const char** lp, unsigned* n, unsigned* attached, int* goo)
{
    if (i < 0 || i >= S.nseen) return 0;
    *lp = S.seen[i].lp; *n = S.seen[i].n; *attached = S.seen[i].attached; *goo = S.seen[i].goo;
    return 1;
}
int sparks_take_dirty(void) { int d = S.dirty; S.dirty = 0; return d; }

int sparks_restore(LiveErr* e)
{
    int ok = 1;
    if (S.overlay_on) logf_("bl2/live: sparks: overlay stopped; observed=%u; spawned=%u; deduplicated=%u; limited=%u; errors=%u", S.observed, S.spawned,
                            S.deduplicated, S.limited, S.errors);
    S.overlay_on = 0; S.tmpl = NULL; S.state = "stopped";
    restore_splash();
    S.goo_on = 0; S.trigger = 0; S.last_weapon = NULL; S.ngoo_last = S.ngoo_times = 0;
    S.hits = S.corrosive_hits = S.goo_present = S.goo_added = S.goo_limited = S.goo_blobs = 0;
    for (int i = S.nlinks - 1; i >= 0; --i) {
        if (!ue_array_assign(live_arr(S.links[i].effect, LO.ps_emitters), S.links[i].original, S.links[i].n, sizeof(void*))) ok = live_error(e, "combat link restore failed");
        free(S.links[i].original);
    }
    for (int i = 0; i < S.nrecords; ++i) live_spawn_restore(&S.records[i].s);
    int bad_spawns=0;
    for(int i=0;i<S.nrecords;++i) bad_spawns+=!live_spawn_restored(&S.records[i].s);
    if(S.nrecords) logf_("bl2/live: spark restore audit: %d emission tables, %d mismatches",S.nrecords,bad_spawns);
    if(bad_spawns) ok=live_error(e,"Spark emitter restoration readback failed");
    live_unpin_all(&S.pins);
    if (S.nrecords || S.nlinks) logf_("bl2/live: sparks: %d spawn modules and %d combat links restored", S.nrecords, S.nlinks);
    S.nrecords = S.nspark = S.nember = S.nlinks = S.nlate = S.nseen = S.nphysical = S.nlast = S.ntimes = 0;
    S.donor_effect = S.donor_emitter = NULL; S.dirty = 0; S.retry_at = 0; S.last_log = 0; S.error[0] = 0;
    S.observed = S.ground_hits = S.spawned = S.deduplicated = S.limited = S.errors = S.attached_skipped = S.fallback_hits = 0;
    return ok;
}
int sparks_records(void) { return S.nrecords; }
int sparks_fire_ember(const char* lp, void* lod) { return fire_ember(lp, lod); }
