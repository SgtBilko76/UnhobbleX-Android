// Optional console benchmark diagnostics. Reset/read only between scene steps.
// Separate from ParCtl: adding diagnostics never changes the UI mapping ABI.
#ifndef PAR_BENCH_H
#define PAR_BENCH_H
typedef struct ParBenchPhase {
    unsigned calls, tasks, parallel;
    unsigned helpers[32];
    double wall_us, work_us, wait_us, slowest_us;
} ParBenchPhase;
typedef struct ParBenchData {
    unsigned version, bytes;
    unsigned cloth_original[5]; // disabled, single (<2 cloths), busy, unsupported size, below the work threshold
    double cloth_original_us[5];
    unsigned fluid_original[3]; // disabled/empty, below threshold, busy
    double fluid_original_us[3];
    ParBenchPhase cloth[5], fluid;
} ParBenchData;
typedef int (__cdecl *ParBenchResetFn)(void);
typedef int (__cdecl *ParBenchReadFn)(ParBenchData*, unsigned);
#ifdef __cplusplus
extern "C" {
#endif
extern int g_bench_on;
void par_bench_phase(int kind, unsigned tasks, unsigned helpers, double wall, double work, double wait, double slowest);
void par_bench_original(int cloth, int reason, double wall);
#ifdef __cplusplus
}
#endif
#endif
