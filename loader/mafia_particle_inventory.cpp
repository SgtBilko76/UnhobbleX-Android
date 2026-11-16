// Guarded native benchmark entry and read-only PhysX inventory after fetch.
// Never replaces APEX's buffers or modifies particle IDs/lifetimes.
#include <windows.h>
#include <math.h>
extern "C" void logf_(const char*, ...);

// ---- the few 32-bit PhysX 2.8 calls the inventory makes (no SDK headers needed) ----------------------------------------------
// Virtual slots of NxScene, NxActor and NxFluid; they are the offsets MSVC generated from the 2.8.4.4 headers (slot x 4 bytes).
// Each is a thiscall method, called as __fastcall with a dummy edx like the rest of the loader.
enum : unsigned { scene_nb_actors=63, scene_actors=64, scene_nb_fluids=128, scene_fluids=129 };
enum : unsigned { actor_is_dynamic=29, actor_is_sleeping=80 };
enum : unsigned { fluid_write_data=8, fluid_simulation_method=20, fluid_collision_method=36, fluid_max_particles=59 };
// NxParticleData (64 bytes); same layout as ParticleData in ux_fluid.h.
struct ParticleWriteData {
    unsigned* count; float *pos,*vel,*life,*density; unsigned *id,*flags; float* normal;
    unsigned pos_stride,vel_stride,life_stride,density_stride,id_stride,flags_stride,normal_stride; const char* name;
};
static_assert(sizeof(ParticleWriteData)==64, "32-bit NxParticleData");
enum : unsigned { FP_COLLISION_WITH_STATIC=1u<<0, FP_COLLISION_WITH_DYNAMIC=1u<<1 };   // NxParticleFlag
template<class R> static R call(void* self, unsigned slot)
{
    return ((R (__fastcall*)(void*, void*))(*(void***)self)[slot])(self, NULL);
}
// getParticlesWriteData returns the struct through a hidden pointer, like ux_fluid.h's get_struct slots.
static ParticleWriteData write_data(void* fluid)
{
    ParticleWriteData data;
    ((ParticleWriteData* (__fastcall*)(void*, void*, ParticleWriteData*))(*(void***)fluid)[fluid_write_data])(fluid, NULL, &data);
    return data;
}

static bool benchmark_requested;
static bool benchmark_started;
static DWORD benchmark_deadline;
static DWORD benchmark_thread;
static bool benchmark_timer_pending;
static bool benchmark_profile_requested;
static DWORD benchmark_menu_ready_since;

struct MenuName { unsigned lo, hi; };
static bool same_name(const MenuName& a, const MenuName& b)
{
    return a.lo == b.lo && a.hi == b.hi;
}

// Startup/StartupFirst normally enters LoadingProfile on startPC. Its show
// event runs menu.LoadProfileNotify, then LoadingDLC reconstructs MainMenu.
// Starting a mission before that flow completes leaves profile/APEX settings
// and DLC entries uninitialized, despite cloth and particle pools existing.
static bool benchmark_menu_ready(unsigned char* exe, void* gui)
{
    typedef void (__fastcall *name_fn)(MenuName*, void*, const char*);
    typedef void* (__fastcall *find_fn)(void*, void*, const MenuName*);
    typedef MenuName* (__fastcall *current_fn)(void*, void*, MenuName*);
    typedef void (__fastcall *activate_fn)(void*, void*, const MenuName*, const MenuName*, unsigned, const float*);
    static bool names_ready;
    static MenuName daemon, startup, first, loading, main, extras, previous;
    if (!names_ready) {
        name_fn name = (name_fn)(exe + 0x141d0d0);
        name(&daemon, NULL, "MainMenu"); name(&startup, NULL, "Startup");
        name(&first, NULL, "StartupFirst"); name(&loading, NULL, "LoadingProfile");
        name(&main, NULL, "MainMenu"); name(&extras, NULL, "Extras");
        names_ready = true;
    }
    unsigned char* layer = (unsigned char*)((find_fn)(exe + 0x4762b0))(gui, NULL, &daemon);
    if (!layer || IsBadReadPtr(layer, 0x24)) return false;
    void* controller = *(void**)(layer + 0x20);
    if (!controller || IsBadReadPtr(controller, 0x30)) return false;
    MenuName current = {};
    ((current_fn)(exe + 0x476de0))(controller, NULL, &current);
    if (!same_name(current, previous)) {
        logf_("par/mafia: startup menu state %08X%08X%s", current.hi, current.lo,
            same_name(current, main) ? " MainMenu" : same_name(current, first) ? " StartupFirst" :
            same_name(current, startup) ? " Startup" : same_name(current, loading) ? " LoadingProfile" : "");
        previous = current;
    }
    if (!benchmark_profile_requested && (same_name(current, first) || same_name(current, startup))) {
        const float fade[3] = {0, 0, 0};
        benchmark_profile_requested = true;
        logf_("par/mafia: entering native LoadingProfile before benchmark");
        ((activate_fn)(exe + 0x4d9760))(gui, NULL, &daemon, &loading, 1, fade);
        return false;
    }
    if (!same_name(current, main) && !same_name(current, extras)) {
        benchmark_menu_ready_since = 0;
        return false;
    }
    if (!benchmark_menu_ready_since) benchmark_menu_ready_since = GetTickCount();
    return GetTickCount() - benchmark_menu_ready_since >= 1000;
}

// Enabled only after the executable and core identity guard in par_cloth.c.
extern "C" void mafia_benchmark_enable(void)
{
    char flag[8];
    benchmark_requested = GetEnvironmentVariableA("PXPAR_MAFIA_BENCHMARK", flag, sizeof flag) && flag[0] == '1';
    benchmark_deadline = GetTickCount() + 6000;
    benchmark_thread = GetCurrentThreadId();
}

static void CALLBACK benchmark_timer(HWND window, UINT, UINT_PTR timer, DWORD)
{
    if (GetCurrentThreadId() != benchmark_thread) return;
    unsigned char* exe = (unsigned char*)GetModuleHandleW(NULL);
    // Captured native benchmark request: load type 0, mission 95, mode 1,
    // FirstCity namespace, checkpoint 98. Use the native mission controller.
    void* gui = *(void**)(exe + 0x18bac28);
    if (!gui || IsBadReadPtr(gui, 0xd0)) return;
    void* game = *(void**)((char*)gui + 0xcc);
    if (!game || IsBadReadPtr(game, 4)) return;
    void** methods = *(void***)game;
    if (!methods || IsBadReadPtr(methods, 0xa8) || methods[0xa4/4] != exe + 0x53ef0) return;
    if (!benchmark_menu_ready(exe, gui)) {
        if ((LONG)(GetTickCount() - benchmark_deadline) > 90000) {
            KillTimer(window, timer); benchmark_started = true;
            logf_("par/mafia: automatic benchmark cancelled: profile/main menu not ready after 90 s; use Extras manually");
        }
        return;
    }
    // Match game.start/NewGame/saveId=98 in the shipped Extras menu. Its
    // native action owns the complete transition; directly configuring a
    // mission and opening it bypassed setup and could omit APEX effects.
    typedef void* (__cdecl *allocate_fn)(unsigned);
    typedef void* (__fastcall *construct_fn)(void*, void*, int, unsigned);
    typedef void (__fastcall *queue_fn)(void*, void*, void*);
    void* action = ((allocate_fn)(exe + 0x1830))(0x20);
    if (!action) return;
    action = ((construct_fn)(exe + 0x472880))(action, NULL, 0, 98);
    KillTimer(window, timer);
    benchmark_started = true;
    logf_("par/mafia: requesting native benchmark: profile/main menu ready; Extras NewGame action, saveId 98");
    // The queue takes ownership, just as it does in the native menu handler.
    ((queue_fn)methods[0xa4/4])(game, NULL, action);
    logf_("par/mafia: native benchmark menu action queued (scene/effects readiness not yet confirmed)");
}

static BOOL CALLBACK benchmark_window(HWND window, LPARAM)
{
    DWORD process;
    DWORD thread = GetWindowThreadProcessId(window, &process);
    if (process == GetCurrentProcessId() && thread == benchmark_thread && IsWindowVisible(window) && !GetWindow(window, GW_OWNER)) {
        // Render Present runs on a separate thread. Dispatch native mission
        // commands through the window's message pump on the SDK/game thread.
        benchmark_timer_pending = SetTimer(window, (UINT_PTR)&benchmark_timer, 100, benchmark_timer) != 0;
        if (benchmark_timer_pending) return FALSE;
    }
    return TRUE;
}

extern "C" void mafia_benchmark_frame(void)
{
    if (!benchmark_requested || benchmark_started || benchmark_timer_pending || (LONG)(GetTickCount()-benchmark_deadline)<0) return;
    EnumWindows(benchmark_window, 0);
}

extern "C" void mafia_particle_inventory(void* pointer, int index)
{
    void* scene = pointer;
    unsigned nf = call<unsigned>(scene, scene_nb_fluids);
    if (nf > 256) return;
    void** fluids = call<void**>(scene, scene_fluids);
    unsigned actors = call<unsigned>(scene, scene_nb_actors), dynamic = 0, sleeping = 0;
    if (actors <= 100000) {
        void** list = call<void**>(scene, scene_actors);
        for (unsigned i = 0; i < actors; ++i) if (call<bool>(list[i], actor_is_dynamic)) {
            ++dynamic; if (call<bool>(list[i], actor_is_sleeping)) ++sleeping;
        }
    }
    logf_("par/mafia/inventory: scene#%d: %u fluids, %u rigid actors, %u dynamic, %u sleeping rigid actors", index, nf, actors, dynamic, sleeping);
    for (unsigned f = 0; f < nf; ++f) {
        void* fluid = fluids[f];
        ParticleWriteData data = write_data(fluid);
        unsigned n = data.count ? *data.count : 0;
        unsigned capacity = call<unsigned>(fluid, fluid_max_particles), sampled = 0, slow = 0, contact = 0, slow_contact = 0;
        if (n > capacity || capacity > 1000000) continue;
        unsigned stride = n > 512 ? (n + 511) / 512 : 1;
        if (data.vel && data.vel_stride >= 12 && data.vel_stride <= 4096) {
            for (unsigned i = 0; i < n; i += stride) {
                const float* v = (const float*)((const char*)data.vel + (size_t)i * data.vel_stride);
                float speed2 = v[0]*v[0] + v[1]*v[1] + v[2]*v[2];
                bool low = speed2 >= 0 && speed2 < 0.0025f; // 0.05 native distance units/s
                unsigned flags = data.flags && data.flags_stride >= 4 && data.flags_stride <= 4096
                    ? *(const unsigned*)((const char*)data.flags + (size_t)i * data.flags_stride) : 0;
                bool hit = (flags & (FP_COLLISION_WITH_STATIC | FP_COLLISION_WITH_DYNAMIC)) != 0;
                ++sampled; if (low) ++slow; if (hit) ++contact; if (low && hit) ++slow_contact;
            }
        }
        logf_("par/mafia/particles: scene#%d fluid %p: writeback %u/capacity %u, method %u, collision %u; sampled %u velocities, slow %u, contact %u, slow+contact %u; velocities %s, contact flags %s (writeback may be consumed/reset by APEX; slow is not proof of sleep)",
            index, fluid, n, capacity, call<unsigned>(fluid, fluid_simulation_method), call<unsigned>(fluid, fluid_collision_method), sampled, slow, contact, slow_contact,
            data.vel ? "available" : "unavailable", data.flags ? "available" : "unavailable");
    }
}
