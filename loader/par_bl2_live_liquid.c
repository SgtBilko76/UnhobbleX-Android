// par_bl2_live_liquid.c - LiquidEffects (the former tools/bl2_stress_scene.py) for the native BL2 Mode 3 bridge, step 4b of docs/BL2_NATIVE_EFFECTS.md.
// A separate cosmetic goo simulation: the effects whose emitters use the stock LargeGoo buffer get cloned emitter types that point at a
// clone of that buffer (larger pool, same size, material and flow), their spawn rates and bursts scale with the frame budget, and goo lives
// longer.  The original buffer is never modified.  Everything edited is pinned (RF_RootSet) until restored, and restore puts every link and
// table back.  The clone survives a toggle while its old blobs finish.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "par_bl2_live.h"

extern void logf_(const char* fmt, ...);
unsigned __cdecl PhysXParLiquidAttach(void* f);                      // par_bl2_liquid.cpp
unsigned __cdecl PhysXParLiquidStats(void* f, unsigned* out, unsigned size);
void __cdecl PhysXParLiquidStockSystem(void* buffer, void* psys);

enum { RF_ROOTSET = 0x4000, MAX_LINKS = 512, MAX_TABLES = 512, MAX_PINS = 2048, MAX_TYPES = 256, MAX_CACHED = 16 };
static const char SOURCE[] = "FX_FluidRendering_Px.SPH.LargeGoo";

// the goo buffer's and lifetime module's offsets, looked up by name once
static struct {
    int ok;
    int sys_psys, sys_cascade, sys_ingame, sys_max1, sys_max2, sys_reserve, sys_dyncoll;
    unsigned ingame_mask, dyncoll_mask;
    int life_dist;
} P;

typedef struct { void *lod, *original; } Link;
typedef struct { void* module; int n; float* table; } Life;
typedef struct { void *system, *type; char key[192]; } Type;

static void* g_cached[MAX_CACHED]; static int g_ncached;               // class-level in Python: kept across toggles
static Type g_types[MAX_TYPES]; static int g_ntypes;
static LivePin g_pins[MAX_PINS];
static struct {
    void* clone;
    void* source;                                                     // the stock LargeGoo buffer, adopted while Mode 3 is on
    unsigned last_stock;
    Link links[MAX_LINKS]; int nlinks;
    LiveSpawn spawns[MAX_TABLES]; int nspawns;
    Life lifes[MAX_TABLES]; int nlifes;
    LivePins pins;
    int lifetimes_applied;
    unsigned last_state;
    double last_stats, next_stock_search;
} Q = { .pins = { g_pins, 0, MAX_PINS } };

static int env_int(const char* name, int fallback) { char e[32]; return GetEnvironmentVariableA(name, e, sizeof(e)) ? atoi(e) : fallback; }
static int env_is(const char* name, const char* value) { char e[16]; return GetEnvironmentVariableA(name, e, sizeof(e)) && !strcmp(e, value); }

static int resolve(LiveErr* e)
{
    if (P.ok) return 1;
    if (!live_resolve(e)) return 0;
    void *sys = ue_find_class("PhysXParticleSystem"), *life = ue_find_class("ParticleModuleLifetime");
    if (!sys || !life) return live_error(e, "goo classes missing");
    void* f[8] = {
        ue_find_prop(sys, "PSys"), ue_find_prop(sys, "CascadeScene"), ue_find_prop(sys, "bIsInGame"), ue_find_prop(sys, "MaxParticles1"),
        ue_find_prop(sys, "MaxParticles2"), ue_find_prop(sys, "ParticleSpawnReserve"), ue_find_prop(sys, "bDynamicCollision"), ue_find_prop(life, "Lifetime"),
    };
    for (int i = 0; i < 8; ++i) if (!f[i]) return live_error(e, "goo property %d missing", i);
    P.sys_psys = ue_prop_offset(f[0]); P.sys_cascade = ue_prop_offset(f[1]); P.sys_ingame = ue_prop_offset(f[2]); P.ingame_mask = (unsigned)(UINT_PTR)ue_prop_extra(f[2]);
    P.sys_max1 = ue_prop_offset(f[3]); P.sys_max2 = ue_prop_offset(f[4]); P.sys_reserve = ue_prop_offset(f[5]);
    P.sys_dyncoll = ue_prop_offset(f[6]); P.dyncoll_mask = (unsigned)(UINT_PTR)ue_prop_extra(f[6]);
    P.life_dist = ue_prop_offset(f[7]);
    return P.ok = 1;
}
#define AT(o, off, T) UE_FIELD(o, off, T)
static int in_game(void* sys) { return (AT(sys, P.sys_ingame, unsigned) & P.ingame_mask) != 0; }
static UeArray* life_table(void* module) { return (UeArray*)((unsigned char*)module + P.life_dist + LO.dist_table); }

// retire_unused: a cached buffer with no live blobs is let go (unpinned, for garbage collection), with the emitter types made for it
static void retire_unused(void)
{
    int keep = 0;
    for (int i = 0; i < g_ncached; ++i)
        if (in_game(g_cached[i])) g_cached[keep++] = g_cached[i];
        else *ue_flags(g_cached[i]) &= ~(unsigned long long)RF_ROOTSET;
    g_ncached = keep;
    int remaining = 0;
    for (int i = 0; i < g_ntypes; ++i) {
        int kept = 0;
        for (int k = 0; k < g_ncached; ++k) kept |= g_types[i].system == g_cached[k];
        if (kept) g_types[remaining++] = g_types[i];
        else *ue_flags(g_types[i].type) &= ~(unsigned long long)RF_ROOTSET;
    }
    g_ntypes = remaining;
}

int liquid_discover(const LiveSystems* systems, LiveErr* e)
{
    char key[192], bad[64], cn[32];
    if (!resolve(e)) return 0;
    retire_unused();
    void* source = ue_find_object("PhysXParticleSystem", SOURCE);
    if (!source) return 1;                                            // this map or loadout has not loaded the goo assets yet
    Q.source = source;
    PhysXParLiquidStockSystem(source, AT(source, P.sys_psys, void*));  // Exact/Off: the clone keeps to the stock size
    // Constructed from defaults with only the authored properties copied: a live template would bring native pointers and transient state.
    if (g_ncached) Q.clone = g_cached[g_ncached - 1];
    else {
        Q.clone = ue_construct(ue_class(source), ue_outer(source), 0x4004, NULL);
        if (!Q.clone) return live_error(e, "Could not create enhanced goo buffer.");
        g_cached[g_ncached++] = Q.clone;
        if (!ue_copy_authored(source, Q.clone, bad, sizeof(bad))) return live_error(e, "enhanced goo buffer: %s not copied", bad);
        if (AT(Q.clone, P.sys_psys, void*) || AT(Q.clone, P.sys_cascade, void*) || in_game(Q.clone))
            return live_error(e, "Enhanced goo buffer inherited native simulation state.");
        // The player reproduction disappears around 32768 published records: the whole allocation, spawn reserve included, is bounded.
        int pool_max = env_int("PXPAR_BL2_POOL_MAX", 61000), reserve = AT(source, P.sys_reserve, int);
        if (pool_max < 24000 || pool_max > 61000 || reserve < 0 || reserve >= pool_max) return live_error(e, "Invalid enhanced liquid pool/reserve budget.");
        int high = min(60000, pool_max - reserve);
        AT(Q.clone, P.sys_max1, int) = min(max(AT(source, P.sys_max1, int), 12000), high);
        AT(Q.clone, P.sys_max2, int) = high;
        if (!env_is("PXPAR_BL2_HYBRID", "1")) AT(Q.clone, P.sys_dyncoll, unsigned) &= ~P.dyncoll_mask;
        // static ground collision and the original size, material and flow stay
    }
    for (int i = 0; i < systems->n; ++i) {
        UeArray* emitters = live_arr(systems->v[i], LO.ps_emitters);
        for (int m = 0; m < emitters->count; ++m) {
            void* emitter = emitters->data[m];
            if (!emitter) continue;
            UeArray* lods = live_arr(emitter, LO.em_lods);
            for (int l = 0; l < lods->count; ++l) {
                void* lod = lods->data[l];
                void* typ = lod ? AT(lod, LO.lod_type, void*) : NULL;
                if (!typ || live_physx_system(typ) != source) continue;
                // Renderer emitters too: left on the stock buffer they would simulate new blobs without rendering them.
                int seen = 0;
                for (int k = 0; k < Q.nlinks; ++k) seen |= Q.links[k].lod == lod;
                if (!seen) {
                    ue_path(typ, key, sizeof(key));
                    void* cloned = NULL;
                    for (int k = 0; k < g_ntypes; ++k) if (g_types[k].system == Q.clone && !strcmp(g_types[k].key, key)) cloned = g_types[k].type;
                    if (!cloned) {
                        if (g_ntypes >= MAX_TYPES) return live_error(e, "too many enhanced goo emitter types");
                        cloned = ue_construct(ue_class(typ), ue_outer(typ), 0x4004, NULL);
                        if (!cloned) return live_error(e, "Could not create enhanced goo emitter type.");
                        g_types[g_ntypes].system = Q.clone; g_types[g_ntypes].type = cloned; strcpy(g_types[g_ntypes].key, key); ++g_ntypes;
                        if (!ue_copy_authored(typ, cloned, bad, sizeof(bad))) return live_error(e, "enhanced goo emitter type: %s not copied", bad);
                        AT(cloned, LO.typ_sys, void*) = Q.clone;
                    }
                    // the original type module must survive garbage collection while detached, until restored
                    if (Q.nlinks >= MAX_LINKS || !live_pin(&Q.pins, lod) || !live_pin(&Q.pins, typ)) return live_error(e, "too many goo emitter links");
                    Q.links[Q.nlinks].lod = lod; Q.links[Q.nlinks].original = typ; ++Q.nlinks;
                    AT(lod, LO.lod_type, void*) = cloned;
                }
                void* spawn = AT(lod, LO.lod_spawn, void*);
                int seen_spawn = 0;
                for (int k = 0; k < Q.nspawns; ++k) seen_spawn |= Q.spawns[k].spawn == spawn;
                if (spawn && !seen_spawn && live_spawn_scalable(spawn)) {
                    if (Q.nspawns >= MAX_TABLES || !live_pin(&Q.pins, spawn)) return live_error(e, "too many goo spawn modules");
                    live_spawn_save(spawn, &Q.spawns[Q.nspawns++]);
                }
                UeArray* modules = live_arr(lod, LO.lod_modules);
                for (int k = 0; k < modules->count; ++k) {
                    void* module = modules->data[k];
                    if (!module || strcmp(ue_name(ue_class(module), cn, sizeof(cn)), "ParticleModuleLifetime")) continue;
                    int seen_life = 0;
                    for (int j = 0; j < Q.nlifes; ++j) seen_life |= Q.lifes[j].module == module;
                    if (seen_life) continue;
                    unsigned char* life = (unsigned char*)module + P.life_dist;
                    UeArray* t = life_table(module);
                    int ok = !*(void**)(life + LO.dist_ptr) && (life[LO.dist_op] == 1 || life[LO.dist_op] == 2) && t->count > 0;
                    for (int j = 0; ok && j < t->count; ++j) ok = isfinite(((float*)t->data)[j]) && ((float*)t->data)[j] >= 10;
                    if (!ok) continue;
                    if (Q.nlifes >= MAX_TABLES || !live_pin(&Q.pins, module)) return live_error(e, "too many goo lifetime modules");
                    Life* lf = &Q.lifes[Q.nlifes];
                    lf->module = module; lf->n = t->count; lf->table = (float*)malloc(sizeof(float) * t->count);
                    if (!lf->table) return live_error(e, "out of memory");
                    memcpy(lf->table, t->data, sizeof(float) * t->count);
                    ++Q.nlifes;
                }
            }
        }
    }
    logf_("bl2/live: goo: Pro Max buffer %s (pool %d / %d), %d emitter links, %d spawn and %d lifetime tables", ue_path(Q.clone, key, sizeof(key)),
          AT(Q.clone, P.sys_max1, int), AT(Q.clone, P.sys_max2, int), Q.nlinks, Q.nspawns, Q.nlifes);
    return 1;
}

// The emission multiplier is 1x to 3x over the budget's 1x to 16x; only future emission changes, existing blobs expire naturally.  Values are
// compared and counted as the Python does (the table's float against the double product), for the same parameter-write telemetry.
void liquid_apply(float showcase, int* emitters, int* writes)
{
    double multiplier = 1 + 2 * (fmax(1, fmin(16, showcase)) - 1) / 15;
    *emitters = *writes = 0;
    for (int i = 0; i < Q.nspawns; ++i) {
        LiveSpawn* s = &Q.spawns[i];
        float* lookup = live_rate(s->spawn);
        int changed = 0;
        for (int k = 0; k < 4; ++k) {
            double desired = s->table[k] * multiplier;
            if ((double)lookup[k] != desired) { lookup[k] = (float)desired; ++*writes; changed = 1; }
        }
        for (int b = 0; b < s->nbursts; ++b) {
            int count = s->count[b], low = s->low[b];
            int new_count = max(count, (int)fmin(8192, nearbyint(count * multiplier)));
            int new_low = low < 0 ? low : max(low, (int)fmin(8192, nearbyint(low * multiplier)));
            if (*live_burst(s->spawn, b, 0) != new_count) { *live_burst(s->spawn, b, 0) = new_count; ++*writes; changed = 1; }
            if (*live_burst(s->spawn, b, 1) != new_low) { *live_burst(s->spawn, b, 1) = new_low; ++*writes; changed = 1; }
        }
        *emitters += changed;
    }
    // Lifetimes do not follow the multiplier: the fixed retention change is applied once per activation.
    if (!Q.lifetimes_applied) {
        for (int i = 0; i < Q.nlifes; ++i) {
            float* lookup = (float*)life_table(Q.lifes[i].module)->data;
            int changed = 0;
            for (int k = 0; k < Q.lifes[i].n; ++k) {
                double value = Q.lifes[i].table[k], desired = fmax(value, fmin(60, value * 2));
                if ((double)lookup[k] != desired) { lookup[k] = (float)desired; ++*writes; changed = 1; }
            }
            *emitters += changed;
        }
        Q.lifetimes_applied = 1;
    }
}

// native_status: once the clone simulates (its PhysX system exists), the loader's settled-liquid retirement is attached to it (normal profile).
// The stock buffer is adopted too: goo it already holds (born in Exact/Off) moves into the same cheap pool, drawn by its own system, and
// goes back to the native solver when Mode 3 ends. Its emitters point at the clone meanwhile, so it only drains.
static const char* const states[] = { "unavailable", "queued", "attached", "failed" };
static void adopt_stock(void)
{
    void* stock = Q.source && env_is("PXPAR_BL2_SETTLED", "1") && !env_is("PXPAR_BL2_ADOPT_STOCK", "0") ? AT(Q.source, P.sys_psys, void*) : NULL;
    if (!stock) return;
    PhysXParLiquidStockSystem(Q.source, stock);
    PhysXParLiquidAttach(stock);
    unsigned counts[6] = { 0 };
    PhysXParLiquidStats(stock, counts, 6);
    if (counts[0] != Q.last_stock)
        logf_("bl2/live: goo: stock goo %s; native %u, visible %u, resting %u", counts[0] < 4 ? states[counts[0]] : "unknown", counts[1], counts[2], counts[3]);
    Q.last_stock = counts[0];
}
void liquid_status(void)
{
    adopt_stock();
    void* system = Q.clone && env_is("PXPAR_BL2_SETTLED", "1") ? AT(Q.clone, P.sys_psys, void*) : NULL;
    if (!system) return;
    PhysXParLiquidAttach(system);
    unsigned counts[6] = { 0 };
    PhysXParLiquidStats(system, counts, 6);
    double now = live_now();
    if (counts[0] != Q.last_state || now - Q.last_stats >= 10) {
        logf_("bl2/live: goo: settled liquid %s; native %u, visible %u, resting %u, retired %u, steps %u", counts[0] < 4 ? states[counts[0]] : "unknown",
              counts[1], counts[2], counts[3], counts[4], counts[5]);
        Q.last_state = counts[0]; Q.last_stats = now;
    }
}

int liquid_stock_update(LiveErr* e)
{
    if (!resolve(e)) return 0;
    double now = live_now();
    if (!Q.source && now >= Q.next_stock_search) {
        Q.next_stock_search = now + 1;
        Q.source = ue_find_object("PhysXParticleSystem", SOURCE);
        if (Q.source && !live_pin(&Q.pins, Q.source)) return live_error(e, "could not pin stock goo system");
    }
    adopt_stock();
    return 1;
}

int liquid_available(void) { return Q.source != NULL; }

int liquid_restore(LiveErr* e)
{
    int bad_links=0,bad_spawns=0,bad_lives=0;
    for (int i = 0; i < Q.nlinks; ++i) AT(Q.links[i].lod, LO.lod_type, void*) = Q.links[i].original;
    for (int i = 0; i < Q.nspawns; ++i) live_spawn_restore(&Q.spawns[i]);
    for (int i = 0; i < Q.nlinks; ++i) bad_links+=AT(Q.links[i].lod,LO.lod_type,void*)!=Q.links[i].original;
    for (int i = 0; i < Q.nspawns; ++i) bad_spawns+=!live_spawn_restored(&Q.spawns[i]);
    for (int i = 0; i < Q.nlifes; ++i) {
        memcpy(life_table(Q.lifes[i].module)->data, Q.lifes[i].table, sizeof(float) * Q.lifes[i].n);
        bad_lives+=memcmp(life_table(Q.lifes[i].module)->data,Q.lifes[i].table,sizeof(float)*Q.lifes[i].n)!=0;
        free(Q.lifes[i].table);
    }
    live_unpin_all(&Q.pins);
    if (Q.nlinks) logf_("bl2/live: goo: %d emitter links, %d spawn and %d lifetime tables restored", Q.nlinks, Q.nspawns, Q.nlifes);
    if (Q.nlinks) logf_("bl2/live: goo restore audit: links %d, emission %d, lifetime %d mismatches",bad_links,bad_spawns,bad_lives);
    Q.nlinks = Q.nspawns = Q.nlifes = 0;
    Q.lifetimes_applied = 0; Q.clone = NULL; Q.source = NULL; Q.last_state = Q.last_stock = 0; Q.next_stock_search = 0;
    return !(bad_links || bad_spawns || bad_lives) || live_error(e,"Goo emitter restoration readback failed");
}

int liquid_links(void) { return Q.nlinks; }
static void* monitored_system(void)
{
    void* buffer = Q.clone ? Q.clone : Q.source;
    return buffer && env_is("PXPAR_BL2_SETTLED", "1") ? AT(buffer, P.sys_psys, void*) : NULL;
}
// native_status's numbers for a report (state, native, visible, resting, retired, steps); 0 while the clone has no PhysX system
int liquid_counts(unsigned out[6])
{
    void* system = monitored_system();
    memset(out, 0, sizeof(unsigned) * 6);
    return system ? (PhysXParLiquidStats(system, out, 6), 1) : 0;
}
void* liquid_clone(void) { return Q.clone; }
unsigned __cdecl PhysXParLiquidCounters(void* f, unsigned long long* out, unsigned size);   // par_bl2_liquid.cpp (W1)
unsigned __cdecl PhysXParLiquidCounterNames(char* out, unsigned size);
// The liquid's stage timers (W1 counters named *_us_total / *_us_max: microseconds, PXPAR_BL2_W1=1 only) for a report, as name/value pairs.
int liquid_timing(const char** names, unsigned long long* values, int cap)
{
    static char text[4096]; static const char* field[256]; static int nfields;
    unsigned long long raw[260];
    void* system = monitored_system();
    if (!system) return 0;
    if (!nfields) {
        if (!PhysXParLiquidCounterNames(text, sizeof(text))) return 0;
        for (char* t = strtok(text, ","); t && nfields < 256; t = strtok(NULL, ",")) { char* k = strchr(t, ':'); if (k) *k = 0; field[nfields++] = t; }
    }
    unsigned got = PhysXParLiquidCounters(system, raw, 260);
    int n = 0;
    for (int i = 0; i + 2 < (int)got && i < nfields && n < cap; ++i)
        if (strstr(field[i], "_us_total") || strstr(field[i], "_us_max")) { names[n] = field[i]; values[n++] = raw[2 + i]; }
    return n;
}
