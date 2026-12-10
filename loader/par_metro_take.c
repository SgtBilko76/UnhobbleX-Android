// par_metro_take.c - Metro: Last Light fire take for the Benchmarks tab (opt-in: "par_metro_take.txt" next to the loader, written by
// Metro_TestScene.ps1; a file, not an environment variable, because Steam relaunches the game without the launcher's environment).
//
// Once the level has loaded, a game controller that only this process sees pulls the fire trigger in timed taps (the game reloads an empty gun by itself), so every run
// fires the same magazines at the same wall from the same spawn.  The game's own import of XInputGetState (ordinal 2 of XInput 1.3, the only
// XInput read in the Steam build, timestamp 537A3F77) is pointed here; the system's input, the mouse and the keyboard are not touched, and other
// programs never see the controller.
//
// Level start: Last Light draws its loading screen from a thread of its own while the main thread loads the level, then draws the level from the
// main thread (the loader's attach runs on it; its first frame or two can come from it too, before the loading screen).  The take starts once
// a loading-screen frame has been seen and the main thread has then drawn every frame for the settle time (the player has control by then).
// In fullscreen (no background mode, par_bg.c) Last Light only plays properly as the active window: behind another program it blinks between
// modes and throttles itself to about 15 FPS, or stops drawing.  Windows does not let a new window take the focus while the user is using another
// one (clicking anything else during the ~10 s launch is enough), so a fullscreen take asks Windows once to bring the game forward (refused: the
// game's taskbar button flashes instead), then waits: it starts only after the game has been in front and drawing for the settle time, fails if
// that does not happen within MT_FRONT_WAIT_MS of the level loading, and fails if another program holds the focus for MT_AWAY_SECONDS during it.
// With background mode the game keeps rendering behind other windows, so none of this applies.
//
// The main thread's first screen of a -map start is the chapter briefing ("Press A button to continue"), so a take opens with confirm taps,
// waits out the level's intro and only then fires; its measured window starts at <measure from>, so the briefing and intro stay out of it.
//
// Take file (text): line 1 "<settle ms> <duration ms> <count> <measure from ms>", then <count> lines "<from ms> <to ms> <buttons> <rx> <ry>"
// (times from the take's start; buttons: 1 fire = right trigger, 2 aim = left trigger, 4 reload = X, 8 confirm = A; rx/ry the right stick,
// -32767..32767, which turns the view: ry < 0 looks down).  At the end the log gets
// "par/metro/take: replay window <first frame ms> <last frame ms> <frames>" (from <measure from> to the end) on the control block's frame clock,
// as the Mafia II take does.
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "par_ctl.h"

extern void logf_(const char* fmt, ...);

typedef struct { WORD wButtons; BYTE bLeftTrigger, bRightTrigger; SHORT sThumbLX, sThumbLY, sThumbRX, sThumbRY; } MtPad;
typedef struct { DWORD dwPacketNumber; MtPad Gamepad; } MtState;
typedef DWORD (WINAPI *mt_state_fn)(DWORD, MtState*);

enum { MT_FIRE = 1, MT_AIM = 2, MT_RELOAD = 4, MT_CONFIRM = 8, MT_MAX_SEGMENTS = 256 };
enum { MT_OFF, MT_LOADING, MT_SETTLING, MT_RUNNING, MT_DONE, MT_FAILED };
static const DWORD MT_EXE_STAMP = 0x537A3F77, MT_EXE_SIZE = 0xECA000, MT_SLOT_RVA = 0x7785BC;
// Fullscreen focus: how long a loaded level waits for the game to be in front (the panel's scene limit leaves 90 s for loading and waiting, and
// loading takes about 30 s), a gap between frames that counts as a mode switch (the drawing restarts the settle time), and how many seconds in a
// row another program may hold the focus during the take.
enum { MT_FRONT_WAIT_MS = 45000, MT_FRAME_GAP_MS = 500, MT_AWAY_SECONDS = 3 };

static mt_state_fn g_original;
static volatile LONG g_packet;                    // bits 0-3 buttons, bit 4 = the controller is present, upper bits the packet number
static volatile LONG g_polls;
static int g_state, g_count, g_settle, g_duration, g_measure_from, g_measuring;
static int g_from[MT_MAX_SEGMENTS], g_to[MT_MAX_SEGMENTS], g_buttons[MT_MAX_SEGMENTS], g_rx[MT_MAX_SEGMENTS], g_ry[MT_MAX_SEGMENTS];
static volatile LONG g_stick;                     // right stick: x << 16 | (y & 0xFFFF), written before the packet that announces it
static DWORD g_main_thread, g_play_thread;        // the exe's main thread (the loader's attach runs on it), the thread of the latest frame
static unsigned g_calls;                          // watchdog: fluid calls counted at its previous second
extern volatile LONG g_par_packets_seen;          // par.c: fluid packets of every collision call
static int g_loading_seen;                     // a frame came from another thread: the loading screen
static unsigned g_play_since, g_start_ms, g_start_frame, g_start_count, g_switch_logs;
static int g_need_front;                          // fullscreen: the take waits for the game to be in front (not in background mode)
static volatile unsigned g_ready_ms;              // the level was first ready (0 = not yet); the watchdog reads it
static unsigned g_front_since, g_last_frame_ms;   // the game in front and drawing since (0 = not in front); the latest settling frame (0 = none)
static int g_waiting_logged;                      // the take logged that it waits for the game to be in front
extern int par_bg_on(void);                       // par_bg.c: background mode keeps the game rendering behind other programs

static int game_in_front(void)
{
    DWORD pid = 0; HWND window = GetForegroundWindow();
    if (window) GetWindowThreadProcessId(window, &pid);
    return pid == GetCurrentProcessId();
}

// The game's main window: its largest visible top-level window.
typedef struct { HWND best; LONG area; } MtFind;
static BOOL CALLBACK find_window(HWND w, LPARAM p)
{
    MtFind* f = (MtFind*)p; DWORD pid = 0; RECT r;
    GetWindowThreadProcessId(w, &pid);
    if (pid == GetCurrentProcessId() && IsWindowVisible(w) && !GetWindow(w, GW_OWNER) && GetWindowRect(w, &r)) {
        LONG area = (r.right - r.left) * (r.bottom - r.top);
        if (area > f->area) { f->area = area; f->best = w; }
    }
    return TRUE;
}

// When the game draws its first frame, and once more if it is not in front when the level is ready: ask Windows to bring it to the front.  Windows refuses while the user is using another window; the
// game's taskbar button then flashes until the game is in front, which tells the user to click it.  Never more than this: no faked input.
static void ask_for_front(void)
{
    MtFind f = { NULL, 0 }; FLASHWINFO flash;
    if (game_in_front()) return;
    EnumWindows(find_window, (LPARAM)&f);
    if (!f.best) { logf_("par/metro/take: the game is not in front and its window was not found"); return; }
    SetForegroundWindow(f.best);
    Sleep(250);
    if (game_in_front()) { logf_("par/metro/take: the game was not in front; Windows brought it forward"); return; }
    ZeroMemory(&flash, sizeof(flash)); flash.cbSize = sizeof(flash); flash.hwnd = f.best; flash.dwFlags = FLASHW_TRAY | FLASHW_TIMERNOFG;
    FlashWindowEx(&flash);
    logf_("par/metro/take: the game is not in front (another program has the focus); its taskbar button flashes until it is clicked, and the take waits for it");
}

static void set_input(unsigned buttons, int rx, int ry)
{
    unsigned previous = (unsigned)g_packet, next = (((previous >> 5) + 1) << 5) | 16u | (buttons & 15u);
    LONG stick = (LONG)(((unsigned)rx << 16) | ((unsigned)ry & 0xFFFFu));
    if ((previous & 31u) != (16u | (buttons & 15u)) || g_stick != stick) { InterlockedExchange(&g_stick, stick); InterlockedExchange(&g_packet, (LONG)next); }
}
static void set_buttons(unsigned buttons) { set_input(buttons, 0, 0); }

static DWORD WINAPI take_state(DWORD index, MtState* state)
{
    unsigned packet = (unsigned)g_packet;
    InterlockedIncrement(&g_polls);
    if (index != 0 || !state || !(packet & 16u)) return g_original(index, state);
    ZeroMemory(state, sizeof(*state));
    state->dwPacketNumber = packet >> 5;
    state->Gamepad.bRightTrigger = packet & MT_FIRE ? 255 : 0;
    state->Gamepad.bLeftTrigger = packet & MT_AIM ? 255 : 0;
    state->Gamepad.wButtons = (WORD)((packet & MT_RELOAD ? 0x4000 : 0) | (packet & MT_CONFIRM ? 0x1000 : 0));   // XINPUT_GAMEPAD_X, _A
    { LONG stick = g_stick; state->Gamepad.sThumbRX = (SHORT)(stick >> 16); state->Gamepad.sThumbRY = (SHORT)(stick & 0xFFFF); }
    return ERROR_SUCCESS;
}

static void fail(const char* why)
{
    g_state = MT_FAILED; set_buttons(0);
    logf_("par/metro/take: replay failed: %s", why);
}

// Progress every 5 s (frames, controller polls, whether the game is the foreground program), from a thread of its own so a game that stops
// drawing is still seen: Last Light stops rendering when another program takes the focus, and the take only advances on frames.  A take that
// gets no frame for 10 s fails instead of waiting for the scene's time limit.  In fullscreen it first asks for the focus (ask_for_front), and a
// take that another program holds the focus from for MT_AWAY_SECONDS fails: its frames would be the throttled background ones.
static DWORD WINAPI watchdog(LPVOID unused)
{
    unsigned previous = g_ctl->frames_total, reported = previous, still = 0, tick = 0, away = 0;
    int asked_when_ready = 0;
    (void)unused;
    if (g_need_front) ask_for_front();
    while (g_state == MT_LOADING || g_state == MT_SETTLING || g_state == MT_RUNNING) {
        unsigned frames; int front;
        Sleep(1000);
        frames = g_ctl->frames_total; front = game_in_front();
        still = frames == previous ? still + 1 : 0; previous = frames;
        if (g_state == MT_RUNNING) {                 // each second of the take: the particle work the shooting causes (fluid collision calls seen by the hook)
            unsigned calls = g_ctl->calls_par + g_ctl->calls_small + g_ctl->calls_busy + g_ctl->calls_off;
            LONG packets = InterlockedExchange(&g_par_packets_seen, 0);
            logf_("par/metro/take: t=%u ms, fluid calls %u, fluid packets %ld (up to 300 particles each)", par_ctl_now_ms() - g_start_ms, calls - g_calls, packets);
            g_calls = calls;
        } else { g_calls = g_ctl->calls_par + g_ctl->calls_small + g_ctl->calls_busy + g_ctl->calls_off; InterlockedExchange(&g_par_packets_seen, 0); }
        if (++tick % 5 == 0 || still == 3) {
            logf_("par/metro/take: %s; %u frames and %ld controller polls since the last report; game %s", g_state == MT_RUNNING ? "running" : g_state == MT_SETTLING ? "settling" : "loading",
                  frames - reported, InterlockedExchange(&g_polls, 0), front ? "in front" : "not in front");
            reported = frames;
        }
        if (g_state == MT_RUNNING && still >= 10) fail(front ? "the game stopped drawing frames" : "the game stopped drawing frames after another program took the focus");
        if (g_state == MT_SETTLING && g_need_front && !front && !asked_when_ready) { asked_when_ready = 1; ask_for_front(); }   // it lost the focus while loading
        if (g_state == MT_SETTLING && g_need_front && g_ready_ms && par_ctl_now_ms() - g_ready_ms > MT_FRONT_WAIT_MS)
            fail(front ? "the game was in front but did not draw steadily for a second within 45 s of the level loading"
                       : "the game never came to the front within 45 s of the level loading: after pressing Run, leave the game in front (or click its window or its flashing taskbar button)");
        away = g_state == MT_RUNNING && g_need_front && !front ? away + 1 : 0;
        if (away >= MT_AWAY_SECONDS && g_state == MT_RUNNING)
            fail("another program took the focus during the take (in fullscreen the game slows to about 15 FPS behind it); leave the game in front until it closes");
    }
    return 0;
}

static int read_take(const char* path)
{
    FILE* f = fopen(path, "rt"); int ok = 0;
    if (!f) return 0;
    if (fscanf(f, "%d %d %d %d", &g_settle, &g_duration, &g_count, &g_measure_from) == 4 && g_settle >= 0 && g_settle <= 120000 &&
        g_duration >= 1000 && g_duration <= 300000 && g_count >= 1 && g_count <= MT_MAX_SEGMENTS && g_measure_from >= 0 && g_measure_from <= g_duration - 1000) {
        ok = 1;
        for (int i = 0; i < g_count && ok; ++i)
            ok = fscanf(f, "%d %d %d %d %d", &g_from[i], &g_to[i], &g_buttons[i], &g_rx[i], &g_ry[i]) == 5 && g_from[i] >= 0 && g_to[i] > g_from[i] &&
                 g_to[i] <= g_duration && g_buttons[i] >= 0 && g_buttons[i] < 16 && g_rx[i] >= -32767 && g_rx[i] <= 32767 && g_ry[i] >= -32767 &&
                 g_ry[i] <= 32767 && (g_buttons[i] || g_rx[i] || g_ry[i]) && (i == 0 || g_from[i] >= g_from[i - 1]);
    }
    fclose(f);
    return ok;
}

static int hook_controller(void)
{
    unsigned char* exe = (unsigned char*)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(exe + ((IMAGE_DOS_HEADER*)exe)->e_lfanew);
    HMODULE xinput = GetModuleHandleA("xinput1_3.dll");
    mt_state_fn* slot = (mt_state_fn*)(exe + MT_SLOT_RVA); DWORD old;
    if (nt->FileHeader.TimeDateStamp != MT_EXE_STAMP || nt->OptionalHeader.SizeOfImage != MT_EXE_SIZE) { fail("this is not the supported Steam build of MetroLL.exe"); return 0; }
    if (!xinput || *slot != (mt_state_fn)GetProcAddress(xinput, (LPCSTR)2)) { fail("the game's XInput import was not found"); return 0; }
    if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &old)) { fail("the game's XInput import could not be written"); return 0; }
    g_original = *slot; *slot = take_state;
    VirtualProtect(slot, sizeof(*slot), old, &old);
    return 1;
}

// From the loader's attach.  The exe's imports are bound by then, but the take waits for the first frame to patch them (xinput1_3 is loaded).
void par_metro_take_start(const char* dir)
{
    char path[MAX_PATH], exe[MAX_PATH]; const char* name;
    if (_snprintf(path, MAX_PATH, "%spar_metro_take.txt", dir) >= MAX_PATH || GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) return;
    GetModuleFileNameA(NULL, exe, MAX_PATH); name = strrchr(exe, '\\'); name = name ? name + 1 : exe;
    if (_stricmp(name, "MetroLL.exe")) return;
    if (!read_take(path)) { fail("the take file was invalid"); return; }
    g_state = MT_LOADING; g_main_thread = GetCurrentThreadId(); g_need_front = !par_bg_on();   // par_bg_start has run (the loader's attach)
    logf_("par/metro/take: %d segments over %d ms (measured from %d ms), starting %d ms after the level has loaded%s", g_count, g_duration, g_measure_from, g_settle,
          g_need_front ? " and the game is in front (fullscreen)" : " (background mode: the game may stay behind other windows)");
}

// par_fps.c: one frame of the game's main window was recorded (frames_total already counts it).
void par_metro_take_frame(void)
{
    unsigned now, count, frame;
    DWORD thread;
    if (g_state == MT_OFF || g_state == MT_DONE || g_state == MT_FAILED) return;
    now = par_ctl_now_ms(); thread = GetCurrentThreadId();
    count = g_ctl->frames_total; frame = count ? g_ctl->frames[(count - 1) % PARCTL_FRAMES].t_ms : 0;
    if (!g_original) {
        HANDLE h;
        if (!hook_controller()) return;
        set_buttons(0);                                      // the controller is plugged in from here on, with nothing pressed
        logf_("par/metro/take: controller ready; first frame from thread %lu (main thread %lu)", thread, g_main_thread);
        h = CreateThread(NULL, 64 * 1024, watchdog, NULL, 0, NULL);
        if (h) CloseHandle(h);
    }
    if (g_state == MT_LOADING || g_state == MT_SETTLING) {
        if (thread != g_play_thread) {
            if (g_switch_logs++ < 16) logf_("par/metro/take: frames now from thread %lu at %u ms (frame %u)", thread, now, count);
            g_play_thread = thread; g_play_since = now;
        }
        if (thread != g_main_thread) g_loading_seen = 1;
        g_state = thread == g_main_thread && g_loading_seen ? MT_SETTLING : MT_LOADING;
        if (g_state == MT_LOADING) {
            if (now > 240000) fail("the level did not finish loading within 4 minutes");
            return;
        }
        if (g_need_front) {                                     // fullscreen: the settle time counts only while the game is in front and drawing without pauses
            int front = game_in_front();
            if (!g_ready_ms) g_ready_ms = now ? now : 1;
            if (!front) {
                if (g_front_since || !g_waiting_logged) logf_("par/metro/take: the level is ready at %u ms but the game is not in front; the take waits for it (up to %d s)", now, MT_FRONT_WAIT_MS / 1000);
                g_front_since = 0; g_waiting_logged = 1;
            } else if (!g_front_since || (g_last_frame_ms && now - g_last_frame_ms > MT_FRAME_GAP_MS)) {
                if (g_waiting_logged && !g_front_since) logf_("par/metro/take: the game is in front at %u ms", now);
                g_front_since = now ? now : 1;
            }
            g_last_frame_ms = now;
            if (!g_front_since || now - g_front_since < (unsigned)g_settle) return;
        }
        if (now - g_play_since < (unsigned)g_settle) return;
        g_start_ms = now; g_start_frame = frame; g_start_count = count;
        g_state = MT_RUNNING;
        logf_("par/metro/take: replay started%s", g_waiting_logged ? " (after waiting for the game to be in front)" : "");
    }
    {
        int t = (int)(now - g_start_ms); unsigned buttons = 0;
        if (!g_measuring && t >= g_measure_from) {               // the briefing and intro are over: the measured window starts with this frame
            g_start_frame = frame; g_start_count = count; g_measuring = 1; g_play_thread = thread;
            logf_("par/metro/take: measured window started at %d ms of the take", t);
        }
        if (g_measuring && thread != g_play_thread) { fail("the game went back to a loading screen"); return; }
        if (t >= g_duration) {
            set_buttons(0);
            if (count - g_start_count < 30 || frame <= g_start_frame) { fail("the take did not produce a complete frame window"); return; }
            g_state = MT_DONE;
            logf_("par/metro/take: replay window %u %u %u", g_start_frame, frame, count - g_start_count);
            return;
        }
        int rx = 0, ry = 0;
        for (int i = 0; i < g_count && g_from[i] <= t; ++i) if (t < g_to[i]) { buttons |= (unsigned)g_buttons[i]; if (g_rx[i] || g_ry[i]) { rx = g_rx[i]; ry = g_ry[i]; } }
        set_input(buttons, rx, ry);
    }
}
