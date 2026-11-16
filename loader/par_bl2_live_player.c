// par_bl2_live_player.c - PlayerEnhancements (the former tools/bl2_stress_scene.py) for the native BL2 Mode 3 bridge, step 4e of
// docs/BL2_NATIVE_EFFECTS.md.  The Pro Max local-player conveniences, only while the panel asks for Mode 3 with Pro Max: unlimited ammo
// (the inventory manager's bInfiniteAmmo, ammo and grenade pools refilled every 0.25 s) and flight.  Never alters inventory definitions or
// other pawns.
//
// Flight is UE3's own ghost/fly cheat path: no-clip collision flags, the controller's PlayerFlying state (its BeginState sets PHYS_Flying
// and its PlayerMove keeps it there, where the walking state put the pawn back into falling every tick) and bCheatFlying.  After PlayerMove,
// this hook sets the pawn's velocity from the keys and the engine's flying physics moves it; nothing is teleported.  Hold Space for 1 s to
// take off (walking or falling only), W/S along the view, A/D sideways, Space/C up and down, Shift for 4x; Ctrl lands (after 2 s in the air).
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "par_bl2_live.h"
#include "par_ctl.h"

extern void logf_(const char* fmt, ...);

static const double FLY_SPEED = 1000, FLY_BOOST = 4, FLY_LIFT = .8, FLY_ACCEL = 8;   // units/s; Shift multiplier; Space/C share; full speed in 1/8 s
enum { PHYS_WALKING = 1, PHYS_FALLING = 2, PHYS_FLYING = 4 };
typedef struct { int index, number; } FName;

static struct {
    int ok;
    int collide_world, collide_actors, block_actors, ignore_encroachers, physics, velocity, acceleration, location;   // Actor
    unsigned m_collide_world, m_collide_actors, m_block_actors, m_ignore_encroachers;
    int cheat_flying, rotation; unsigned m_cheat_flying;                                                            // PlayerController
    int air_speed, accel_rate, inv_manager;                                                                         // Pawn
    int infinite_ammo; unsigned m_infinite_ammo;                                                                    // WillowInventoryManager
    int pool_manager, pools, npools, definition;                                                                    // resource pools (a fixed array)
    void *tick_fn;
    int fly_state;                                                                                                  // FName index of PlayerFlying
} O;

static struct {
    int open, hooked;
    void *pawn, *inv;
    int infinite;                                     // the inventory manager's own bInfiniteAmmo, put back on restore
    int flying;
    struct { int physics, collide_world, collide_actors, block_actors, ignore_encroachers, cheat; FName state; float air_speed, accel_rate; double mounted; void* pc; } saved;
    double hold, refill_at;
    int has_hold, rearm, ctrl_down;
    char error[160];
    unsigned moves;
    const char* physics_backend;
} P = { .rearm = 1, .physics_backend = "native" };

static const char* g_stage = "";                                 // the step a fault happened in, for the log
static void* prop(const char* cls, const char* name) { void* c = ue_find_class(cls); return c ? ue_find_prop(c, name) : NULL; }
static int resolve(void)
{
    if (O.ok) return O.ok > 0;
    void* f[18] = {
        prop("Actor", "bCollideWorld"), prop("Actor", "bCollideActors"), prop("Actor", "bBlockActors"), prop("Actor", "bIgnoreEncroachers"),
        prop("Actor", "Physics"), prop("Actor", "Velocity"), prop("Actor", "Acceleration"), prop("Actor", "Location"),
        prop("PlayerController", "bCheatFlying"), prop("Actor", "Rotation"), prop("Pawn", "AirSpeed"), prop("Pawn", "AccelRate"),
        prop("Pawn", "InvManager"), prop("WillowInventoryManager", "bInfiniteAmmo"), prop("WillowPlayerController", "ResourcePoolManager"),
        prop("ResourcePoolManager", "ResourcePools"), prop("ResourcePool", "Definition"), NULL,
    };
    O.tick_fn = ue_find_object("Function", "WillowGame.WillowPlayerController:PlayerTick");
    O.fly_state = ue_find_name("PlayerFlying");
    for (int i = 0; i < 17; ++i) if (!f[i]) { logf_("bl2/live: player: property %d missing; Pro Max player controls off", i); O.ok = -1; return 0; }
    if (!O.tick_fn || O.fly_state < 0) { logf_("bl2/live: player: PlayerTick or the PlayerFlying state missing; Pro Max player controls off"); O.ok = -1; return 0; }
#define BIT(field, i) O.field = ue_prop_offset(f[i]); O.m_##field = (unsigned)(UINT_PTR)ue_prop_extra(f[i])
    BIT(collide_world, 0); BIT(collide_actors, 1); BIT(block_actors, 2); BIT(ignore_encroachers, 3);
    O.physics = ue_prop_offset(f[4]); O.velocity = ue_prop_offset(f[5]); O.acceleration = ue_prop_offset(f[6]); O.location = ue_prop_offset(f[7]);
    BIT(cheat_flying, 8); O.rotation = ue_prop_offset(f[9]);
    O.air_speed = ue_prop_offset(f[10]); O.accel_rate = ue_prop_offset(f[11]); O.inv_manager = ue_prop_offset(f[12]);
    BIT(infinite_ammo, 13);
    O.pool_manager = ue_prop_offset(f[14]); O.pools = ue_prop_offset(f[15]); O.npools = ue_prop_dim(f[15]); O.definition = ue_prop_offset(f[16]);
#undef BIT
    O.ok = 1;
    return 1;
}
#define AT(o, off, T) UE_FIELD(o, off, T)
static int get_bit(void* o, int off, unsigned mask) { return (AT(o, off, unsigned) & mask) != 0; }
static void set_bit(void* o, int off, unsigned mask, int v) { if (v) AT(o, off, unsigned) |= mask; else AT(o, off, unsigned) &= ~mask; }
static int fail_with(const char* fmt, const char* detail) { snprintf(P.error, sizeof(P.error), fmt, detail); return 0; }

// ------------------------------------------------------------------------------------------------ engine calls
static FName state_name(void* pc)
{
    FName none = { -1, 0 };
    unsigned char parms[16] = { 0 };
    void* f = ue_find_func(ue_class(pc), "GetStateName");
    if (!f || ue_params_size(f) > (int)sizeof(parms)) return none;
    ue_call(pc, f, parms);
    return *(FName*)ue_return_value(f, parms);
}
static int in_state(void* pc, int index) { FName n = state_name(pc); return n.index == index && n.number == 0; }
static void goto_state(void* pc, FName state)
{
    unsigned char parms[32] = { 0 };
    void* f = ue_find_func(ue_class(pc), "GotoState");
    FName* slot = f && ue_params_size(f) <= (int)sizeof(parms) ? (FName*)ue_param_at(f, parms, 0) : NULL;
    if (!slot) return;
    *slot = state;
    ue_call(pc, f, parms);
}
static void set_collision(void* pawn, int actors, int block, int ignore)
{
    unsigned char parms[16] = { 0 };
    void* f = ue_find_func(ue_class(pawn), "SetCollision");
    if (!f || ue_params_size(f) > (int)sizeof(parms)) return;
    ue_set_bool_param(f, parms, "bNewColActors", actors); ue_set_bool_param(f, parms, "bNewBlockActors", block);
    ue_set_bool_param(f, parms, "bNewIgnoreEncroachers", ignore);
    ue_call(pawn, f, parms);
}
// BL2's reflected setter did not change Physics in an earlier capture: the property is written directly if it did not take
static int set_physics(void* pawn, int value)
{
    char v[16];
    if (!strcmp(P.physics_backend, "native")) {
        unsigned char parms[8] = { 0 };
        void* f = ue_find_func(ue_class(pawn), "SetPhysics");
        unsigned char* slot = f && ue_params_size(f) <= (int)sizeof(parms) ? (unsigned char*)ue_param_at(f, parms, 0) : NULL;
        if (slot) { *slot = (unsigned char)value; ue_call(pawn, f, parms); }
    }
    if (AT(pawn, O.physics, unsigned char) != value) { AT(pawn, O.physics, unsigned char) = (unsigned char)value; P.physics_backend = "property"; }
    if (AT(pawn, O.physics, unsigned char) != value) { snprintf(v, sizeof(v), "%d", value); return fail_with("BL2 refused physics property: wanted %s", v); }
    return 1;
}
static float call_float(void* obj, const char* name)
{
    unsigned char parms[16] = { 0 };
    void* f = ue_find_func(ue_class(obj), name);
    if (!f || ue_params_size(f) > (int)sizeof(parms)) return 0;
    ue_call(obj, f, parms);
    return *(float*)ue_return_value(f, parms);
}
static void set_current_value(void* pool, float value)
{
    unsigned char parms[16] = { 0 };
    void* f = ue_find_func(ue_class(pool), "SetCurrentValue");
    float* slot = f && ue_params_size(f) <= (int)sizeof(parms) ? (float*)ue_param_at(f, parms, 0) : NULL;
    if (!slot) return;
    *slot = value;
    ue_call(pool, f, parms);
}

// ------------------------------------------------------------------------------------------------ flight
static int mount(void* pc, void* pawn, int physics, double now)
{
    char name[64];
    FName state = state_name(pc);
    // the snapshot is complete before the first write, so a refusal below still restores everything
    P.saved.physics = physics; P.saved.pc = pc; P.saved.mounted = now;
    P.saved.collide_world = get_bit(pawn, O.collide_world, O.m_collide_world); P.saved.collide_actors = get_bit(pawn, O.collide_actors, O.m_collide_actors);
    P.saved.block_actors = get_bit(pawn, O.block_actors, O.m_block_actors); P.saved.ignore_encroachers = get_bit(pawn, O.ignore_encroachers, O.m_ignore_encroachers);
    if (state.index == O.fly_state) { state.index = ue_find_name("PlayerWalking"); state.number = 0; }
    P.saved.state = state; P.saved.cheat = get_bit(pc, O.cheat_flying, O.m_cheat_flying);
    P.saved.air_speed = AT(pawn, O.air_speed, float); P.saved.accel_rate = AT(pawn, O.accel_rate, float);
    P.flying = 1; P.rearm = 0;
    set_bit(pawn, O.collide_world, O.m_collide_world, 0);
    set_collision(pawn, 0, 0, 1);                                      // the native setter updates the engine's collision registration
    set_bit(pawn, O.collide_actors, O.m_collide_actors, 0); set_bit(pawn, O.block_actors, O.m_block_actors, 0);
    set_bit(pawn, O.ignore_encroachers, O.m_ignore_encroachers, 1);
    set_bit(pc, O.cheat_flying, O.m_cheat_flying, 1);                  // PlayerFlying stops the pawn when no key is held
    FName fly = { O.fly_state, 0 };
    goto_state(pc, fly);
    if (!in_state(pc, O.fly_state)) {
        FName now_state = state_name(pc);
        const char* t = ue_name_text(now_state.index);
        snprintf(name, sizeof(name), "%s", t ? t : "?");
        return fail_with("BL2 refused the PlayerFlying state: controller stayed in %s", name);
    }
    if (AT(pawn, O.physics, unsigned char) != PHYS_FLYING) return set_physics(pawn, PHYS_FLYING);   // BeginState normally did this already
    logf_("bl2/live: player: flying");
    return 1;
}
static int land(void)
{
    if (!P.flying) return 1;
    void *pc = P.saved.pc, *pawn = P.pawn;
    set_bit(pc, O.cheat_flying, O.m_cheat_flying, P.saved.cheat);
    if (in_state(pc, O.fly_state)) goto_state(pc, P.saved.state);    // dead or in a vehicle meanwhile: the game already moved it on
    AT(pawn, O.air_speed, float) = P.saved.air_speed; AT(pawn, O.accel_rate, float) = P.saved.accel_rate;
    set_collision(pawn, P.saved.collide_actors, P.saved.block_actors, P.saved.ignore_encroachers);
    set_bit(pawn, O.collide_world, O.m_collide_world, P.saved.collide_world); set_bit(pawn, O.collide_actors, O.m_collide_actors, P.saved.collide_actors);
    set_bit(pawn, O.block_actors, O.m_block_actors, P.saved.block_actors); set_bit(pawn, O.ignore_encroachers, O.m_ignore_encroachers, P.saved.ignore_encroachers);
    int ok = set_physics(pawn, P.saved.physics == PHYS_WALKING || P.saved.physics == PHYS_FLYING ? PHYS_FALLING : P.saved.physics);
    memset(&AT(pawn, O.velocity, float), 0, 12); memset(&AT(pawn, O.acceleration, float), 0, 12);
    P.flying = 0; P.has_hold = 0; P.rearm = 0;
    logf_("bl2/live: player: landed");
    return ok;
}
typedef struct { int space, ctrl, shift, w, s, a, d, c; } Keys;
static int fly(void* pc, void* pawn, const Keys* k)
{
    if (!in_state(pc, O.fly_state)) {
        const char* t = ue_name_text(state_name(pc).index);
        return fail_with("BL2 left the PlayerFlying state for %s", t ? t : "?");
    }
    if (get_bit(pawn, O.collide_world, O.m_collide_world) || get_bit(pawn, O.collide_actors, O.m_collide_actors) || get_bit(pawn, O.block_actors, O.m_block_actors))
        return fail_with("%s", "BL2 flight collision was re-enabled");
    if (AT(pawn, O.physics, unsigned char) != PHYS_FLYING && !set_physics(pawn, PHYS_FLYING)) return 0;
    int forward = k->w - k->s, side = k->d - k->a, up = k->space - k->c;
    // W/S follow the view, pitch included: look where you want to go
    const int* view = &AT(pc, O.rotation, int);
    double yaw = view[1] * 6.283185307179586 / 65536;
    int pitch_units = view[0] & 0xffff;
    double pitch = (pitch_units > 32767 ? pitch_units - 65536 : pitch_units) * 6.283185307179586 / 65536;
    double look[3] = { cos(pitch) * cos(yaw), cos(pitch) * sin(yaw), sin(pitch) }, right[3] = { -sin(yaw), cos(yaw), 0 }, aim[3];
    for (int i = 0; i < 3; ++i) aim[i] = look[i] * forward + right[i] * side;
    aim[2] += up * FLY_LIFT;
    double length = sqrt(aim[0] * aim[0] + aim[1] * aim[1] + aim[2] * aim[2]);
    double speed = FLY_SPEED * (k->shift ? FLY_BOOST : 1);
    float* velocity = &AT(pawn, O.velocity, float), *acceleration = &AT(pawn, O.acceleration, float);
    AT(pawn, O.air_speed, float) = (float)speed;                      // flying physics clamps to AirSpeed
    AT(pawn, O.accel_rate, float) = (float)(speed * FLY_ACCEL);
    for (int i = 0; i < 3; ++i) {
        velocity[i] = length > 1e-6 ? (float)(aim[i] / length * speed) : 0.f;
        acceleration[i] = (float)(velocity[i] * FLY_ACCEL);
    }
    if (length > 1e-6) ++P.moves;
    static double logged;
    double now = live_now();
    if (now - logged >= 1) {                                         // where the flight is, once a second
        const float* at = &AT(pawn, O.location, float);
        logf_("bl2/live: player: flying at (%.0f, %.0f, %.0f), velocity (%.0f, %.0f, %.0f), physics %d", at[0], at[1], at[2], velocity[0], velocity[1], velocity[2],
              AT(pawn, O.physics, unsigned char));
        logged = now;
    }
    return 1;
}

// ------------------------------------------------------------------------------------------------ the module
// restore: flight landed and the inventory manager's own infinite-ammo flag back, even if landing fails on a destroyed pawn
static void restore(void)
{
    __try { land(); } __except (EXCEPTION_EXECUTE_HANDLER) { P.flying = 0; }
    if (P.inv) __try { set_bit(P.inv, O.infinite_ammo, O.m_infinite_ammo, P.infinite); } __except (EXCEPTION_EXECUTE_HANDLER) { }
    if (P.pawn) logf_("bl2/live: player: Pro Max controls off (%u flight moves)", P.moves);
    P.pawn = P.inv = NULL; P.has_hold = 0; P.rearm = 1; P.ctrl_down = 0; P.moves = 0;
}
static int promax_pending(void)
{
    ParCtl* c = g_ctl;
    return c && c->magic == PARCTL_MAGIC && c->enabled != 0 && c->effects_mode == 1 && c->effects_promax == 1;
}
// Test aid (PXPAR_BL2_LIVE_TEST_KEYS=<file>): the held keys come from that file ("space w shift", re-read every 50 ms) instead of the
// keyboard (words: space ctrl shift w s a d c), and the game counts as focused, so the flight path runs without real keystrokes or BL2 in front.
static int test_keys(Keys* k)
{
    static char path[MAX_PATH]; static int checked; static double read_at; static Keys cached;
    if (!checked++) GetEnvironmentVariableA("PXPAR_BL2_LIVE_TEST_KEYS", path, sizeof(path));
    if (!path[0]) return 0;
    double now = live_now();
    if (now >= read_at) {
        char text[128] = { 0 };
        HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
        DWORD got = 0;
        if (f != INVALID_HANDLE_VALUE) { ReadFile(f, text, sizeof(text) - 1, &got, NULL); CloseHandle(f); }
        Keys t = { 0 };
        for (char* word = strtok(_strlwr(text), " ,\t\r\n"); word; word = strtok(NULL, " ,\t\r\n")) {
            t.space |= !strcmp(word, "space"); t.ctrl |= !strcmp(word, "ctrl"); t.shift |= !strcmp(word, "shift");
            t.w |= !strcmp(word, "w"); t.s |= !strcmp(word, "s"); t.a |= !strcmp(word, "a"); t.d |= !strcmp(word, "d"); t.c |= !strcmp(word, "c");
        }
        cached = t; read_at = now + .05;
    }
    *k = cached;
    return 1;
}
static Keys read_keys(int* focused)
{
    Keys k;
    if (test_keys(&k)) { *focused = 1; return k; }
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    *focused = pid == GetCurrentProcessId();
    Keys real = {par_shortcut_down(PK_RISE),par_shortcut_down(PK_CANCEL),par_shortcut_down(PK_BOOST),par_shortcut_down(PK_FORWARD),
                 par_shortcut_down(PK_BACK),par_shortcut_down(PK_LEFT),par_shortcut_down(PK_RIGHT),par_shortcut_down(PK_DESCEND)};
    return real;
}
static int update_player(void* pc, double now, int focused, const Keys* keys)
{
    char lp[256];
    void* pawn = live_pawn(pc);
    if (!promax_pending() || !pawn) { restore(); P.error[0] = 0; return 1; }
    if (P.error[0]) return 1;                                          // unsupported movement is retried only after leaving Pro Max
    if (P.pawn != pawn) {
        g_stage = "inventory";
        restore();
        void* inv = AT(pawn, O.inv_manager, void*);
        if (!inv || !ue_is_a(inv, "WillowInventoryManager")) return fail_with("%s", "no inventory manager");
        P.pawn = pawn; P.inv = inv; P.infinite = get_bit(inv, O.infinite_ammo, O.m_infinite_ammo);   // read before writing
        set_bit(inv, O.infinite_ammo, O.m_infinite_ammo, 1);
        P.refill_at = 0;
        logf_("bl2/live: player: Pro Max controls on (unlimited ammo; hold Space to fly)");
    }
    if (now >= P.refill_at) {
        g_stage = "ammo refill";
        // ResourcePoolManager.ResourcePools is a fixed array of pool pointers (16 in BL2), not a TArray
        void* manager = AT(pc, O.pool_manager, void*);
        void** pools = manager ? &AT(manager, O.pools, void*) : NULL;
        for (int i = 0; pools && i < O.npools; ++i) {
            void* pool = pools[i];
            void* definition = pool ? AT(pool, O.definition, void*) : NULL;
            if (!definition) continue;
            live_lpath(definition, lp, sizeof(lp));
            if (strstr(lp, "ammo") || strstr(lp, "grenade")) set_current_value(pool, call_float(pool, "GetMaxValue"));
        }
        P.refill_at = now + .25;
    }
    g_stage = "flight";
    if(!par_shortcut_enabled(PK_RISE) && !getenv("PXPAR_BL2_LIVE_TEST_KEYS")) {
        P.has_hold=0;return P.flying?land():1;
    }
    int cancel = keys->ctrl && !P.ctrl_down;
    P.ctrl_down = keys->ctrl;
    if (!focused) {
        static const Keys none;
        P.has_hold = 0; P.rearm = !keys->space;
        return P.flying ? fly(pc, pawn, &none) : 1;                   // hover: no keys while unfocused or paused
    }
    if (!keys->space) { P.rearm = 1; P.has_hold = 0; }
    if (P.flying) {
        if (cancel && now - P.saved.mounted >= 2) return land();
    } else if (keys->space && P.rearm) {
        if (!P.has_hold) { P.hold = now; P.has_hold = 1; }
        if (now - P.hold >= 1) {
            int physics = AT(pawn, O.physics, unsigned char);
            if (physics != PHYS_WALKING && physics != PHYS_FALLING) { P.has_hold = 0; return 1; }   // not ladders, vehicles or scripted movement
            if (!mount(pc, pawn, physics, now)) return 0;
        }
    }
    return P.flying ? fly(pc, pawn, keys) : 1;
}
// WillowPlayerController.PlayerTick, after the original (after PlayerMove): the local player only
static void player_tick(void* obj, void* func, void* parms, void* result, void* ctx)
{
    if (!P.open || obj != live_player_controller()) return;
    int focused;
    Keys keys = read_keys(&focused);
    int ok;
    EXCEPTION_RECORD rec;
    g_stage = "start";
    __try { ok = update_player(obj, live_now(), focused && !live_paused(obj), &keys); }
    __except (rec = *(GetExceptionInformation())->ExceptionRecord, EXCEPTION_EXECUTE_HANDLER) {
        ok = 0;
        snprintf(P.error, sizeof(P.error), "fault in the player update (%s; code %08lx at %p, reading %p)", g_stage, rec.ExceptionCode, rec.ExceptionAddress,
                 rec.NumberParameters > 1 ? (void*)rec.ExceptionInformation[1] : NULL);
    }
    if (!ok) {
        restore();
        logf_("bl2/live: player: %s; Pro Max controls off until Pro Max is switched off and on", P.error);
    }
}

void player_open(void)
{
    if (!resolve()) return;
    if (!P.hooked) {                                                   // one registration per process; P.open gates it
        if (!ue_add_hook(O.tick_fn, UE_PROCESS_EVENT | UE_CALL_FUNCTION, NULL, player_tick, NULL, "live.PlayerTick")) return;
        P.hooked = 1;
    }
    P.open = 1; P.error[0] = 0;
}
void player_restore(void) { if (O.ok > 0) restore(); }
void player_close(void) { P.open = 0; player_restore(); }
