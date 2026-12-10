// par_bl2_scene.c - the panel's disposable BL2 test scenes without the mod SDK, step 6 of docs/BL2_NATIVE_EFFECTS.md: the native port of
// Scene, ManualScene and DemoTake (the former tools/bl2_stress_scene.py).  BL2_StressScene.ps1 sets UNHOBBLEX_BL2_SCENE to a flat run file (key=value
// lines) and, for a replay, converts the take to a flat sample file; this writes report.json, frames.csv, effects.json and the takes as the
// Python scene did, so the runner, the panel and tools/make_comparison_video.py read them unchanged.  Game thread only (the bridge's viewport
// tick and our hooks).  Mode 3 itself is the native bridge's (par_bl2_live.c): a scene asks for it through the control block like the panel.
//
//   automatic  Bloodshot Stronghold (Dam_P): the map's own combatants removed, capped bandit/GUN-loader waves from authored spawn points,
//              six weapon phases with real gunfire and grenade projectiles, the player invulnerable and held at the test position; frame
//              times per phase, PhysX workload counters, an optional mode schedule.
//   manual     an equipped character in any map (Chulainn and three elemental SMGs in the quick slots, launchers and grenades in the
//              backpack), ammo refilled every second; optionally a replay of a demo take (or, in a local build, the recorder: par_bl2_record.inc).
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <time.h>
#include "par_ctl.h"
#include "par_bl2_ue3.h"
#include "par_bl2_live.h"

extern void logf_(const char* fmt, ...);

#define PI 3.14159265358979323846
enum { RF_KEEP = 0x4000, ST_ACTIVE = 2, FRAME_CAP = PARCTL_FRAMES, MAX_SEGMENTS = 16, MAX_ENEMIES = 32, MAX_HISTORY = 4096 };

typedef struct { const char *name, *balance, *maker, *element, *grenade, *grenade_maker; } Phase;
static const Phase PHASES[6] = {
    { "slag", "GD_Weap_SMG.A_Weapons.SMG_Maliwan_4_VeryRare", "Maliwan", "Slag", "Quasar", "Hyperion" },
    { "corrosive", "GD_Weap_SMG.A_Weapons_Unique.SMG_Maliwan_3_BadTouch", "Maliwan", NULL, "Pandemic", "Vladof" },
    { "fire", "GD_Weap_SMG.A_Weapons_Legendary.SMG_Maliwan_5_HellFire", "Maliwan", NULL, "FireBee", "Vladof" },
    { "shock", "GD_Weap_SMG.A_Weapons.SMG_Maliwan_4_VeryRare", "Maliwan", "Shock", "StormFront", "Vladof" },
    { "flakker", "GD_Weap_Shotgun.A_Weapons_Legendary.SG_Torgue_5_Flakker", "Torgue", NULL, "Quasar", "Hyperion" },
    { "rockets", "GD_Weap_Launchers.A_Weapons_Legendary.RL_Torgue_5_Nukem", "Torgue", NULL, "BonusPackage", "Torgue" },
};
static const char CHULAINN[] = "GD_Weap_SMG.A_Weapons_Unique.SMG_Maliwan_3_Chulainn";
// A replayed take (the Fridge benchmark) carries a Torgue Spitter in quick slot 2 in place of Bad Touch: a Torgue assault rifle (explosive rounds)
// with the Vladof-style minigun barrel. The game has no balance for it, so the Torgue very-rare balance is used and its barrel replaced.
// (There is no explosive element part for assault rifles in BL2's data; Torgue's explosive rounds come from the Torgue barrel family.)
static const char SPITTER_BALANCE[] = "GD_Weap_AssaultRifle.A_Weapons.AR_Torgue_4_VeryRare";
static const char SPITTER_BARREL[] = "GD_Weap_AssaultRifle.Barrel.AR_Barrel_Torgue_Vladof";
static const char* g_barrel_override;                              // set for the next make_inventory call: a part path replacing the pinned barrel
static const char INSTRUCTIONS[] = "Slot 1: Chulainn unique SMG, matching the normal-save purple-liquid weapon. Slots 2\xe2\x80\x93" "4: corrosive/fire/shock SMGs. "
    "Slag launcher/Flakker/Nukem in inventory. Quasar equipped for singularity pull and explosion tests; Pandemic and the other grenades are in the "
    "backpack. Ammo/grenades refill every second; god mode protects self-tests.";

// ------------------------------------------------------------------------------------------------ state
typedef struct { float ms; unsigned t_ms; unsigned char enabled, phase; signed char segment; } Row;
typedef struct { char mode[12]; double seconds, started_at; int started; unsigned frame_start; } Segment;
typedef struct { double t; float x, y, z; int pitch, yaw; unsigned char trigger, mouse; } Sample;
typedef struct { double t; int weapon; } Event;                              // weapon 0: a grenade throw; else the quick slot
typedef struct { double elapsed; int phase; float multiplier, smoothed; unsigned caps, sprites, goo; } Decision;

static struct {
    int wanted, started, failed_start;
    double boot;
    // run file
    char out[MAX_PATH * 2], mode[16], map[64], record[MAX_PATH * 2], replay[MAX_PATH * 2], schedule_text[256];
    int threads, phase_seconds, manual, settled, single_weapon, slag_sustained;
    double replay_settle;
    Segment segments[MAX_SEGMENTS]; int nsegments, segment;
    // the run
    int ready_set, start_set, finished, finishing, effects_used, enhanced_restored, have_mapping, mixed, expected_enabled, expected_threads;
    double ready, start, last_tick, last_write, last_refill, last_throw, last_wave, finish_at, last_manual_refill;
    void *pc, *pawn, *den, *player_point, *points[2], *factories[2];
    void* weapons[8]; void* grenades[8]; int nweapons, ngrenades;
    char weapon_paths[8][160], grenade_paths[8][160], grenade_types[6][24]; int ntypes;
    int phase, measuring;
    unsigned shots, throws, kills, spawned, blocked_spawns, peak_particles;
    unsigned phase_shots[6], phase_grenades[6], phase_frames[6];
    void* enemies[MAX_ENEMIES]; int nenemies;
    float anchor[3];
    unsigned last_frame;
    Row* rows; int nrows, caprows;
    Decision* history; int nhistory;
    unsigned max_sprites, max_goo;
    int optimized_goo;
    char status[24], phase_name[16], failures[8][256]; int nfailures;
    char last_projectile[160], pause_text[256];
    char factory_paths[2][192], pools_json[1024];
    float location_view[3]; int rotation_view[3]; float health; int god;
    char active_weapon[160], equipped_grenade[160], camera[160], view_target[160];
    unsigned physics[8], particles, peak_physics, observations; float physics_wall_ms; int have_physics;
    char enhanced_unavailable[256];
    int weapon_slots; char quick_slots[4][160]; int quick_slot_numbers[4];
} S;

static struct {                                                              // DemoTake
    int on, replaying, hooked;
    const char* state;
    int key_down, trigger, trigger_out, takes, index, next_event, channel, start_slot, weapon_slot, have_start_frame, have_end_frame;
    double t, last, last_refill, until, start, settle;
    Sample* samples; int nsamples, capsamples;
    Event* events; int nevents, capevents;
    // the take being replayed
    char take_map[64]; double take_duration; int take_start_slot;
    Sample* take; int ntake; Event* take_events; int ntake_events;
    unsigned started_frame, end_frame;
    double started_wall;
    Row* frames; int nframes, capframes;
    char error[256];
    // the last saved take, for the panel and the runner
    int last_take, last_samples, last_grenades, last_switches, last_trigger_hooked, have_last; double last_seconds, last_firing; char last_error[64];
} D;

static char g_err[256];                                                      // the first error of a game call this tick
static int set_err(const char* fmt, ...)
{
    if (!g_err[0]) { va_list v; va_start(v, fmt); vsnprintf(g_err, sizeof(g_err), fmt, v); va_end(v); }
    return 0;
}
static double now_s(void) { return live_now(); }
static int env_is(const char* name, const char* value) { char e[16]; return GetEnvironmentVariableA(name, e, sizeof(e)) && !strcmp(e, value); }
static const char* opath(void* obj, char* buf, int cap) { buf[0] = 0; if (obj) ue_path(obj, buf, cap); return buf; }
static void lower(char* s) { for (; *s; ++s) *s = (char)tolower((unsigned char)*s); }

// ------------------------------------------------------------------------------------------------ properties by name
// A property of obj's class (cached per class and name literal): its slot, and its property for bool masks and array kinds.
typedef struct { void* cls; const char* name; void* prop; } PropCache;
static PropCache g_props[256]; static int g_nprops;
static void* find_prop(void* obj, const char* name)
{
    void* cls = ue_class(obj);
    for (int i = 0; i < g_nprops; ++i) if (g_props[i].cls == cls && g_props[i].name == name) return g_props[i].prop;
    void* p = ue_find_prop(cls, name);
    if (p && g_nprops < (int)(sizeof(g_props) / sizeof(g_props[0]))) { g_props[g_nprops].cls = cls; g_props[g_nprops].name = name; g_props[g_nprops++].prop = p; }
    return p;
}
static void* slot(void* obj, const char* name)
{
    char cn[96];
    if (!obj) { set_err("no object for %s", name); return NULL; }
    void* p = find_prop(obj, name);
    if (!p) { set_err("BL2 has no %s.%s", ue_name(ue_class(obj), cn, sizeof(cn)), name); return NULL; }
    return (unsigned char*)obj + ue_prop_offset(p);
}
static void* get_obj(void* obj, const char* name) { void** s = (void**)slot(obj, name); return s ? *s : NULL; }
static float get_float(void* obj, const char* name) { float* s = (float*)slot(obj, name); return s ? *s : 0; }
static int get_bool(void* obj, const char* name)
{
    unsigned* s = (unsigned*)slot(obj, name);
    return s ? (*s & (unsigned)(UINT_PTR)ue_prop_extra(find_prop(obj, name))) != 0 : 0;
}
static void set_bool(void* obj, const char* name, int v)
{
    unsigned* s = (unsigned*)slot(obj, name);
    unsigned m = s ? (unsigned)(UINT_PTR)ue_prop_extra(find_prop(obj, name)) : 0;
    if (s) *s = v ? (*s | m) : (*s & ~m);
}
static void set_vec(void* obj, const char* name, const float v[3]) { float* s = (float*)slot(obj, name); if (s) memcpy(s, v, 12); }
static void get_vec(void* obj, const char* name, float v[3]) { float* s = (float*)slot(obj, name); if (s) memcpy(v, s, 12); else memset(v, 0, 12); }
// element i of an object array property: a TArray or a fixed (inline) array
static void* get_elem(void* obj, const char* name, int i)
{
    char cn[64];
    void* s = slot(obj, name);
    if (!s) return NULL;
    void* p = find_prop(obj, name);
    if (!strcmp(ue_name(ue_class(p), cn, sizeof(cn)), "ArrayProperty")) { UeArray* a = (UeArray*)s; return i < a->count ? a->data[i] : NULL; }
    return i < ue_prop_dim(p) ? ((void**)s)[i] : NULL;
}

// ------------------------------------------------------------------------------------------------ calls
// A typed argument list, as the SDK fills a call from Python values: each argument is checked against the parameter's property kind, and
// parameters past the given ones stay zero.  'o' object, 'n' number (int, byte, bool or float parameter), 'p' a struct's bytes, 's' a string.
typedef struct { char k; void* o; double n; const void* p; const wchar_t* s; } Arg;
#define AO(x) ((Arg){ 'o', (x), 0, NULL, NULL })
#define AN(x) ((Arg){ 'n', NULL, (double)(x), NULL, NULL })
#define AP(x) ((Arg){ 'p', NULL, 0, (x), NULL })
#define AS(x) ((Arg){ 's', NULL, 0, NULL, (x) })
enum { PARMS_MAX = 1024 };
static void* g_ret_prop;                                                    // the last call's return property
static int vcall(void* obj, const char* fname, unsigned char* parms, int n, va_list ap)
{
    char cn[96], pn[64];
    g_ret_prop = NULL;
    if (!obj) return set_err("no object to call %s on", fname);
    void* f = ue_find_func(ue_class(obj), fname);
    if (!f) return set_err("BL2 has no %s.%s", ue_name(ue_class(obj), cn, sizeof(cn)), fname);
    if (ue_params_size(f) > PARMS_MAX) return set_err("%s: parameters too large", fname);
    memset(parms, 0, PARMS_MAX);
    void* strings[8]; int nstrings = 0;
    for (int i = 0; i < n; ++i) {
        Arg a = va_arg(ap, Arg);
        void* prop = ue_param_prop(f, i);
        if (!prop) return set_err("%s takes fewer than %d arguments", fname, i + 1);
        unsigned char* at = parms + ue_prop_offset(prop);
        const char* kind = ue_name(ue_class(prop), pn, sizeof(pn));
        int ok = 1;
        if (a.k == 'o') { if ((ok = strstr(kind, "ObjectProperty") || !strcmp(kind, "ClassProperty") || !strcmp(kind, "ComponentProperty"))) *(void**)at = a.o; }
        else if (a.k == 'n') {
            if (!strcmp(kind, "IntProperty")) *(int*)at = (int)a.n;
            else if (!strcmp(kind, "ByteProperty")) *at = (unsigned char)(int)a.n;
            else if (!strcmp(kind, "FloatProperty")) *(float*)at = (float)a.n;
            else if (!strcmp(kind, "BoolProperty")) { unsigned m = (unsigned)(UINT_PTR)ue_prop_extra(prop); *(unsigned*)at = a.n != 0 ? (*(unsigned*)at | m) : (*(unsigned*)at & ~m); }
            else ok = 0;
        }
        else if (a.k == 'p') { if ((ok = !strcmp(kind, "StructProperty"))) memcpy(at, a.p, (size_t)ue_prop_size(prop) * ue_prop_dim(prop)); }
        else if (a.k == 's') {
            if ((ok = !strcmp(kind, "StrProperty"))) {
                int len = (int)wcslen(a.s) + 1;
                wchar_t* data = (wchar_t*)ue_alloc((unsigned)len * 2);
                if (!data) return set_err("%s: no engine allocator for a string argument", fname);
                memcpy(data, a.s, (size_t)len * 2);
                UeArray* fs = (UeArray*)at; fs->data = (void**)data; fs->count = fs->max = len;
                if (nstrings < 8) strings[nstrings++] = at;
            }
        }
        if (!ok) return set_err("%s argument %d is a %s", fname, i + 1, kind);
    }
    ue_call(obj, f, parms);
    for (int i = 0; i < nstrings; ++i) ue_free(((UeArray*)strings[i])->data);    // the caller owns its arguments (the script may have grown them)
    void* ret = ue_param(f, parms, "ReturnValue", &g_ret_prop);
    if (!ret) g_ret_prop = NULL;
    return 1;
}
static unsigned char g_parms[PARMS_MAX];
static unsigned char* ret_slot(void* func_owner, const char* fname) { void* f = ue_find_func(ue_class(func_owner), fname); return f ? (unsigned char*)ue_return_value(f, g_parms) : NULL; }
static int call(void* obj, const char* fname, int n, ...)
{
    va_list ap; va_start(ap, n); int ok = vcall(obj, fname, g_parms, n, ap); va_end(ap);
    return ok;
}
// a call's return value as a number (bool, byte, int or float) or an object
static double call_num(void* obj, const char* fname, int n, ...)
{
    char pn[64];
    va_list ap; va_start(ap, n); int ok = vcall(obj, fname, g_parms, n, ap); va_end(ap);
    if (!ok || !g_ret_prop) return ok ? set_err("%s returns nothing", fname) : 0;
    unsigned char* r = ret_slot(obj, fname);
    const char* kind = ue_name(ue_class(g_ret_prop), pn, sizeof(pn));
    if (!strcmp(kind, "BoolProperty")) return (*(unsigned*)r & (unsigned)(UINT_PTR)ue_prop_extra(g_ret_prop)) != 0;
    if (!strcmp(kind, "ByteProperty")) return *r;
    if (!strcmp(kind, "IntProperty")) return *(int*)r;
    if (!strcmp(kind, "FloatProperty")) return *(float*)r;
    return set_err("%s returns a %s", fname, kind);
}
static void* call_obj(void* obj, const char* fname, int n, ...)
{
    va_list ap; va_start(ap, n); int ok = vcall(obj, fname, g_parms, n, ap); va_end(ap);
    if (!ok || !g_ret_prop) { if (ok) set_err("%s returns nothing", fname); return NULL; }
    return *(void**)ret_slot(obj, fname);
}
// a returned FString as UTF-8 (the engine's buffer handed back)
static const char* call_str(void* obj, const char* fname, char* out, int cap, int n, ...)
{
    va_list ap; va_start(ap, n); int ok = vcall(obj, fname, g_parms, n, ap); va_end(ap);
    out[0] = 0;
    if (!ok || !g_ret_prop) return out;
    UeArray* s = (UeArray*)ret_slot(obj, fname);
    if (s->data && s->count > 0) WideCharToMultiByte(CP_UTF8, 0, (wchar_t*)s->data, -1, out, cap, NULL, NULL);
    ue_free(s->data);
    return out;
}
static const char* map_name(void* pc, char* out, int cap)
{
    void* world = get_obj(pc, "WorldInfo");
    call_str(world, "GetMapName", out, cap, 1, AN(1));
    return out;
}

// ------------------------------------------------------------------------------------------------ files and JSON
static FILE* wopen(const char* path, const wchar_t* mode)
{
    wchar_t w[MAX_PATH * 2];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, w, MAX_PATH * 2)) return NULL;
    return _wfopen(w, mode);
}
static int wmove(const char* from, const char* to)
{
    wchar_t a[MAX_PATH * 2], b[MAX_PATH * 2];
    MultiByteToWideChar(CP_UTF8, 0, from, -1, a, MAX_PATH * 2); MultiByteToWideChar(CP_UTF8, 0, to, -1, b, MAX_PATH * 2);
    return MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING) != 0;
}
static void out_path(char* buf, int cap, const char* name) { snprintf(buf, cap, "%s\\%s", S.out, name); }

typedef struct { char* b; size_t n, cap; int depth; unsigned char first[24], array[24]; } Js;
static void js_raw(Js* j, const char* s)
{
    size_t l = strlen(s);
    if (j->n + l + 1 > j->cap) { size_t c = (j->cap + l + 1) * 2; char* nb = (char*)realloc(j->b, c); if (!nb) return; j->b = nb; j->cap = c; }
    memcpy(j->b + j->n, s, l + 1); j->n += l;
}
static void js_val(Js* j) { if (j->depth && j->array[j->depth]) { if (!j->first[j->depth]) js_raw(j, ","); j->first[j->depth] = 0; } }
static void js_open(Js* j, int array) { js_val(j); js_raw(j, array ? "[" : "{"); ++j->depth; j->first[j->depth] = 1; j->array[j->depth] = (unsigned char)array; }
static void js_close(Js* j) { js_raw(j, j->array[j->depth] ? "]" : "}"); --j->depth; }
static void js_key(Js* j, const char* k)
{
    if (!j->first[j->depth]) js_raw(j, ",");
    j->first[j->depth] = 0;
    js_raw(j, "\""); js_raw(j, k); js_raw(j, "\":");
}
static void js_str(Js* j, const char* s)
{
    char e[8];
    js_val(j);
    if (!s) { js_raw(j, "null"); return; }
    js_raw(j, "\"");
    for (; *s; ++s) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { e[0] = '\\'; e[1] = (char)c; e[2] = 0; js_raw(j, e); }
        else if (c < 0x20) { snprintf(e, sizeof(e), "\\u%04x", c); js_raw(j, e); }
        else { e[0] = (char)c; e[1] = 0; js_raw(j, e); }
    }
    js_raw(j, "\"");
}
static void js_num(Js* j, double v)
{
    char t[40];
    js_val(j);
    if (!isfinite(v)) { js_raw(j, "null"); return; }
    if (v == floor(v) && fabs(v) < 1e15) snprintf(t, sizeof(t), "%.0f", v); else snprintf(t, sizeof(t), "%.17g", v);
    js_raw(j, t);
}
static void js_round(Js* j, double v, int decimals)                         // Python's round(v, decimals) as json.dumps prints it
{
    char t[48];
    js_val(j);
    snprintf(t, sizeof(t), "%.*f", decimals, v);
    char* dot = strchr(t, '.');
    if (dot) { char* e = t + strlen(t) - 1; while (e > dot + 1 && *e == '0') *e-- = 0; }
    js_raw(j, t);
}
static void js_bool(Js* j, int v) { js_val(j); js_raw(j, v ? "true" : "false"); }
static void kv_str(Js* j, const char* k, const char* v) { js_key(j, k); js_str(j, v); }
static void kv_num(Js* j, const char* k, double v) { js_key(j, k); js_num(j, v); }
static void kv_bool(Js* j, const char* k, int v) { js_key(j, k); js_bool(j, v); }
static int js_write(Js* j, const char* name)                                // atomically: a temporary moved over the target
{
    char tmp[MAX_PATH * 2], dst[MAX_PATH * 2];
    out_path(tmp, sizeof(tmp), "status.tmp"); out_path(dst, sizeof(dst), name);
    FILE* f = wopen(tmp, L"wb");
    if (!f) return 0;
    fwrite(j->b, 1, j->n, f); fclose(f);
    return wmove(tmp, dst);                    // a reader can briefly deny replacement: the last complete file stays, the next save publishes
}

// frame statistics (frame_stats)
typedef struct { int frames; double avg_fps, low1_fps, p99_ms, max_ms, recorded_s; } Stats;
static int cmp_float(const void* a, const void* b) { float x = *(const float*)a, y = *(const float*)b; return x < y ? -1 : x > y; }
static Stats stats(const Row* rows, int n, int phase, int segment)
{
    Stats s = { 0 };
    float* v = (float*)malloc(sizeof(float) * (n + 1));
    if (!v) return s;
    double sum = 0;
    for (int i = 0; i < n; ++i)
        if ((phase < 0 || rows[i].phase == phase) && (segment < 0 || rows[i].segment == segment)) { v[s.frames++] = rows[i].ms; sum += rows[i].ms; }
    if (s.frames) {
        qsort(v, s.frames, sizeof(float), cmp_float);
        int worst = s.frames / 100 > 1 ? s.frames / 100 : 1;
        double wsum = 0; for (int i = s.frames - worst; i < s.frames; ++i) wsum += v[i];
        int p = (int)(s.frames * .99); if (p > s.frames - 1) p = s.frames - 1;
        s.avg_fps = 1000 / (sum / s.frames); s.low1_fps = 1000 / (wsum / worst); s.p99_ms = v[p]; s.max_ms = v[s.frames - 1]; s.recorded_s = sum / 1000;
    }
    free(v);
    return s;
}
static void js_stats(Js* j, const char* key, Stats s)
{
    js_key(j, key); js_open(j, 0);
    if (s.frames) {
        kv_num(j, "frames", s.frames); kv_num(j, "avg_fps", s.avg_fps); kv_num(j, "low1_fps", s.low1_fps);
        kv_num(j, "p99_ms", s.p99_ms); kv_num(j, "max_ms", s.max_ms); kv_num(j, "recorded_frame_s", s.recorded_s);
    }
    js_close(j);
}
static void add_failure(const char* fmt, ...)
{
    if (S.nfailures >= 8) return;
    va_list v; va_start(v, fmt); vsnprintf(S.failures[S.nfailures++], sizeof(S.failures[0]), fmt, v); va_end(v);
}
static void write_error(const char* text)
{
    char p[MAX_PATH * 2]; out_path(p, sizeof(p), "error.txt");
    FILE* f = wopen(p, L"wb");
    if (f) { fputs(text, f); fputc('\n', f); fclose(f); }
}
static void add_row(Row** v, int* n, int* cap, Row r)
{
    if (*n >= *cap) { int c = *cap ? *cap * 2 : 4096; Row* nv = (Row*)realloc(*v, sizeof(Row) * c); if (!nv) return; *v = nv; *cap = c; }
    (*v)[(*n)++] = r;
}

// ------------------------------------------------------------------------------------------------ the report
static void js_effects(Js* j)
{
    ParCtl* c = g_ctl;
    LiveBudget b; live_budget(&b);
    LiveSparkStats sp; sparks_stats(&sp);
    js_key(j, "enhanced_effects"); js_open(j, 0);
    kv_num(j, "status", c->effects_status); kv_bool(j, "active", b.active);
    kv_num(j, "multiplier", b.multiplier); kv_num(j, "smoothed_ms", b.smoothed_ms);
    kv_num(j, "capabilities", c->effects_caps); kv_num(j, "active_capabilities", c->effects_active_caps);
    kv_num(j, "modified_spawn_modules", c->effects_sprite_modules); kv_num(j, "goo_lods", c->effects_goo_lods);
    js_key(j, "performance"); js_open(j, 0);
    kv_num(j, "controller_ms", c->effects_controller_ms); kv_num(j, "apply_ms", b.apply_ms); kv_num(j, "discover_ms", b.discover_ms);
    kv_num(j, "batch_emitters", c->effects_batch_emitters); kv_num(j, "parameter_writes", c->effects_parameter_writes);
    js_close(j);
    js_key(j, "sparks"); js_open(j, 0);
    kv_num(j, "matched_emitters", sp.spark_modules); kv_num(j, "requested_multiplier", sp.spark_multiplier);
    kv_num(j, "ember_modules", sp.ember_modules); kv_num(j, "ember_multiplier", sp.ember_multiplier);
    js_key(j, "overlay"); js_open(j, 0);
    kv_str(j, "state", sp.state); kv_num(j, "ground_hits", sp.ground_hits); kv_num(j, "spawned", sp.spawned);
    kv_num(j, "elemental_fallback_spawned", sp.fallback_hits); kv_num(j, "errors", sp.errors);
    { LiveGooHits g; sparks_goo_hits(&g);
      js_key(j, "goo_hits"); js_open(j, 0);
      kv_bool(j, "on", g.on); kv_num(j, "surface_impacts", g.hits); kv_num(j, "corrosive", g.corrosive_hits); kv_num(j, "game_goo", g.goo_present);
      kv_num(j, "added", g.goo_added); kv_num(j, "blobs", g.blobs); kv_num(j, "limited", g.limited); kv_str(j, "last_damage_type", g.last_damage);
      js_close(j); }
    js_key(j, "spawned_effects"); js_open(j, 1);                        // [effect, spawns, attached to an actor, carries goo]
    { const char* lp; unsigned n, attached; int goo; for (int i = 0; sparks_seen(i, &lp, &n, &attached, &goo); ++i) { js_open(j, 1); js_str(j, lp); js_num(j, n); js_num(j, attached); js_num(j, goo); js_close(j); } }
    js_close(j);
    js_close(j); js_close(j);
    js_close(j);
}
static void js_liquids(Js* j)
{
    static const char* const states[] = { "unavailable", "queued", "attached", "failed" };
    unsigned n[6];
    js_key(j, "enhanced_liquids"); js_open(j, 0);
    kv_num(j, "linked_modules", liquid_links());
    js_key(j, "settled_liquid"); js_open(j, 0);
    kv_bool(j, "enabled", env_is("PXPAR_BL2_SETTLED", "1"));
    if (liquid_counts(n)) {
        kv_str(j, "state", n[0] < 4 ? states[n[0]] : "unknown"); kv_num(j, "native_particles", n[1]); kv_num(j, "visible_particles", n[2]);
        kv_num(j, "resting_particles", n[3]); kv_num(j, "retired_total", n[4]); kv_num(j, "sync_steps", n[5]);
        const char* names[64]; unsigned long long us[64]; int nt = liquid_timing(names, us, 64);
        if (nt) { js_key(j, "timing_us"); js_open(j, 0); for (int i = 0; i < nt; ++i) kv_num(j, names[i], (double)us[i]); js_close(j); }
    } else if (env_is("PXPAR_BL2_SETTLED", "1")) kv_str(j, "state", "waiting_for_goo");
    js_close(j); js_close(j);
}
static void js_physics(Js* j)
{
    static const char* const names[8] = { "parallel", "small", "busy", "off", "sph_fluids", "particle_fluids", "other_fluids", "hardware_fluids" };
    if (!S.have_physics) return;
    js_key(j, "physics"); js_open(j, 0);
    for (int i = 0; i < 8; ++i) kv_num(j, names[i], S.physics[i]);
    kv_num(j, "particles", S.particles); kv_num(j, "process_peak_particles", S.peak_physics); kv_num(j, "particle_observations", S.observations);
    kv_num(j, "physics_wall_ms", S.physics_wall_ms);
    js_close(j);
}
static void js_demo(Js* j)
{
    if (!D.on) return;
    js_key(j, "demo"); js_open(j, 0);
    kv_str(j, "state", D.state); kv_num(j, "takes", D.takes);
    if (D.have_last) {
        js_key(j, "last"); js_open(j, 0);
        if (D.last_error[0]) kv_str(j, "error", D.last_error);
        else {
            kv_num(j, "take", D.last_take); kv_num(j, "seconds", D.last_seconds); kv_num(j, "samples", D.last_samples);
            js_key(j, "firing_seconds"); js_round(j, D.last_firing, 1);
            kv_num(j, "grenades", D.last_grenades); kv_num(j, "weapon_switches", D.last_switches); kv_bool(j, "trigger_hooked", D.last_trigger_hooked);
            kv_str(j, "path", S.record);
        }
        js_close(j);
    }
    if (D.replaying) { kv_num(j, "take_seconds", D.take_duration); kv_num(j, "settle_seconds", D.settle); }
    if (D.have_start_frame) { kv_num(j, "started_wall", D.started_wall); kv_num(j, "started_frame_t_ms", D.started_frame); }
    if (!strcmp(D.state, "done") && D.replaying) { kv_num(j, "frames", D.nframes); if (D.have_end_frame) kv_num(j, "ended_frame_t_ms", D.end_frame); }
    if (D.error[0]) kv_str(j, "error", D.error);
    js_close(j);
}
static void save(void)
{
    Js j = { 0 };
    char p[192];
    int manual = S.manual;
    js_open(&j, 0);
    kv_num(&j, "schema", 1);
    kv_str(&j, "kind", D.replaying ? "bl2-replay" : manual ? "bl2-manual" : "bl2-stress");
    kv_str(&j, "status", S.status); kv_str(&j, "map", S.map); kv_str(&j, "mode", S.mode); kv_num(&j, "threads", S.threads);
    kv_str(&j, "runtime", "native"); kv_num(&j, "pid", GetCurrentProcessId()); kv_num(&j, "phase_seconds", S.phase_seconds);
    js_key(&j, "failures"); js_open(&j, 1); for (int i = 0; i < S.nfailures; ++i) js_str(&j, S.failures[i]); js_close(&j);
    kv_bool(&j, "deterministic", 0);
    kv_num(&j, "shots", S.shots); kv_num(&j, "grenades", S.throws); kv_num(&j, "kills", S.kills); kv_num(&j, "spawned", S.spawned);
    kv_num(&j, "peak_particles", S.peak_particles);
    if (!manual) {
        kv_str(&j, "peak_particles_scope", "largest collision stage in this process (includes warmup)");
        kv_str(&j, "notes", "Fixed loadout, spawn locations, camera and action schedule. AI, engine RNG and frame-driven physics can vary; use repeated runs.");
        if (S.phase_name[0]) kv_str(&j, "phase", S.phase_name);
        js_key(&j, "phases"); js_open(&j, 1);
        for (int i = 0; i < S.nweapons && i < 6; ++i) {
            js_open(&j, 0);
            kv_str(&j, "name", PHASES[i].name); kv_str(&j, "weapon", S.weapon_paths[i]); kv_str(&j, "grenade", S.grenade_paths[i]);
            kv_num(&j, "shots", S.phase_shots[i]); kv_num(&j, "grenades", S.phase_grenades[i]); kv_num(&j, "frames", S.phase_frames[i]);
            if (S.finished || S.finishing) js_stats(&j, "summary", stats(S.rows, S.nrows, i, -1));
            js_close(&j);
        }
        js_close(&j);
        if (S.ready_set) kv_str(&j, "viewport_hook", "WillowGame.WillowGameViewportClient:Tick");
        if (S.factory_paths[0][0]) { js_key(&j, "factories"); js_open(&j, 1); js_str(&j, S.factory_paths[0]); js_str(&j, S.factory_paths[1]); js_close(&j); }
        if (S.pools_json[0]) { js_key(&j, "resource_pools"); js_val(&j); js_raw(&j, S.pools_json); }
        if (S.start_set) { js_key(&j, "player_location"); js_open(&j, 1); for (int i = 0; i < 3; ++i) js_num(&j, S.anchor[i]); js_close(&j); }
        if (S.blocked_spawns) kv_num(&j, "blocked_spawns", S.blocked_spawns);
        if (S.last_projectile[0]) kv_str(&j, "last_grenade_projectile", S.last_projectile);
        if (S.camera[0] || S.active_weapon[0]) {
            js_key(&j, "view"); js_open(&j, 0);
            kv_str(&j, "camera", S.camera); kv_str(&j, "target", S.view_target);
            snprintf(p, sizeof(p), "(X=%.2f, Y=%.2f, Z=%.2f)", S.location_view[0], S.location_view[1], S.location_view[2]); kv_str(&j, "pawn_location", p);
            snprintf(p, sizeof(p), "(Pitch=%d, Yaw=%d, Roll=%d)", S.rotation_view[0], S.rotation_view[1], S.rotation_view[2]); kv_str(&j, "rotation", p);
            kv_num(&j, "health", S.health); kv_bool(&j, "god", S.god);
            js_close(&j);
            js_key(&j, "equipment"); js_open(&j, 0);
            kv_str(&j, "active_weapon", S.active_weapon); kv_str(&j, "expected_weapon", S.phase >= 0 ? S.weapon_paths[S.phase] : "");
            kv_str(&j, "grenade", S.equipped_grenade); kv_str(&j, "expected_grenade", S.phase >= 0 ? S.grenade_paths[S.phase] : "");
            js_close(&j);
        }
        if (S.start_set) kv_num(&j, "elapsed_seconds", now_s() - S.start);
        if (S.pause_text[0]) { js_key(&j, "pause"); js_val(&j); js_raw(&j, S.pause_text); }
        if (S.finished || S.finishing) js_stats(&j, "summary", stats(S.rows, S.nrows, -1, -1));
        if (S.effects_used && (S.finished || S.finishing)) kv_bool(&j, "enhanced_restored", S.enhanced_restored);
    } else {
        if (S.ready_set) {
            js_key(&j, "weapons"); js_open(&j, 1);
            js_str(&j, "Chulainn"); for (int i = 1; i < 6; ++i) js_str(&j, PHASES[i].name); js_str(&j, "slag-launcher");
            js_close(&j);
            kv_num(&j, "weapon_slots", S.weapon_slots);
            js_key(&j, "quick_slots"); js_open(&j, 1);
            for (int i = 0; i < 4; ++i) { js_open(&j, 0); kv_num(&j, "slot", S.quick_slot_numbers[i]); kv_str(&j, "weapon", S.quick_slots[i]); js_close(&j); }
            js_close(&j);
            js_key(&j, "grenade_types"); js_open(&j, 1); for (int i = 0; i < S.ntypes; ++i) js_str(&j, S.grenade_types[i]); js_close(&j);
            kv_str(&j, "active_weapon", S.active_weapon); kv_str(&j, "equipped_grenade", S.equipped_grenade);
            kv_str(&j, "instructions", INSTRUCTIONS);
        }
        if (S.enhanced_unavailable[0]) kv_str(&j, "enhanced_unavailable", S.enhanced_unavailable);
        if (D.replaying && (S.finished || !strcmp(D.state, "done"))) js_stats(&j, "summary", stats(D.frames, D.nframes, -1, -1));
    }
        if (S.nsegments && S.segment >= 0) {
            js_key(&j, "segments"); js_open(&j, 1);
            for (int i = 0; i <= S.segment; ++i) {
                js_open(&j, 0);
                kv_str(&j, "mode", S.segments[i].mode); kv_num(&j, "seconds", S.segments[i].seconds); kv_num(&j, "started_at", S.segments[i].started_at);
                if (S.finished || S.finishing) js_stats(&j, "summary", stats(D.replaying ? D.frames : S.rows, D.replaying ? D.nframes : S.nrows, -1, i));
                js_close(&j);
            }
            js_close(&j);
        }
    js_physics(&j);
    LiveBudget active; live_budget(&active);
    if (manual && active.active) js_liquids(&j);                 // as the Python scene: while the bridge runs Mode 3
    if (S.effects_used || (manual && active.active)) js_effects(&j);
    js_demo(&j);
    js_close(&j);
    js_raw(&j, "\n");
    if (j.b) js_write(&j, "report.json");
    free(j.b);
}

// ------------------------------------------------------------------------------------------------ the control block (Mapping)
// A GPU PhysX reference run (the launcher's "gpu" mode: hook off, the SDK on the GPU) expects hardware fluids; every other run must stay on the CPU.
static int gpu_reference(const ParCtl* c) { return par_ctl_on_gpu(c) && !strcmp(S.mode, "off"); }
static int mapping_open(int control)
{
    ParCtl* c = g_ctl;
    // On GPU PhysX the core is NVIDIA's own and no CPU hook is installed: hook_ok, the game id and the workload counters stay unset there, and the scene only runs and records.
    int gpu = par_ctl_on_gpu(c);
    if (c->magic != PARCTL_MAGIC || c->version != PARCTL_VERSION || c->pid != GetCurrentProcessId() || (!gpu && (c->game != PC_GAME_BL2 || c->hook_ok != 1)))
        return set_err("BL2's supported PhysX hook/control layout is not active. Update the loader and panel together (ABI 4).");
    if (c->effects_schema != PC_EFFECTS_SCHEMA) return set_err("BL2 Mode 3 telemetry schema is incompatible. Update the loader and panel together.");
    if (c->fluids_hw && !gpu_reference(c))
        return set_err("Hardware PhysX fluids detected. Close BL2, select CPU as the PhysX processor in NVIDIA Control Panel, then relaunch this test. Mode 3 requires CPU PhysX.");
    if (c->workload_stats_version != 1 && !gpu) return set_err("Update the installed UnhobbleX loader: this benchmark requires workload counters in OFF mode.");
    if (control) {
        S.expected_enabled = strcmp(S.mode, "off") ? 1 : 0; S.expected_threads = S.threads;
        c->enabled = S.expected_enabled; c->threads = S.threads; c->log_stats = 0;
        c->effects_mode = !strcmp(S.mode, "enhanced");      // the native bridge serves the request, as the panel's
        { char adaptive[4]; if (GetEnvironmentVariableA("PXPAR_BL2_ADAPTIVE", adaptive, sizeof(adaptive))) c->bl2_adaptive_mode = adaptive[0] == '1'; }   // a benchmark's fixed choice
    } else { S.expected_enabled = c->enabled; S.expected_threads = c->threads; }
    S.effects_used = c->effects_mode == 1;
    S.last_frame = c->frames_total;
    S.have_mapping = 1;
    return 1;
}
static void read_metrics(void)
{
    ParCtl* c = g_ctl;
    unsigned v[8] = { c->calls_par, c->calls_small, c->calls_busy, c->calls_off, c->fluids_sph, c->fluids_nopi, c->fluids_other, c->fluids_hw };
    memcpy(S.physics, v, sizeof(v));
    S.particles = c->last_particles; S.peak_physics = c->fluid_peak_particles; S.observations = c->fluid_observations; S.physics_wall_ms = c->last_wall_ms;
    S.have_physics = 1;
}
// the frames since the last sample (Mapping.sample); collect: keep them, with the phase and segment
static int mapping_sample(int collect)
{
    ParCtl* c = g_ctl;
    if (c->enabled != S.expected_enabled || c->threads != S.expected_threads) return set_err("PhysX mode/thread count changed during the run.");
    if (c->fluids_hw && !gpu_reference(c)) return set_err("Hardware PhysX was used during the run.");
    unsigned total = c->frames_total, delta = total - S.last_frame;
    if (delta > FRAME_CAP) return set_err("Frame ring overran; this measurement is incomplete.");
    if (collect)
        for (unsigned i = 0; i < delta; ++i) {
            ParFrame f = c->frames[(S.last_frame + i) % FRAME_CAP];
            if (!isfinite(f.ms) || f.ms <= 0 || (!S.mixed && (int)(f.flags & 1) != S.expected_enabled)) return set_err("Invalid frame or hook toggle during capture.");
            Row r = { f.ms, f.t_ms, (unsigned char)(f.flags & 1), (unsigned char)(S.phase < 0 ? 0 : S.phase), (signed char)S.segment };
            add_row(&S.rows, &S.nrows, &S.caprows, r);
            if (S.phase >= 0) ++S.phase_frames[S.phase];
        }
    S.last_frame = total;
    read_metrics();
    return 1;
}

// ------------------------------------------------------------------------------------------------ equipment (make_inventory)
static void* find_kind(const char* cls, const char* path)                   // find_object(cls, path): that class or a subclass
{
    void* o = ue_find_object(NULL, path);
    return o && ue_is_a(o, cls) ? o : NULL;
}
static void* make_inventory(void* pc, const char* balance_name, const char* maker, int weapon, const char* element, int index)
{
    static const char* const weapon_parts[] = { "Body", "Grip", "Barrel", "Sight", "Stock", "Elemental", "Accessory1", "Accessory2", "Material" };
    static const char* const item_parts[] = { "Alpha", "Beta", "Gamma", "Delta", "Epsilon", "Zeta", "Eta", "Theta", "Material" };
    char path[192], name[64];
    void* balance = find_kind("InventoryBalanceDefinition", balance_name);
    snprintf(path, sizeof(path), "GD_Manufacturers.Manufacturers.%s", maker);
    void* manufacturer = find_kind("ManufacturerDefinition", path);
    void* cls = ue_find_class(weapon ? "WillowWeapon" : "WillowGrenadeMod");
    if (!balance || !manufacturer || !cls) { set_err("Could not create test equipment: %s", balance_name); return NULL; }
    void* item = call_obj(pc, "Spawn", 1, AO(cls));
    if (!item) { set_err("Could not create test equipment: %s", balance_name); return NULL; }
    call(item, "InitializeInventory", 4, AO(balance), AO(manufacturer), AN(1), AO(pc));
    void* data_prop = find_prop(item, "DefinitionData");
    unsigned char* data = (unsigned char*)slot(item, "DefinitionData");
    if (!data || g_err[0]) return NULL;
    void* strct = ue_prop_extra(data_prop);
    void *p_stage = ue_find_prop(strct, "GameStage"), *p_unique = ue_find_prop(strct, "UniqueId");
    if (!p_stage || !p_unique) { set_err("Unexpected equipment definition layout"); return NULL; }
    *(int*)(data + ue_prop_offset(p_stage)) = 1; *(int*)(data + ue_prop_offset(p_unique)) = 1000 + index;
    // Pin the actual parts rather than randomly rolling equipment each run.
    void* parts = get_obj(balance, weapon ? "RuntimePartListCollection" : "PartListCollection");
    if (!parts) { set_err("No part list on %s", balance_name); return NULL; }
    for (int i = 0; i < 9; ++i) {
        const char* part = weapon ? weapon_parts[i] : item_parts[i];
        snprintf(name, sizeof(name), "%sPartData", part);
        void* pool_prop = ue_find_prop(ue_class(parts), name);
        snprintf(name, sizeof(name), weapon ? "%sPartDefinition" : "%sItemPartDefinition", part);
        void* target = ue_find_prop(strct, name);
        if (!pool_prop || !target) { set_err("Unexpected part layout: %s", name); return NULL; }
        unsigned char* pool = (unsigned char*)parts + ue_prop_offset(pool_prop);
        void *pool_struct = ue_prop_extra(pool_prop), *p_enabled = ue_find_prop(pool_struct, "bEnabled"), *p_weighted = ue_find_prop(pool_struct, "WeightedParts");
        if (!p_enabled || !p_weighted) { set_err("Unexpected part pool layout"); return NULL; }
        int enabled = (*(unsigned*)(pool + ue_prop_offset(p_enabled)) & (unsigned)(UINT_PTR)ue_prop_extra(p_enabled)) != 0;
        UeArray* weighted = (UeArray*)(pool + ue_prop_offset(p_weighted));
        void* p_part = ue_find_prop(ue_prop_extra(ue_prop_extra(p_weighted)), "Part");
        if (!p_part) { set_err("Unexpected weighted part layout"); return NULL; }
        void* selected = enabled && weighted->count > 0 ? *(void**)((unsigned char*)weighted->data + ue_prop_offset(p_part)) : NULL;
        *(void**)(data + ue_prop_offset(target)) = selected;
    }
    if (g_barrel_override) {
        void* barrel = find_kind("WeaponPartDefinition", g_barrel_override);
        void* target = ue_find_prop(strct, "BarrelPartDefinition");
        if (!barrel || !target) { set_err("Required barrel part not loaded: %s", g_barrel_override); return NULL; }
        *(void**)(data + ue_prop_offset(target)) = barrel;
    }
    if (element) {
        snprintf(path, sizeof(path), "%s%s", !strncmp(balance_name, "GD_Weap_Launchers.", 18) ? "GD_Weap_Launchers.elemental.RL_Elemental_" : "GD_Weap_SMG.elemental.SMG_Elemental_", element);
        void* part = find_kind("WeaponPartDefinition", path);
        if (!part) { set_err("Required elemental part not loaded: %s", path); return NULL; }
        *(void**)(data + ue_prop_offset(ue_find_prop(strct, "ElementalPartDefinition"))) = part;
    }
    unsigned char copy[PARMS_MAX];
    memcpy(copy, data, (size_t)ue_prop_size(data_prop));
    call(item, "InitializeFromDefinitionData", 3, AP(copy), AO(pc), AN(1));
    // Give only the active pair to the player. Giving all six to the backpack lets the inventory system retire their actors before their phase starts.
    *ue_flags(item) |= RF_KEEP;
    return g_err[0] ? NULL : item;
}
static void refill_pools(void* pc)
{
    char lp[256];
    void* manager = get_obj(pc, "ResourcePoolManager");
    if (!manager) return;
    void* pools_prop = find_prop(manager, "ResourcePools");
    void** pools = (void**)slot(manager, "ResourcePools");
    for (int i = 0; pools && i < ue_prop_dim(pools_prop); ++i) {
        void* definition = pools[i] ? get_obj(pools[i], "Definition") : NULL;
        if (!definition) continue;
        opath(definition, lp, sizeof(lp)); lower(lp);
        // Grenades use a plain ResourcePool. Never refill XP/skill/currency pools.
        if (strstr(lp, "ammo") || strstr(lp, "grenade")) call(pools[i], "SetCurrentValue", 1, AN(call_num(pools[i], "GetMaxValue", 0)));
    }
}
static void pool_paths(void* pc)
{
    Js j = { 0 }; char p[256];
    void* manager = get_obj(pc, "ResourcePoolManager");
    void* pools_prop = manager ? find_prop(manager, "ResourcePools") : NULL;
    void** pools = manager ? (void**)slot(manager, "ResourcePools") : NULL;
    js_open(&j, 1);
    for (int i = 0; pools && i < ue_prop_dim(pools_prop); ++i) { void* d = pools[i] ? get_obj(pools[i], "Definition") : NULL; if (d) js_str(&j, opath(d, p, sizeof(p))); }
    js_close(&j);
    snprintf(S.pools_json, sizeof(S.pools_json), "%s", j.b ? j.b : "[]");
    free(j.b);
}
static void refill(void* pc)
{
    refill_pools(pc);
    void* weapon = get_obj(get_obj(pc, "Pawn"), "Weapon");
    if (weapon) call(weapon, "RefillClip", 0);
}
static void protect_player(void* pc)
{
    // The generic pawn flag does not protect BL2's player damage pipeline. Use native god mode; an injured player can leave the rendered camera behind.
    call(pc, "SetGodMode", 1, AN(1));
    // Disable tutorials only in this disposable process; profile writes are guarded (and DisplayTrainingMessage is blocked).
    void* setting = ue_find_object("Const", "WillowGame.WillowPlayerController.WPS_DisableTrainingMessages");
    UeArray* value = setting ? (UeArray*)((unsigned char*)setting + 0x40) : NULL;           // UConst::Value, after UField
    wchar_t text[16] = { 0 };
    if (value && value->data && value->count > 1 && value->count < 16) memcpy(text, value->data, (size_t)value->count * 2);
    if (text[0] >= L'0' && text[0] <= L'9') call(pc, "SetProfileSettingInt", 3, AN(_wtoi(text)), AN(1), AN(0));
    else { static int logged; if (!logged++) logf_("bl2/scene: the training-message setting was not found; left as it is (its messages are blocked)"); }
    call(pc, "TurnOffCinematicMode", 0);
    call(pc, "SetBehindView", 1, AN(0));
}
static void set_view(void* pc, int pitch, int yaw)
{
    int rot[3] = { pitch, yaw, 0 };
    call(pc, "ClientSetRotation", 1, AP(rot));
    int* r = (int*)slot(pc, "Rotation"); if (r) memcpy(r, rot, 12);
}

// ------------------------------------------------------------------------------------------------ the automatic fight (Scene)
static int alive_enemies(void** out)
{
    int n = 0;
    for (int i = 0; i < S.nenemies; ++i) {
        void* ai = S.enemies[i];
        // Destroyed pawns are resolved through the object table (a weak reference), never reused.
        if (ue_alive(ai) && !get_bool(ai, "bDeleteMe") && !call_num(ai, "IsDead", 0)) out[n++] = ai;
    }
    return n;
}
static void wave(void* pc)
{
    void* alive[MAX_ENEMIES];
    void* master = call_obj(call_obj(pc, "GetWillowGlobals", 0), "GetPopulationMaster", 0);
    int n = alive_enemies(alive);
    S.kills += S.nenemies - n;
    memcpy(S.enemies, alive, sizeof(void*) * n); S.nenemies = n;
    if (!master) { set_err("No population master"); return; }
    // Fixed population cap and fixed slots; no accumulation of living enemies.
    for (int i = n; i < 6; ++i) {
        int k = S.spawned % 6;
        float p[3]; get_vec(S.points[k % 2], "Location", p);
        float loc[3] = { p[0] + (k / 2 % 3 - 1) * 160.f, p[1], p[2] + 120 };
        int rot[3] = { 0 };
        void* factory = S.factories[k % 3 == 2 ? 1 : 0];
        void* ai = call_obj(master, "SpawnActorFromOpportunity", 10, AO(factory), AO(S.den), AP(loc), AP(rot), AN(1), AN(1), AN(0), AN(0), AN(0), AN(1));
        if (!ai) { ++S.blocked_spawns; break; }                    // a moving actor can occupy the slot: retry in the next bounded wave
        call(ai, "SetMaxHealth", 1, AN(150)); call(ai, "SetHealth", 1, AN(150));
        void* mind = get_obj(ai, "MyWillowMind");
        if (mind) {
            void* component = call_obj(mind, "GetAIComponent", 0);
            void* pawn = get_obj(pc, "Pawn");
            call(component, "AddTarget", 1, AO(pawn)); call(component, "NotifyAttackedBy", 1, AO(pawn));
        }
        if (S.nenemies < MAX_ENEMIES) S.enemies[S.nenemies++] = ai;
        ++S.spawned;
    }
}
static void aim(void* pc, double elapsed)
{
    if (S.slag_sustained) { set_view(pc, -12000, (int)(sin(elapsed * .7) * 3000)); return; }
    void* alive[MAX_ENEMIES];
    int n = alive_enemies(alive);
    if (!n) return;
    void* ai = alive[(int)(elapsed / 1.25) % n];
    void* pawn = get_obj(pc, "Pawn");
    float a[3], b[3]; get_vec(pawn, "Location", a); get_vec(ai, "Location", b);
    double dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] + 30 - a[2] - get_float(pawn, "BaseEyeHeight");
    set_view(pc, (int)(atan2(dz, hypot(dx, dy)) * 65536 / (2 * PI)), (int)(atan2(dy, dx) * 65536 / (2 * PI)));
}
static void destroy_level_ai(void)
{
    // Remove the map's initially spawned combatants so only our capped waves fight.
    char cn[32];
    void* cls = ue_find_class("WillowAIPawn");
    UeArray* objs = ue_objects();
    for (int i = 0; cls && i < objs->count; ++i) {
        void* o = objs->data[i];
        if (o && ue_class(o) == cls && ue_outer(o) && !strcmp(ue_name(ue_class(ue_outer(o)), cn, sizeof(cn)), "Level")) call(o, "Destroy", 0);
    }
}
static int cmp_path(const void* a, const void* b)
{
    char x[256], y[256];
    return strcmp(opath(*(void* const*)a, x, sizeof(x)), opath(*(void* const*)b, y, sizeof(y)));
}
static void setup_auto(void* pc)
{
    char lp[256];
    S.pc = pc; S.pawn = get_obj(pc, "Pawn");
    if (!mapping_open(1)) return;
    S.mixed = S.nsegments > 0;
    destroy_level_ai();
    S.den = ue_find_object("PopulationOpportunityDen", "Dam_Combat.TheWorld:PersistentLevel.PopulationOpportunityDen_25");
    S.player_point = ue_find_object("WillowPopulationPoint", "Dam_Combat.TheWorld:PersistentLevel.WillowPopulationPoint_27");
    S.points[0] = ue_find_object("WillowPopulationPoint", "Dam_Combat.TheWorld:PersistentLevel.WillowPopulationPoint_6");
    S.points[1] = ue_find_object("WillowPopulationPoint", "Dam_Combat.TheWorld:PersistentLevel.WillowPopulationPoint_17");
    if (!S.den || !S.player_point || !S.points[0] || !S.points[1]) { set_err("The Bloodshot arena's population den and points were not loaded."); return; }
    // Commander uses direct Location assignment for long-distance travel in this build. Start above an authored population point and let the pawn settle.
    float p[3]; get_vec(S.player_point, "Location", p);
    float start[3] = { p[0], p[1], p[2] + 150 }, zero[3] = { 0 };
    set_vec(S.pawn, "Location", start); set_vec(S.pawn, "Velocity", zero);
    protect_player(pc);
    if (call_num(S.pawn, "IsInjured", 0) || call_num(S.pawn, "IsInjuredDead", 0)) call(S.pawn, "RejuvenateFromInjured", 0);
    call(S.pawn, "RevivePawnHealthAndShield", 0);
    call(pc, "SetViewTarget", 1, AO(S.pawn));
    set_bool(get_obj(S.pawn, "InvManager"), "bInfiniteAmmo", 1);
    S.factories[0] = ue_find_object("PopulationFactoryBalancedAIPawn", "GD_Population_Marauder.Population.PopDef_Marauder:PopulationFactoryBalancedAIPawn_0");
    void* loaders[64]; int nloaders = 0;
    void* fcls = ue_find_class("PopulationFactoryBalancedAIPawn");
    UeArray* objs = ue_objects();
    for (int i = 0; fcls && i < objs->count && nloaders < 64; ++i) {
        void* o = objs->data[i];
        void* balance = o && ue_class(o) == fcls ? get_obj(o, "PawnBalanceDefinition") : NULL;
        if (balance) { ue_name(balance, lp, sizeof(lp)); lower(lp); if (strstr(lp, "loadergun")) loaders[nloaders++] = o; }
    }
    if (!nloaders) { set_err("This map did not load a GUN loader factory."); return; }
    if (!S.factories[0]) { set_err("The marauder population factory was not loaded."); return; }
    qsort(loaders, nloaders, sizeof(void*), cmp_path);
    S.factories[1] = loaders[0];
    for (int i = 0; i < 6 && !g_err[0]; ++i) {
        const char *balance = PHASES[i].balance, *element = PHASES[i].element;
        if (i == 0 && S.slag_sustained) { balance = CHULAINN; element = NULL; }
        char grenade[128]; snprintf(grenade, sizeof(grenade), "GD_GrenadeMods.A_Item_Legendary.GM_%s", PHASES[i].grenade);
        void* w = make_inventory(pc, balance, PHASES[i].maker, 1, element, i);
        void* g = w ? make_inventory(pc, grenade, PHASES[i].grenade_maker, 0, NULL, i + 100) : NULL;
        if (!w || !g) return;
        S.weapons[S.nweapons] = w; S.grenades[S.ngrenades] = g;
        opath(w, S.weapon_paths[S.nweapons++], sizeof(S.weapon_paths[0])); opath(g, S.grenade_paths[S.ngrenades++], sizeof(S.grenade_paths[0]));
    }
    opath(S.factories[0], S.factory_paths[0], sizeof(S.factory_paths[0])); opath(S.factories[1], S.factory_paths[1], sizeof(S.factory_paths[1]));
    pool_paths(pc);
    S.ready = now_s(); S.ready_set = 1;
    strcpy(S.status, "settling");
    save();
}
static void finish(int failed);
static int segment_for_frame(unsigned frame)
{
    int segment = 0;
    // Present frames before a delayed switch belong to the preceding mode,
    // even if wall time has already crossed the nominal schedule boundary.
    while (segment < S.nsegments - 1 && S.segments[segment+1].started && (int)(frame-S.segments[segment+1].frame_start)>=0) ++segment;
    return segment;
}
static void segment_switch(double elapsed)
{
    double t = elapsed - (D.replaying ? 0 : 5); int segment = 0;
    while (segment < S.nsegments - 1 && t >= S.segments[segment].seconds) { t -= S.segments[segment].seconds; ++segment; }
    if (segment == S.segment) return;
    const char* mode = S.segments[segment].mode;
    S.expected_enabled = strcmp(mode, "off") ? 1 : 0;                     // the sampler checks the mode it expects
    g_ctl->enabled = S.expected_enabled;
    g_ctl->effects_mode = !strcmp(mode, "enhanced");
    if (g_ctl->effects_mode) S.effects_used = 1;
    S.segment = segment;
    S.segments[segment].started_at = elapsed; S.segments[segment].started = 1;
    S.segments[segment].frame_start = g_ctl->frames_total;
    logf_("bl2/scene: schedule segment %d: %s at %.3f s", segment, mode, elapsed);
}
static void view_snapshot(void* pc)
{
    void* pawn = get_obj(pc, "Pawn");
    opath(get_obj(pc, "PlayerCamera"), S.camera, sizeof(S.camera));
    opath(call_obj(pc, "GetViewTarget", 0), S.view_target, sizeof(S.view_target));
    get_vec(pawn, "Location", S.location_view);
    int* r = (int*)slot(pc, "Rotation"); if (r) memcpy(S.rotation_view, r, 12);
    S.health = (float)call_num(pawn, "GetHealth", 0); S.god = call_num(pc, "GetGodMode", 0) != 0;
    opath(get_obj(pawn, "Weapon"), S.active_weapon, sizeof(S.active_weapon));
    opath(get_elem(pawn, "EquippedItems", 1), S.equipped_grenade, sizeof(S.equipped_grenade));
}
static void tick_auto(void* pc, double now)
{
    char map[64];
    void* pawn = get_obj(pc, "Pawn");
    if (!pawn || _stricmp(map_name(pc, map, sizeof(map)), "dam_p")) {
        g_err[0] = 0;
        if (now - S.boot > 75) set_err("The Bloodshot map did not reach gameplay within 75 seconds.");
        return;
    }
    if (!S.ready_set) {
        if (now - S.boot < 20) return;                      // the map name changes before its streamed geometry/actors are ready
        setup_auto(pc);
        return;
    }
    if (pc != S.pc || pawn != S.pawn) { set_err("Player changed during the benchmark."); return; }
    if (call_num(pawn, "IsInjured", 0) || call_num(pawn, "IsInjuredDead", 0) || call_num(pawn, "IsDead", 0) || call_num(pawn, "GetHealth", 0) <= 0 || !call_num(pc, "GetGodMode", 0)) {
        if (!g_err[0]) set_err("The test player left the protected healthy state.");
        return;
    }
    if (live_paused(pc)) {
        char state[64] = "?", pauser[192];
        int menu = (int)call_num(pc, "IsPauseMenuOpen", 0);
        void* f = ue_find_func(ue_class(pc), "GetStateName");
        if (f) { memset(g_parms, 0, sizeof(g_parms)); ue_call(pc, f, g_parms); const char* t = ue_name_text(*(int*)ue_return_value(f, g_parms)); if (t) snprintf(state, sizeof(state), "%s", t); }
        opath(get_obj(get_obj(pc, "WorldInfo"), "Pauser"), pauser, sizeof(pauser));
        Js j = { 0 }; js_open(&j, 0); kv_bool(&j, "menu", menu); kv_str(&j, "pauser", pauser[0] ? pauser : NULL); kv_str(&j, "state", state); js_close(&j);
        snprintf(S.pause_text, sizeof(S.pause_text), "%s", j.b ? j.b : "{}"); free(j.b);
        set_err("Gameplay was paused during the benchmark.");
        return;
    }
    if (!S.start_set) {
        if (!mapping_sample(0)) return;
        if (now - S.ready < 2) return;
        float p[3], q[3]; get_vec(pawn, "Location", p); get_vec(S.player_point, "Location", q);
        if (fabs(p[0] - q[0]) > 700 || fabs(p[1] - q[1]) > 700 || p[2] < q[2] - 300) { set_err("The player did not settle on the authored arena floor."); return; }
        memcpy(S.anchor, p, 12);
        S.start = now; S.start_set = 1;
        wave(pc);
    }
    double elapsed = now - S.start;
    int phase = S.single_weapon ? 0 : (int)fmin(5, fmax(0, floor((elapsed - 5) / S.phase_seconds)));
    double total = 0; for (int i = 0; i < S.nsegments; ++i) total += S.segments[i].seconds;
    if (!S.nsegments) total = S.phase_seconds * 6.0;
    int measuring = elapsed >= 5 && elapsed < 5 + total;
    if (S.nsegments) segment_switch(elapsed);
    S.measuring = measuring;
    if (measuring) strcpy(S.status, "measuring");
    if (phase != S.phase) {
        call(pc, "StopFire", 1, AN(0));
        call(S.weapons[phase], "GiveTo", 3, AO(pawn), AN(1), AN(0));
        call(S.grenades[phase], "GiveTo", 3, AO(pawn), AN(1), AN(0));
        call(get_obj(pawn, "InvManager"), "SetCurrentWeapon", 2, AO(S.weapons[phase]), AN(0));
        S.phase = phase;
        strcpy(S.status, elapsed < 5 ? "warmup" : "measuring"); strcpy(S.phase_name, PHASES[phase].name);
        refill(pc);
        save();
    }
    float zero[3] = { 0 };
    set_vec(pawn, "Location", S.anchor); set_vec(pawn, "Velocity", zero);
    call(pawn, "ForceUpdateComponents", 2, AN(1), AN(1));
    aim(pc, elapsed);
    // BL2 caches its view separately from Pawn.Location/PC.Rotation. Invalidate that cache after scripted movement, also for projectile origins.
    call(pc, "DirtyViewPoint", 0);
    if (elapsed - S.last_refill >= 1) { refill(pc); S.last_refill = elapsed; call(pc, "StartFire", 1, AN(0)); }
    if (elapsed - S.last_throw >= 2.5) {
        // The game's native projectile behavior launches the equipped grenade with its real payload/velocity without waiting for input animations.
        void* definition = call_obj(S.grenades[phase], "GetProjectileDefinition", 0);
        void* projectile = call_obj(pc, "Behavior_SpawnCurrentProjectile", 5, AO(definition), AN(1), AN(1), AN(0), AN(1));
        opath(projectile, S.last_projectile, sizeof(S.last_projectile));
        S.last_throw = elapsed;
    }
    if (elapsed - S.last_wave >= 5) { wave(pc); S.last_wave = elapsed; }
    if (g_err[0]) return;
    if (!mapping_sample(measuring)) return;
    if (S.effects_used && measuring && S.nhistory < MAX_HISTORY) {
        if (!S.history) S.history = (Decision*)malloc(sizeof(Decision) * MAX_HISTORY);
        LiveBudget b; live_budget(&b);
        if (S.history) S.history[S.nhistory++] = (Decision){ elapsed, phase, b.multiplier, b.smoothed_ms, g_ctl->effects_caps, g_ctl->effects_sprite_modules, g_ctl->effects_goo_lods };
    }
    if (S.effects_used && g_ctl->effects_status == ST_ACTIVE) {
        unsigned liquid[6];
        if (liquid_counts(liquid) && liquid[0] == 2) S.optimized_goo = 1;
        if (g_ctl->effects_sprite_modules > S.max_sprites) S.max_sprites = g_ctl->effects_sprite_modules;
        if (g_ctl->effects_goo_lods > S.max_goo) S.max_goo = g_ctl->effects_goo_lods;
    }
    if (measuring && S.peak_physics > S.peak_particles) S.peak_particles = S.peak_physics;
    if (now - S.last_write > 1) { view_snapshot(pc); save(); S.last_write = now; }
    if (elapsed >= 5 + total) finish(0);
}
static void write_frames(const Row* rows, int n, int replay)
{
    char p[MAX_PATH * 2]; out_path(p, sizeof(p), "frames.csv");
    FILE* f = wopen(p, L"wb");
    if (!f) return;
    fputs("phase,timestamp_ms,ms,enabled\n", f);
    for (int i = 0; i < n; ++i) fprintf(f, "%s,%u,%.9f,%d\n", replay ? "replay" : PHASES[rows[i].phase].name, rows[i].t_ms, rows[i].ms, rows[i].enabled);
    fclose(f);
}
static void write_effects(void)
{
    Js j = { 0 };
    js_open(&j, 0);
    kv_num(&j, "sprite_modules", S.max_sprites); kv_num(&j, "goo_lods", S.max_goo);
    kv_bool(&j, "stock_goo_optimized", S.optimized_goo);
    js_key(&j, "decisions"); js_open(&j, 1);
    for (int i = 0; i < S.nhistory; ++i) {
        Decision* d = &S.history[i];
        js_open(&j, 0);
        kv_num(&j, "elapsed_seconds", d->elapsed); kv_str(&j, "phase", PHASES[d->phase].name); kv_num(&j, "multiplier", d->multiplier);
        kv_num(&j, "smoothed_ms", d->smoothed); kv_num(&j, "capabilities", d->caps); kv_num(&j, "sprite_modules", d->sprites); kv_num(&j, "goo_lods", d->goo);
        js_close(&j);
    }
    js_close(&j); js_close(&j); js_raw(&j, "\n");
    char tmp[MAX_PATH * 2], dst[MAX_PATH * 2];
    out_path(tmp, sizeof(tmp), "effects.tmp"); out_path(dst, sizeof(dst), "effects.json");
    FILE* f = wopen(tmp, L"wb");
    if (f && j.b) { fwrite(j.b, 1, j.n, f); fclose(f); wmove(tmp, dst); } else if (f) fclose(f);
    free(j.b);
}
// Scene.finish: the measurement is saved first; the cosmetic settings are released through the bridge, and the run's status follows once it reports them restored.
static void finish(int failed)
{
    if (S.finished || S.finishing) return;
    S.finishing = 1; S.finish_at = now_s();
    if (S.pc) { char keep[256]; strcpy(keep, g_err); g_err[0] = 0; call(S.pc, "StopFire", 1, AN(0)); strcpy(g_err, keep); }
    if (!failed && !S.manual) {
        int counters = !par_ctl_on_gpu(g_ctl);   // the particle and fluid counters come from the CPU hook, which GPU PhysX does not have: the run is then only recorded
        if (counters && S.peak_particles < 1000) add_failure("Fewer than 1,000 live particles observed; this was not a heavy PhysX run.");
        int used = S.single_weapon ? 1 : 6;
        for (int i = 0; i < used && i < S.nweapons; ++i)
            if (S.phase_shots[i] < (unsigned)(i >= 4 ? 2 : 3) || S.phase_grenades[i] < 1 || S.phase_frames[i] < 30) {
                add_failure("A phase lacked actual gunfire, grenade spawns or rendered frames."); break;
            }
        if (counters && (S.physics[4] < 1 || S.physics[5] < 1)) add_failure("Both SPH and non-interacting particle fluids were not observed.");
    }
    if (!S.manual) write_frames(S.rows, S.nrows, 0);
    if (S.effects_used) {
        write_effects();
        if (!S.optimized_goo) add_failure("The optimized goo solver did not attach during the scene.");
        g_ctl->effects_mode = 0;                           // the bridge restores the original effects on its next update
    }
    if (failed && !S.nfailures) add_failure("The scene failed.");
    if (failed) strcpy(S.status, "failed");
    save();
}
static void finalize(double now)
{
    if (S.effects_used) {
        if (g_ctl->effects_status == ST_ACTIVE && now - S.finish_at < 5) return;
        S.enhanced_restored = g_ctl->effects_status != ST_ACTIVE;
        if (!S.enhanced_restored) add_failure("Could not restore runtime cosmetic settings: the bridge stayed active.");
    }
    S.finishing = 0; S.finished = 1;
    strcpy(S.status, S.nfailures ? "failed" : "passed");
    save();
    logf_("bl2/scene: %s; %u shots, %u grenades, peak %u particles", S.status, S.shots, S.throws, S.peak_particles);
}

// ------------------------------------------------------------------------------------------------ the demo take (DemoTake)
static double wall_clock(void)
{
    FILETIME f; GetSystemTimePreciseAsFileTime(&f);
    return (((unsigned long long)f.dwHighDateTime << 32) | f.dwLowDateTime) / 1e7 - 11644473600.0;
}
static void demo_status(void) { save(); }
static int weapon_slot(void* pawn)
{
    void* weapon = get_obj(get_obj(pawn, "InvManager"), "PendingWeapon");
    if (!weapon) weapon = get_obj(pawn, "Weapon");
    unsigned char* s = weapon ? (unsigned char*)slot(weapon, "QuickSelectSlot") : NULL;
    return s ? *s : 0;
}
static void equip_slot(void* pawn, int quick)
{
    for (int i = 0; i < 4 && i < S.nweapons; ++i) {
        unsigned char* s = (unsigned char*)slot(S.weapons[i], "QuickSelectSlot");
        if (quick && s && *s == quick && get_obj(pawn, "Weapon") != S.weapons[i]) call(get_obj(pawn, "InvManager"), "SetCurrentWeapon", 2, AO(S.weapons[i]), AN(0));
    }
}
static void refill_clip(void* pawn, double now)
{
    // No reloads in a take or a replay, so the firing lines up in every run.
    void* weapon = get_obj(pawn, "Weapon");
    if (now - D.last_refill >= .25 && weapon) { call(weapon, "RefillClip", 0); D.last_refill = now; }
}
static unsigned frame_clock(void) { ParCtl* c = g_ctl; return c->frames[(c->frames_total - 1) % FRAME_CAP].t_ms; }
static void demo_fail(const char* why)
{
    snprintf(D.error, sizeof(D.error), "%s", why);
    write_error(why);
    D.state = "done";
    if (D.replaying) {                                      // a failed replay is a failed run; a failed recording leaves the manual scene running
        add_failure("Demo replay: %s", why);
        strcpy(S.status, "failed");
        S.finished = 1;
    }
    demo_status();
}
static void push_event(double t, int weapon)
{
    if (D.nevents >= D.capevents) { int c = D.capevents ? D.capevents * 2 : 256; Event* v = (Event*)realloc(D.events, sizeof(Event) * c); if (!v) return; D.events = v; D.capevents = c; }
    D.events[D.nevents].t = floor(t * 1e4 + .5) / 1e4; D.events[D.nevents++].weapon = weapon;
}
#ifdef UX_BL2_RECORDER
#include "par_bl2_record.inc"                                   // the demo-take recorder: a local tool, kept out of the public source (loader/build.bat adds it when present)
#else
static void record(void* pc, double now)                        // a take asked for in a build without the recorder: say so once, the manual scene keeps running
{
    (void)pc; (void)now;
    set_err("This loader cannot record demo takes; it replays them.");
}
#endif
// take_pose: position and view at take time t, interpolated, the view turning the short way round (rotator units wrap at 65536)
static void take_pose(double t, double pose[5])
{
    const Sample* s = D.take;
    while (D.index + 1 < D.ntake && s[D.index + 1].t <= t) ++D.index;
    const Sample* a = &s[D.index];
    if (D.index + 1 == D.ntake || t <= a->t) { pose[0] = a->x; pose[1] = a->y; pose[2] = a->z; pose[3] = a->pitch; pose[4] = a->yaw; return; }
    const Sample* b = &s[D.index + 1];
    double u = (t - a->t) / (b->t - a->t);
#define TURN(p, q) ((p) + (fmod(fmod((double)(q) - (p) + 32768, 65536) + 65536, 65536) - 32768) * u)
    pose[0] = a->x + (b->x - a->x) * u; pose[1] = a->y + (b->y - a->y) * u; pose[2] = a->z + (b->z - a->z) * u;
    pose[3] = TURN(a->pitch, b->pitch); pose[4] = TURN(a->yaw, b->yaw);
#undef TURN
}
static void replay(void* pc, double now)
{
    char map[64];
    void* pawn = get_obj(pc, "Pawn");
    if (live_paused(pc)) { set_err("Gameplay was paused during the replay."); return; }
    if (!strcmp(D.state, "replay-wait")) {
        if (_stricmp(map_name(pc, map, sizeof(map)), D.take_map)) { set_err("The take was recorded in %s, not in this map.", D.take_map); return; }
        equip_slot(pawn, D.take_start_slot);
        char keep[256]; strcpy(keep, g_err);
        call(pc, "IgnoreMoveInput", 1, AN(1)); call(pc, "IgnoreLookInput", 1, AN(1));     // stray input cannot move the replayed player
        strcpy(g_err, keep);
        D.state = "settling"; D.until = now + D.settle;
        strcpy(S.status, "settling");
        demo_status();
    }
    double t = 0;
    if (!strcmp(D.state, "settling") && now >= D.until) {
        D.state = "playing"; D.start = now;
        D.started_frame = frame_clock(); D.have_start_frame = 1; D.started_wall = wall_clock();
        strcpy(S.status, "replaying");
        logf_("bl2/scene: replaying the %.1f s take", D.take_duration);
        demo_status();
    }
    if (!strcmp(D.state, "playing")) t = now - D.start;
    else if (strcmp(D.state, "settling")) return;
    if (S.nsegments) segment_switch(t);
    double pose[5]; take_pose(t, pose);
    float loc[3] = { (float)pose[0], (float)pose[1], (float)pose[2] }, zero[3] = { 0 };
    set_vec(pawn, "Location", loc); set_vec(pawn, "Velocity", zero);
    call(pawn, "ForceUpdateComponents", 2, AN(1), AN(1));
    set_view(pc, (int)pose[3], (int)pose[4]);
    call(pc, "DirtyViewPoint", 0);
    if (strcmp(D.state, "playing")) return;
    int want = D.channel == 6 ? D.take[D.index].trigger : D.take[D.index].mouse;
    if (want != D.trigger_out) { call(pc, want ? "StartFire" : "StopFire", 1, AN(0)); D.trigger_out = want; sparks_trigger(want); }
    if (want) refill_clip(pawn, now);
    while (D.next_event < D.ntake_events && D.take_events[D.next_event].t <= t) {
        Event* e = &D.take_events[D.next_event++];
        void* grenade = get_elem(pawn, "EquippedItems", 1);
        if (!e->weapon && grenade) call_obj(pc, "Behavior_SpawnCurrentProjectile", 5, AO(call_obj(grenade, "GetProjectileDefinition", 0)), AN(1), AN(1), AN(0), AN(1));
        else if (e->weapon) equip_slot(pawn, e->weapon);
    }
    if (t >= D.take_duration + (S.nsegments ? 0 : .5)) {
        call(pc, "StopFire", 1, AN(0)); D.trigger_out = 0; sparks_trigger(0);
        D.end_frame = frame_clock(); D.have_end_frame = 1;
        D.state = "ending";                                 // the scene collects the last frame times, then the run is written
    }
}
// DemoTake.collect and finish: the replay's frame times, between the take's first and last frames
static void demo_collect(void)
{
    ParCtl* c = g_ctl;
    unsigned total = c->frames_total, delta = total - S.last_frame;
    int active = (!strcmp(D.state, "playing") || !strcmp(D.state, "ending")) && D.have_start_frame;
    if (delta <= FRAME_CAP && active)
        for (unsigned i = 0; i < delta; ++i) {
            ParFrame f = c->frames[(S.last_frame + i) % FRAME_CAP];
            if (!isfinite(f.ms) || f.ms <= 0 || live_paused(S.pc)) continue;
            if (f.t_ms > D.started_frame && (!D.have_end_frame || f.t_ms <= D.end_frame)) { Row r = { f.ms, f.t_ms, (unsigned char)(f.flags & 1), 0, (signed char)(S.nsegments ? segment_for_frame(S.last_frame+i) : -1) }; add_row(&D.frames, &D.nframes, &D.capframes, r); }
        }
    S.last_frame = total;
    if (strcmp(D.state, "ending")) return;
    D.state = "done";
    int expected = strcmp(S.mode, "off") ? 1 : 0;
    if (D.nframes < 30) add_failure("The replay recorded fewer than 30 frame times.");
    for (int i = 0; i < D.nframes; ++i) if (D.frames[i].enabled != (S.nsegments ? !!strcmp(S.segments[D.frames[i].segment].mode, "off") : expected)) { add_failure("The PhysX mode changed during the replay."); break; }
    for (int i = 0; i < S.nsegments; ++i) if (!S.segments[i].started || stats(D.frames, D.nframes, -1, i).frames == 0) add_failure("Schedule segment %d was not measured.", i);
    write_frames(D.frames, D.nframes, 1);
    strcpy(S.status, S.nfailures ? "failed" : "passed");
    S.finished = 1;
    logf_("bl2/scene: replay %s: %d frames", S.status, D.nframes);
    demo_status();
}
static void demo_frame(void* pc)                             // every PlayerTick of the local player
{
    if (pc != S.pc || S.finished || !strcmp(D.state, "done")) return;
    g_err[0] = 0;
    double now = now_s();
    if (D.replaying) replay(pc, now); else record(pc, now);
    if (g_err[0]) { char why[256]; strcpy(why, g_err); g_err[0] = 0; demo_fail(why); }
}
// the take to replay: the runner's flat conversion of its JSON (map=, duration=, start_slot=, then "s t x y z pitch yaw trigger mouse" and
// "e t grenade" / "e t weapon slot" lines)
static int load_take(const char* path)
{
    char line[256];
    FILE* f = wopen(path, L"rb");
    if (!f) return set_err("The demo take could not be read.");
    int cap = 0, ecap = 0, any_trigger = 0;
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        Sample s; double t; int a, b, c, d; char kind[16];
        if (!strncmp(line, "map=", 4)) snprintf(D.take_map, sizeof(D.take_map), "%s", line + 4);
        else if (!strncmp(line, "duration=", 9)) D.take_duration = atof(line + 9);
        else if (!strncmp(line, "start_slot=", 11)) D.take_start_slot = atoi(line + 11);
        else if (sscanf(line, "s %lf %f %f %f %d %d %d %d", &t, &s.x, &s.y, &s.z, &a, &b, &c, &d) == 8) {
            if (D.ntake >= cap) { cap = cap ? cap * 2 : 4096; Sample* v = (Sample*)realloc(D.take, sizeof(Sample) * cap); if (!v) break; D.take = v; }
            s.t = t; s.pitch = a; s.yaw = b; s.trigger = (unsigned char)(c != 0); s.mouse = (unsigned char)(d != 0); any_trigger |= c != 0;
            D.take[D.ntake++] = s;
        } else if (sscanf(line, "e %lf %15s %d", &t, kind, &a) >= 2) {
            if (D.ntake_events >= ecap) { ecap = ecap ? ecap * 2 : 256; Event* v = (Event*)realloc(D.take_events, sizeof(Event) * ecap); if (!v) break; D.take_events = v; }
            D.take_events[D.ntake_events].t = t; D.take_events[D.ntake_events++].weapon = !strcmp(kind, "weapon") ? a : 0;
        }
    }
    fclose(f);
    if (D.ntake < 2) return set_err("The demo take has no samples.");
    // The trigger hooks are what the game received; the mouse button stands in if they never fired.
    D.channel = any_trigger ? 6 : 7;
    return 1;
}

// ------------------------------------------------------------------------------------------------ the manual scene (ManualScene)
static void setup_manual(void* pc)
{
    char grenade[128];
    S.pc = pc; S.pawn = get_obj(pc, "Pawn");
    if (!mapping_open(S.settled)) {
        snprintf(S.enhanced_unavailable, sizeof(S.enhanced_unavailable), "%s", g_err);
        // A Mode 3 preview must not claim readiness without its CPU bridge: continuing with hardware fluids can hang on firing.
        if (S.settled || !strcmp(S.mode, "enhanced")) return;
        g_err[0] = 0;
    }
    protect_player(pc);
    void* pawn = S.pawn;
    void* inventory = get_obj(pawn, "InvManager");
    call(inventory, "SetInventoryMaxSize", 2, AN(39), AN(1));
    call(inventory, "SetWeaponReadyMax", 1, AN(4));
    set_bool(inventory, "bInfiniteAmmo", 1);
    for (int i = 0; i < 6 && !g_err[0]; ++i) {
        // Slot 1 matches the user's normal-save liquid source, retaining its unique barrel and authored elemental setup instead of a generic SMG.
        const char *balance = i == 0 ? CHULAINN : PHASES[i].balance, *element = i == 0 ? NULL : PHASES[i].element, *maker = PHASES[i].maker;
        if (i == 1 && S.replay[0]) { balance = SPITTER_BALANCE; element = NULL; maker = "Torgue"; g_barrel_override = SPITTER_BARREL; }        // the take's second gun
        void* gun = make_inventory(pc, balance, maker, 1, element, i);
        g_barrel_override = NULL;
        if (!gun) return;
        call(gun, "RefillClip", 0);
        if (i < 4) { call(gun, "GiveTo", 3, AO(pawn), AN(1), AN(0)); call(inventory, "SafelySetQuickSlot", 2, AO(gun), AN(i + 1)); }
        else call(inventory, "AddBackpackWeaponFromDefinitionData", 1, AP(slot(gun, "DefinitionData")));      // native backpack records survive the engine retiring item actors
        S.weapons[S.nweapons++] = gun;
        int seen = 0; for (int k = 0; k < S.ntypes; ++k) seen |= !strcmp(S.grenade_types[k], PHASES[i].grenade);
        if (!seen) {
            snprintf(grenade, sizeof(grenade), "GD_GrenadeMods.A_Item_Legendary.GM_%s", PHASES[i].grenade);
            void* mod = make_inventory(pc, grenade, PHASES[i].grenade_maker, 0, NULL, i + 100);
            if (!mod) return;
            if (!S.ngrenades) call(mod, "GiveTo", 3, AO(pawn), AN(1), AN(0));
            else call(inventory, "AddBackpackItemFromDefinitionData", 1, AP(slot(mod, "DefinitionData")));
            S.grenades[S.ngrenades++] = mod;
            snprintf(S.grenade_types[S.ntypes++], sizeof(S.grenade_types[0]), "%s", PHASES[i].grenade);
        }
    }
    // Keep a generic slag launcher for a separate ground-impact comparison.
    void* launcher = g_err[0] ? NULL : make_inventory(pc, "GD_Weap_Launchers.A_Weapons.RL_Maliwan_4_VeryRare", "Maliwan", 1, "Slag", 6);
    if (!launcher) return;
    call(inventory, "AddBackpackWeaponFromDefinitionData", 1, AP(slot(launcher, "DefinitionData")));
    S.weapons[S.nweapons++] = launcher;
    call(inventory, "SetCurrentWeapon", 2, AO(S.weapons[0]), AN(0));
    refill_pools(pc);
    if (g_err[0]) return;
    S.ready = now_s(); S.ready_set = 1;
    strcpy(S.status, "ready");
    S.weapon_slots = (int)call_num(inventory, "GetWeaponReadyMax", 0);
    int slots[4];
    for (int i = 0; i < 4; ++i) {
        unsigned char* s = (unsigned char*)slot(S.weapons[i], "QuickSelectSlot");
        S.quick_slot_numbers[i] = slots[i] = s ? *s : 0; opath(S.weapons[i], S.quick_slots[i], sizeof(S.quick_slots[0]));
    }
    opath(get_obj(pawn, "Weapon"), S.active_weapon, sizeof(S.active_weapon));
    opath(get_elem(pawn, "EquippedItems", 1), S.equipped_grenade, sizeof(S.equipped_grenade));
    if (S.weapon_slots != 4 || !get_obj(pawn, "Weapon") || !get_elem(pawn, "EquippedItems", 1)) { set_err("Manual effects loadout could not be equipped."); return; }
    for (int i = 0; i < 4; ++i) for (int k = i + 1; k < 4; ++k) if (slots[k] < slots[i]) { int t = slots[i]; slots[i] = slots[k]; slots[k] = t; }
    if (slots[0] != 1 || slots[1] != 2 || slots[2] != 3 || slots[3] != 4) { set_err("Manual elemental weapons did not occupy all four quick slots."); return; }
    logf_("bl2/scene: manual scene ready in %s (%d weapons, %d grenade types)", S.map, S.nweapons, S.ngrenades);
    save();
    if (S.record[0] || S.replay[0]) {
        D.on = 1;
        if (S.replay[0]) { D.replaying = 1; if (!load_take(S.replay)) return; D.state = "replay-wait"; D.settle = S.replay_settle; }
        else D.state = "armed";
        demo_status();
    }
}
static void tick_manual(void* pc, double now)
{
    char map[64];
    void* pawn = get_obj(pc, "Pawn");
    if (!pawn) return;
    if (!S.ready_set) {
        if (now - S.boot < 20 || _stricmp(map_name(pc, map, sizeof(map)), S.map)) {
            g_err[0] = 0;
            if (now - S.boot > 75) set_err("Manual test map did not reach gameplay.");
            return;
        }
        setup_manual(pc);
        if (g_err[0] || !S.ready_set) return;
    }
    if (now - S.last_manual_refill >= 1) {
        refill_pools(pc);
        S.last_manual_refill = now;
        if (S.have_mapping) {
            read_metrics();
            opath(get_obj(pawn, "Weapon"), S.active_weapon, sizeof(S.active_weapon));
            opath(get_elem(pawn, "EquippedItems", 1), S.equipped_grenade, sizeof(S.equipped_grenade));
            save();
        }
    }
    if (D.on) demo_collect();
}

// ------------------------------------------------------------------------------------------------ hooks and entry
static int block_save(void* obj, void* func, void* parms, void* result, void* ctx) { return S.started; }    // the guards stay on until the game closes
static int ret_true(void* func, void* parms, void* result, void* ctx)
{
    // ProcessEvent: the return value is in the parameter block; CallFunction (ctx 1): in the caller's result slot
    void* r = ctx ? result : ue_return_value(func, (unsigned char*)parms);
    return r && *(unsigned*)r != 0;
}
// The hooks below can run inside a call the scene makes (a grenade spawned from script): they leave the tick's error state as it was.
typedef struct { char text[256]; } ErrKeep;
static ErrKeep keep_err(void) { ErrKeep k; strcpy(k.text, g_err); g_err[0] = 0; return k; }
static void put_err(const ErrKeep* k) { strcpy(g_err, k->text); }
static void shot_post(void* obj, void* func, void* parms, void* result, void* ctx)
{
    if (S.finished || S.finishing || S.manual || S.phase < 0 || obj != S.weapons[S.phase]) return;
    ++S.shots;
    if (S.measuring) ++S.phase_shots[S.phase];
}
static void grenade_post(void* obj, void* func, void* parms, void* result, void* ctx)
{
    if (!ret_true(func, parms, result, ctx)) return;
    if (S.manual) {
        ErrKeep k = keep_err();
        void* pawn = S.pc && D.on && !strcmp(D.state, "recording") ? get_obj(S.pc, "Pawn") : NULL;
        if (pawn && (obj == get_elem(pawn, "EquippedItems", 1) || get_obj(obj, "Owner") == pawn)) push_event(D.t, 0);
        put_err(&k);
        return;
    }
    if (S.finished || S.finishing || S.phase < 0 || obj != S.grenades[S.phase]) return;
    ++S.throws;
    if (S.measuring) ++S.phase_grenades[S.phase];
}
static void fire_post(void* obj, void* func, void* parms, void* result, void* ctx) { if (obj == S.pc) D.trigger = ctx != NULL; }
static void player_tick_post(void* obj, void* func, void* parms, void* result, void* ctx)
{
    if (!D.on || obj != S.pc) return;
    ErrKeep k = keep_err();
    __try { demo_frame(obj); }
    __except (EXCEPTION_EXECUTE_HANDLER) { demo_fail("fault in the demo take"); }
    put_err(&k);
}

int scene_wanted(void)
{
    static int checked;
    if (!checked++) {
        char path[MAX_PATH * 2];
        S.wanted = GetEnvironmentVariableA("UNHOBBLEX_BL2_SCENE", path, sizeof(path)) > 0;
        S.boot = now_s();
    }
    return S.wanted;
}
static int read_config(void)
{
    char path[MAX_PATH * 2], line[1024];
    wchar_t w[MAX_PATH * 2];
    if (!GetEnvironmentVariableW(L"UNHOBBLEX_BL2_SCENE", w, MAX_PATH * 2)) return 0;
    WideCharToMultiByte(CP_UTF8, 0, w, -1, path, sizeof(path), NULL, NULL);
    FILE* f = wopen(path, L"rb");
    if (!f) { logf_("bl2/scene: the scene file could not be read"); return 0; }
    strcpy(S.mode, "all"); strcpy(S.map, "Dam_P"); S.threads = 8; S.phase_seconds = 10; S.replay_settle = 5;
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        char* v = strchr(line, '=');
        if (!v) continue;
        *v++ = 0;
#define STR(k, dst) else if (!strcmp(line, k)) snprintf(dst, sizeof(dst), "%s", v)
#define INT(k, dst) else if (!strcmp(line, k)) dst = atoi(v)
        if (0) { }
        STR("output", S.out); STR("mode", S.mode); STR("map", S.map); STR("record_track", S.record); STR("replay_take", S.replay); STR("mode_schedule", S.schedule_text);
        INT("threads", S.threads); INT("phase_seconds", S.phase_seconds); INT("manual", S.manual); INT("settled_liquid", S.settled);
        INT("single_weapon", S.single_weapon); INT("slag_sustained", S.slag_sustained);
        else if (!strcmp(line, "replay_settle")) S.replay_settle = atof(v);
#undef STR
#undef INT
    }
    fclose(f);
#ifdef UX_BL2_RECORDER
    if (S.manual && !S.record[0] && !S.replay[0]) recorder_arm();
#endif
    char text[256]; snprintf(text, sizeof(text), "%s", S.schedule_text);
    for (char* item = strtok(text, ","); item && S.nsegments < MAX_SEGMENTS; item = strtok(NULL, ",")) {
        char* colon = strchr(item, ':');
        if (!colon) continue;
        *colon = 0;
        snprintf(S.segments[S.nsegments].mode, sizeof(S.segments[0].mode), "%s", item);
        S.segments[S.nsegments++].seconds = atof(colon + 1);
    }
    return S.out[0] != 0;
}
static void hook(const char* path, int via, ue_pre_fn pre, ue_post_fn post, void* ctx, const char* name)
{
    void* f = ue_find_object("Function", path);
    if (!f || !ue_add_hook(f, via, pre, post, ctx, name)) logf_("bl2/scene: %s could not be hooked", path);
}
void scene_start(void)
{
    static const char* const guards[] = { "WillowGame.WillowPlayerController:SaveGame", "WillowGame.WillowSaveGameManager:SaveGame",
        "WillowGame.WillowSaveGameManager:SaveRawData", "WillowGame.WillowPlayerController:WriteProfile", "WillowGame.WillowPlayerController:DisplayTrainingMessage" };
    if (S.started || S.failed_start) return;
    if (!read_config()) { S.failed_start = 1; logf_("bl2/scene: no usable scene file; no scene runs"); return; }
    S.started = 1; S.phase = -1; S.segment = -1;
    D.state = "off";
    // These guards remain active until the disposable game process closes.
    for (int i = 0; i < 5; ++i) hook(guards[i], UE_PROCESS_EVENT | UE_CALL_FUNCTION, block_save, NULL, NULL, "scene.SaveGuard");
    hook("WillowGame.WillowWeapon:ConsumeAmmo", UE_PROCESS_EVENT | UE_CALL_FUNCTION, NULL, shot_post, NULL, "scene.Shot");
    hook("WillowGame.WillowGrenadeMod:SpawnProjectile", UE_PROCESS_EVENT, NULL, grenade_post, NULL, "scene.Grenade");
    hook("WillowGame.WillowGrenadeMod:SpawnProjectile", UE_CALL_FUNCTION, NULL, grenade_post, (void*)1, "scene.Grenade");
    if (S.manual && (S.record[0] || S.replay[0])) {
        hook("WillowGame.WillowPlayerController:PlayerTick", UE_PROCESS_EVENT | UE_CALL_FUNCTION, NULL, player_tick_post, NULL, "scene.DemoTick");
        hook("WillowGame.WillowPlayerController:StartFire", UE_PROCESS_EVENT | UE_CALL_FUNCTION, NULL, fire_post, (void*)1, "scene.DemoFire");
        hook("Engine.PlayerController:StartFire", UE_PROCESS_EVENT | UE_CALL_FUNCTION, NULL, fire_post, (void*)1, "scene.DemoFire");
        hook("WillowGame.WillowPlayerController:StopFire", UE_PROCESS_EVENT | UE_CALL_FUNCTION, NULL, fire_post, NULL, "scene.DemoFire");
        hook("Engine.PlayerController:StopFire", UE_PROCESS_EVENT | UE_CALL_FUNCTION, NULL, fire_post, NULL, "scene.DemoFire");
    }
    strcpy(S.status, "loading");
    save();
    logf_("bl2/scene: %s scene in %s (%s, %d threads) writes %s", S.manual ? "manual" : "automatic", S.map, S.mode, S.threads, S.out);
}
void scene_tick(double now)
{
    if (!S.started || S.finished) return;
    if (now - S.last_tick < .1) return;
    S.last_tick = now;
    g_err[0] = 0;
    void* pc = live_player_controller();
    __try {
        if (S.finishing) finalize(now);
        else if (pc) { if (S.manual) tick_manual(pc, now); else tick_auto(pc, now); }
        else if (!S.ready_set && now - S.boot > 75) set_err(S.manual ? "Manual test map did not reach gameplay." : "The Bloodshot map did not reach gameplay within 75 seconds.");
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        snprintf(g_err, sizeof(g_err), "fault in the scene (code %08lx)", GetExceptionCode());
    }
    if (!g_err[0] || S.finished) return;
    char why[256]; strcpy(why, g_err); g_err[0] = 0;
    logf_("bl2/scene: failed: %s", why);
    add_failure("%s", why);
    write_error(why);
    if (S.manual) { S.finished = 1; strcpy(S.status, "failed"); save(); }
    else if (!S.finishing) finish(1);
}
