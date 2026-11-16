// par_bl2_live.h - the native BL2 Mode 3 bridge's effect modules (par_bl2_live*.c; docs/BL2_NATIVE_EFFECTS.md step 4).  Game thread only.
#pragma once
#include "par_bl2_ue3.h"

// A module call that fails writes why into err and returns 0; the bridge then fails Mode 3 and restores, as the Python bridge does on a raise.
typedef struct { char* text; int cap; } LiveErr;
int live_error(LiveErr* e, const char* fmt, ...);                   // always 0

// ------------------------------------------------------------------------------------------------ shared (par_bl2_live.c)
// Particle asset offsets, looked up by name once (live_resolve).
typedef struct {
    int ps_emitters, em_lods, lod_enabled, lod_required, lod_type, lod_spawn, lod_modules, req_material, typ_sys, sys_method;
    unsigned lod_enabled_mask;
    int spawn_rate, spawn_bursts, burst_size, burst_count, burst_low, burst_dist;
    int dist_ptr, dist_op, dist_table;                              // within a RawDistributionFloat
} LiveOffsets;
extern LiveOffsets LO;
int live_resolve(LiveErr* e);
UeArray* live_arr(void* obj, int offset);
const char* live_lpath(void* obj, char* buf, int cap);              // the path in lower case; "" for NULL
int live_lod_enabled(void* lod);
void* live_lod_material(void* lod);                                 // RequiredModule.Material
void* live_physx_system(void* typ);                                 // a PhysX type data module's PhysXParSys; NULL for any other module

typedef struct { void** v; int n; } LiveSystems;                    // the loaded ParticleSystems (exact class), for one discovery

// A spawn module's fixed rate and plain bursts, saved for restore (only such modules are scaled: fail closed for curves and distributions).
enum { LIVE_MAX_BURSTS = 16 };
typedef struct { void* spawn; float table[4]; int nbursts; int count[LIVE_MAX_BURSTS], low[LIVE_MAX_BURSTS]; } LiveSpawn;
int live_spawn_scalable(void* spawn);
void live_spawn_save(void* spawn, LiveSpawn* s);
void live_spawn_restore(const LiveSpawn* s);
int live_spawn_restored(const LiveSpawn* s);
float* live_rate(void* spawn);                                      // the four RateScale lookup entries
int* live_burst(void* spawn, int b, int low);                       // BurstList[b].Count, or .CountLow

// Pins (RF_RootSet) kept until restored; restore clears the bit only on objects that were not rooted before.
typedef struct { void* obj; int was_rooted; } LivePin;
typedef struct { LivePin* v; int n, cap; } LivePins;
int live_pin(LivePins* p, void* obj);
void live_unpin_all(LivePins* p);

double live_now(void);
int live_effects_requested(void);                                  // current request, including between bridge updates
void* live_player_controller(void);                                 // engine.GamePlayers[0].Actor; NULL in menus
void* live_pawn(void* pc);
void* live_player(void);                                             // the local player's controller (game thread), NULL before the engine
int live_paused(void* pc);

// Spawning any loaded effect at will (docs/BL2_NATIVE_EFFECTS.md, "Spawning effects"): find it by path, place it in front of the player, spawn
// it through the world's emitter pool.  hooked: hooks (the spark overlay, a player's SDK) see the spawn as they see the game's own.
void* live_find_effect(const char* path);                            // a loaded ParticleSystem; NULL when its package is not loaded
int live_in_front(void* pc, float distance, float height, float location[3], int rotation[3]);
void* live_spawn_effect(void* pc, void* effect, const float location[3], const int rotation[3], int hooked);   // the ParticleSystemComponent

// ------------------------------------------------------------------------------------------------ modules
// LiquidEffects (par_bl2_live_liquid.c): a separate cosmetic goo buffer and emitter types for the effects that use the stock LargeGoo, spawn
// and lifetime tables scaled; the original buffer is never modified.
int liquid_discover(const LiveSystems* systems, LiveErr* e);
int liquid_stock_update(LiveErr* e);
int liquid_available(void);
void liquid_apply(float showcase, int* emitters, int* writes);
void liquid_status(void);                                            // native settled-liquid attach (native_status), every update while active
int liquid_restore(LiveErr* e);
int liquid_links(void);
int liquid_counts(unsigned out[6]);                                  // native_status for a report: state, native, visible, resting, retired, steps
void* liquid_clone(void);
int liquid_timing(const char** names, unsigned long long* values, int cap);   // stage timers (microseconds) for a report; PXPAR_BL2_W1=1

// EnhancedEffects' sprites (par_bl2_live_sparks.c): spark and sprite emission records, the corrosive goo donor linked into impacts without
// goo, and the impact overlay that adds a spark burst to ground and elemental impacts (PXPAR_BL2_SPARK_SURFACES=1).
int sparks_discover(const LiveSystems* systems, void* world, LiveErr* e);
void sparks_apply(float multiplier, int* emitters, int* writes);
void sparks_update(double now);                                      // the overlay's donor retry and status log
int sparks_take_dirty(void);                                         // records added since the last apply (late impacts)
int sparks_restore(LiveErr* e);
int sparks_records(void);
typedef struct { const char* state; int spark_modules, ember_modules; double spark_multiplier, ember_multiplier; unsigned ground_hits, spawned, fallback_hits, errors; } LiveSparkStats;
void sparks_stats(LiveSparkStats* out);                             // for a test scene's report
typedef struct { int on; unsigned hits, corrosive_hits, goo_present, goo_added, limited, blobs; const char* last_damage; } LiveGooHits;
void sparks_goo_hits(LiveGooHits* out);
void sparks_trigger(int down);                                       // a take replay's trigger, for goo hits (its calls are unhooked)                              // goo on every corrosive bullet hit: counters for a test scene's report
int sparks_seen(int i, const char** lp, unsigned* n, unsigned* attached, int* goo);   // effects spawned while the overlay ran (report diagnostics)
int sparks_fire_ember(const char* lp, void* lod);                    // the incendiary impact's ember emitter LOD (lp: the effect's lower-case path)

// RocketEmbers (par_bl2_live_embers.c): fire cinder bursts where rocket projectiles explode, from a once-per-process template on a private
// independent-particle pool; no shared asset is edited.
void embers_install(const LiveSystems* systems);
void embers_update(double now);                                      // the donor retry, pool sampling and status log
void embers_close(void);
void* embers_template(void);                                         // NULL until the incendiary donor has been loaded
void* embers_spawn(void* actor, const float location[3], const int rotation[3]);   // a burst through actor's world emitter pool

// PlayerEnhancements (par_bl2_live_player.c): the Pro Max local-player controls (unlimited ammo, flight) while Mode 3 runs with Pro Max.
void player_open(void);                                              // with the bridge (LiveEffects creates it); its PlayerTick hook checks the request
void player_restore(void);                                           // land and put the ammo flag back
void player_close(void);

// ------------------------------------------------------------------------------------------------ test scenes (par_bl2_scene.c, step 6)
// The panel's disposable BL2 test scenes without the mod SDK: started when UNHOBBLEX_BL2_SCENE names the runner's scene file.
int scene_wanted(void);                                              // UNHOBBLEX_BL2_SCENE is set (any thread)
void scene_start(void);                                              // from the bridge's start thread once the engine exists: save guards and hooks
void scene_tick(double now);                                         // the viewport tick, after the bridge's update (0.1 s)
typedef struct { int active; float multiplier, smoothed_ms, apply_ms, discover_ms; } LiveBudget;
void live_budget(LiveBudget* out);                                   // the bridge's frame budget, for a scene's report
