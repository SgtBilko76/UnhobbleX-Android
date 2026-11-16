// Opt-in per-invocation timing. Inclusive wall duration, never GPU/CPU self time.
#pragma once
#include <windows.h>
enum { PCALL_SIM=1, PCALL_FETCH=2, PCALL_CHECK=3, PCALL_DISPATCH=4,
       PCALL_PACKET=5, PCALL_NATIVE_COLLISION=6, PCALL_CLOTH=7,
       PCALL_FRAME=8, PCALL_NATIVE_DISPATCH=9, PCALL_BYPASS=10,
       PCALL_PACKET_SHAPES=11, PCALL_PACKET_SPLIT=12, PCALL_PACKET_SPLIT_GUARD=13,
       PCALL_SLEEP_LOOKUP=14, PCALL_SLEEP_PREPARE=15, PCALL_SLEEP_FINISH=16 };

// Keep existing reason values readable in older captures.
enum { PCBY_SIZE=1, PCBY_LEGACY_GUARD=2, PCBY_TIMESTEP=3, PCBY_DATA=4,
       PCBY_INDEX=5, PCBY_SHAPE_LIMIT=6, PCBY_SHAPE_LINKS=7,
       PCBY_SCRATCH_ALLOC=8, PCBY_SCRATCH_BUSY=9, PCBY_EMPTY=10 };
// Native collision event c: awake, support-only, mixed, or guarded fallback.
enum { PCOLL_AWAKE=0, PCOLL_SUPPORT=1, PCOLL_MIXED=2, PCOLL_FALLBACK=3 };
enum { PCALL_SCENE_HOOKS=1, PCALL_DISPATCH_HOOK=2, PCALL_PACKET_HOOK=4,
       PCALL_CLOTH_HOOK=8, PCALL_FRAME_HOOK=16 };
extern volatile int g_call_trace_on;
void par_calls_init(void);
void par_calls_register(unsigned mask);
LONGLONG par_call_clock(void);
static __inline LONGLONG par_call_begin(void) { return g_call_trace_on ? par_call_clock() : 0; }
void par_call_end(LONGLONG start,unsigned kind,void* owner,unsigned a,unsigned b,unsigned c);
