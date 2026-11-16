#include <windows.h>
#include <string.h>
#include "par_bench.h"
#pragma comment(linker, "/EXPORT:PhysXParBenchReset=_PhysXParBenchReset")
#pragma comment(linker, "/EXPORT:PhysXParBenchRead=_PhysXParBenchRead")
int g_bench_on;
static ParBenchData g_data;
static CRITICAL_SECTION g_lock;
static int g_initialized;
extern void par_cloth_bench_report(void);

int __cdecl PhysXParBenchReset(void)
{
    // Benchmark caller has joined every scene thread; no physics is in flight.
    if (!g_initialized) { InitializeCriticalSection(&g_lock); g_initialized = 1; }
    memset(&g_data, 0, sizeof(g_data));
    g_data.version = 2; g_data.bytes = sizeof(g_data); g_bench_on = 1;
    return 1;
}
int __cdecl PhysXParBenchRead(ParBenchData* out, unsigned bytes)
{
    if (!g_initialized || !out || bytes != sizeof(g_data)) return 0;
    g_bench_on = 0;
    memcpy(out, &g_data, sizeof(g_data));
    par_cloth_bench_report();
    return 1;
}
void par_bench_phase(int kind, unsigned tasks, unsigned helpers, double wall, double work, double wait, double slowest)
{
    if (!g_bench_on) return;
    EnterCriticalSection(&g_lock);
    ParBenchPhase* p = kind < 5 ? &g_data.cloth[kind] : &g_data.fluid;
    ++p->calls; p->tasks += tasks; p->parallel += helpers > 0;
    if (helpers < 32) ++p->helpers[helpers];
    p->wall_us += wall; p->work_us += work; p->wait_us += wait; p->slowest_us += slowest;
    LeaveCriticalSection(&g_lock);
}
void par_bench_original(int cloth, int reason, double wall)
{
    if (!g_bench_on) return;
    EnterCriticalSection(&g_lock);
    if (cloth) { ++g_data.cloth_original[reason]; g_data.cloth_original_us[reason] += wall; }
    else { ++g_data.fluid_original[reason]; g_data.fluid_original_us[reason] += wall; }
    LeaveCriticalSection(&g_lock);
}
