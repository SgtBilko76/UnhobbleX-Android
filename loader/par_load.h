// Recent call counts weight each measured stage class; serial work is never
// multiplied by the parallel speed-up or replaced with a different mode's cost.
#ifndef PAR_LOAD_H
#define PAR_LOAD_H
static int par_load_estimate(unsigned parallel, unsigned small_calls, unsigned off, unsigned frames,
                             double par_ms, double small_ms, double off_ms, double speedup,
                             double* wall, double* work)
{
    *wall = *work = -1.0;
    if (!frames || (parallel && !(par_ms > 0)) || (small_calls && !(small_ms > 0)) || (off && !(off_ms > 0))) return 0;
    if (!(speedup >= 1)) speedup = 1;
    double serial = small_calls * small_ms + off * off_ms;
    *wall = (parallel * par_ms + serial) / frames;
    *work = (parallel * par_ms * speedup + serial) / frames;
    return *wall >= 0 && *work >= 0;
}
#endif
