// Mode cues are observed once inside the loader, regardless of which hotkey
// path or panel control made the request. Never run audio on a physics thread.
#include "par_ctl.h"
#include "par_sound.h"
#include <mmsystem.h>

static HMODULE g_sound_module;
static int g_sound_last=-1,g_sound_pending=-1,g_sound_muted=0,g_sound_playing=0;
static DWORD g_sound_since;

static void par_sound_poll(DWORD now)
{
    int muted=g_ctl->sound_muted!=0;
    if(muted && !g_sound_muted && g_sound_playing) {
        PlaySoundA(NULL,NULL,0);g_sound_playing=0;
    }
    g_sound_muted=muted;
    if(!g_ctl->hook_ok) {g_sound_last=g_sound_pending=-1;return;}
    int mode=par_ctl_mode_level(g_ctl);
    if(mode==4)mode=0;   // NVIDIA GPU PhysX: fixed at launch, with the CPU hooks off (no cue of its own)
    // Connection and startup are silent. Read both control writes only after
    // they settle, so Off -> Enhanced cannot emit an intermediate Exact cue.
    if(g_sound_last<0 || muted) {g_sound_last=g_sound_pending=mode;g_sound_since=now;return;}
    if(mode!=g_sound_pending) {g_sound_pending=mode;g_sound_since=now;return;}
    if(mode==g_sound_last || (DWORD)(now-g_sound_since)<45)return;
    g_sound_last=mode;
    if(!muted) {
        // A newer cue replaces the earlier one; no queue and no fallback beep.
        // Pro Max (3) shares the Enhanced cue.
        g_sound_playing=PlaySoundA(MAKEINTRESOURCEA(101+(mode<2?mode:2)),g_sound_module,SND_RESOURCE|SND_ASYNC|SND_NODEFAULT)!=0;
    }
}

static DWORD WINAPI sound_thread(LPVOID unused)
{
    for(;;) {Sleep(15);par_sound_poll(GetTickCount());}
    return 0;
}

void par_sound_init(void)
{
    if(!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         (LPCSTR)par_sound_init,&g_sound_module))return;
    HANDLE thread=CreateThread(NULL,64*1024,sound_thread,NULL,0,NULL);
    if(thread) {CloseHandle(thread);g_ctl->sound_schema=1;}
}
