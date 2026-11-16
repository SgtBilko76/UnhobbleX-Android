// par_283_tri.c - skips particle-triangle tests of Metro: Last Light's PhysX 2.8.3.43 core that cannot have an effect, with the original's exact result.
//
// Per (cell, mesh) the collision stage gets the triangles near the cell from the mesh's tree (the query cached in par.c), then the loop 0x180DB0 runs, for every
// particle of the cell and every one of those triangles in order, the test 0x180660 (call at 0x180ECD; cdecl, 14 arguments, `add esp,38h` after it):
//   1-6  outputs: locals of the loop (contact point / normal / distance ...)          7  the particle's 128-byte record (its position at +0)
//   8    the record's +10h (the position it moves to)                                  9  vertex 0;  10, 11  edge 1, edge 2 (vertex 1 / 2 minus vertex 0)
//   12   the loop's "contact already found" byte                                       13, 14  two radii (the loop's own float arguments; squared inside)
// The test is a closed-form closest-point computation with no calls and no memory other than these; it returns flags (4 contact, 0x10 proximity, 8 ...) and the
// loop reads the outputs only after a test that returned the matching flag. A test that returns 0 and leaves the six outputs unchanged is the same as no test.
// A triangle whose bounding box is more than TRI_MARGIN x the larger radius from the box of the particle's move (+0 -> +10h) on some axis is skipped (it
// returns 0 here); the record's +0 / +10h do not change inside the loop, so the box holds for the whole cell.
//
// With NaN, or radii that are not positive and finite, nothing is skipped; in mode Off every test runs. On with the hook (par_notriskip.txt or
// PXPAR_NOTRISKIP=1 keeps every test). par_tricheck.txt (PXPAR_TRICHECK=1): every test runs, and the ones that would be skipped are checked for a nonzero
// result or any change of the six outputs; logged, must stay 0. par_tristat.txt (PXPAR_TRISTAT=1): every test runs, classified by distance.
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <xmmintrin.h>
#include "par_ctl.h"

extern void logf_(const char* fmt, ...);

#define LT_SITE   0x180ECD
#define LT_TEST   0x180660
#define LT_NB     6                        // gap classes in radii: < 1, 1-2, 2-3, 3-4, 4-8, > 8
#define LT_FRAME  0x80                     // the outputs lie within this many bytes of the loop's frame
static const double g_hi[LT_NB] = { 1, 2, 3, 4, 8, 1e30 };
static double g_margin = 3.0;

typedef unsigned (__cdecl *test_fn)(void*, void*, void*, void*, void*, void*, const float*, const float*, const float*, const float*, const float*,
                                    unsigned, const float*, const float*);
static test_fn g_test;
static int g_mode;                         // 1 skip, 2 check, 3 statistics

#define LT_MB     5                        // statistics: how far the particle moves this step, in radii: < 0.02, 0.02-0.1, 0.1-0.5, 0.5-2, > 2
static const float g_mhi[LT_MB] = { 0.02f, 0.1f, 0.5f, 2.0f, 1e30f };
typedef struct Stat { unsigned long long tests, n[LT_NB], effect[LT_NB], skipped, bad, nor, mt[LT_MB], me[LT_MB], mp[LT_MB], pad[3]; } Stat;   // 256 bytes: one slot per thread, cache-line aligned
static __declspec(thread) const float* t_last_rec;
#define LT_SLOTS 64
static __declspec(align(64)) Stat g_stat[LT_SLOTS]; static volatile LONG g_nslot; static __declspec(thread) int t_slot = -1;
static volatile LONG g_log_lock; static DWORD g_last_log;
static Stat* my_stat(void) { if (t_slot < 0) { LONG i = InterlockedIncrement(&g_nslot) - 1; t_slot = i < LT_SLOTS ? (int)i : LT_SLOTS - 1; } return &g_stat[t_slot]; }

void par_283_tri_report(void)
{
    if (!g_mode) return;
    Stat s; memset(&s, 0, sizeof(s)); int n = g_nslot > LT_SLOTS ? LT_SLOTS : g_nslot;
    for (int i = 0; i < n; ++i) {
        const unsigned long long* a = (const unsigned long long*)&g_stat[i]; unsigned long long* b = (unsigned long long*)&s;
        for (unsigned k = 0; k < sizeof(Stat) / 8; ++k) b[k] += a[k];
    }
    if (!s.tests) return;
    double T = (double)s.tests;
    if (g_mode == 1) { logf_("par/tri: %llu triangle tests, %.1f%% skipped (beyond %.1f radii)", s.tests, 100.0 * s.skipped / T, g_margin); return; }
    if (g_mode == 2) {
        logf_("par/tri: check: %llu triangle tests, %.1f%% would be skipped (beyond %.1f radii), %llu of those had an effect", s.tests, 100.0 * s.skipped / T, g_margin, s.bad);
        return;
    }
    logf_("par/tri: %llu triangle tests (no usable radius: %llu); gap < 1r %.1f%% (%llu with an effect), 1-2r %.1f%% (%llu), 2-3r %.1f%% (%llu), 3-4r %.1f%% (%llu), "
          "4-8r %.1f%% (%llu), > 8r %.1f%% (%llu)", s.tests, s.nor, 100.0 * s.n[0] / T, s.effect[0], 100.0 * s.n[1] / T, s.effect[1], 100.0 * s.n[2] / T, s.effect[2],
          100.0 * s.n[3] / T, s.effect[3], 100.0 * s.n[4] / T, s.effect[4], 100.0 * s.n[5] / T, s.effect[5]);
    unsigned long long P = 0; for (int c = 0; c < LT_MB; ++c) P += s.mp[c];
    logf_("par/tri: by the particle's move this step (radii): < 0.02: %.1f%% of particle visits, %.1f%% of tests (%llu with an effect); 0.02-0.1: %.1f%%, %.1f%% (%llu); "
          "0.1-0.5: %.1f%%, %.1f%% (%llu); 0.5-2: %.1f%%, %.1f%% (%llu); > 2: %.1f%%, %.1f%% (%llu); %llu visits",
          P ? 100.0 * s.mp[0] / P : 0, 100.0 * s.mt[0] / T, s.me[0], P ? 100.0 * s.mp[1] / P : 0, 100.0 * s.mt[1] / T, s.me[1], P ? 100.0 * s.mp[2] / P : 0, 100.0 * s.mt[2] / T, s.me[2],
          P ? 100.0 * s.mp[3] / P : 0, 100.0 * s.mt[3] / T, s.me[3], P ? 100.0 * s.mp[4] / P : 0, 100.0 * s.mt[4] / T, s.me[4], P);
}
static void maybe_report(void)
{
    DWORD now = GetTickCount(), every = g_mode == 1 ? 30000u : 5000u;
    if (now - g_last_log > every && InterlockedCompareExchange(&g_log_lock, 1, 0) == 0) {
        if (now - g_last_log > every) { g_last_log = now; par_283_tri_report(); }
        InterlockedExchange(&g_log_lock, 0);
    }
}

// largest per-axis separation between the triangle's box and the box of the particle's move; -1 with NaN
static float tri_gap(const float* p0, const float* p1, const float* v0, const float* e1, const float* e2)
{
    float g = 0;
    for (int k = 0; k < 3; ++k) {
        float a = v0[k], b = v0[k] + e1[k], c = v0[k] + e2[k];
        float tlo = a < b ? a : b; if (c < tlo) tlo = c;
        float thi = a < b ? b : a; if (c > thi) thi = c;
        float mlo = p0[k] < p1[k] ? p0[k] : p1[k], mhi = p0[k] < p1[k] ? p1[k] : p0[k];
        float d1 = tlo - mhi, d2 = mlo - thi;
        if (!(d1 == d1) || !(d2 == d2)) return -1;
        if (d1 > g) g = d1; if (d2 > g) g = d2;
    }
    return g;
}

// The shipped decision (skip and check modes): SSE, no per-axis NaN branches. Any NaN or infinity among the inputs keeps the test
// (their sum is then NaN); otherwise a lane whose separation exceeds margin x radius skips it.
static __m128 load3(const float* p) { return _mm_setr_ps(p[0], p[1], p[2], 0.0f); }
static float g_margin_f = 3.0f;
static int tri_far(const float* rec, const float* p1, const float* v0, const float* e1, const float* e2, const float* ra, const float* rb)
{
    float r = fabsf(*ra) > fabsf(*rb) ? fabsf(*ra) : fabsf(*rb);
    if (!(r > 0 && r < 1e30f)) return 0;
    __m128 a = load3(v0), u = load3(e1), w = load3(e2), p = load3(rec), q = load3(p1);
    __m128 all = _mm_add_ps(_mm_add_ps(_mm_add_ps(a, u), _mm_add_ps(w, p)), q);
    if (_mm_movemask_ps(_mm_cmpunord_ps(all, all)) & 7) return 0;
    __m128 b = _mm_add_ps(a, u), c = _mm_add_ps(a, w);
    __m128 tlo = _mm_min_ps(a, _mm_min_ps(b, c)), thi = _mm_max_ps(a, _mm_max_ps(b, c));
    __m128 mlo = _mm_min_ps(p, q), mhi = _mm_max_ps(p, q);
    __m128 d = _mm_max_ps(_mm_sub_ps(tlo, mhi), _mm_sub_ps(mlo, thi));
    return (_mm_movemask_ps(_mm_cmpgt_ps(d, _mm_set1_ps(g_margin_f * r))) & 7) != 0;
}

// Skip mode: the call site calls this thunk with the test's own 14 arguments. A far triangle returns 0 here; any other test jumps
// to the original with the caller's stack as it is (cdecl: the caller pops the arguments), so nothing is copied.
static int __cdecl tri_skip(void* const* a)
{
    if (!g_ctl->enabled) return 0;
    Stat* st = my_stat(); st->tests++;
    if (tri_far((const float*)a[6], (const float*)a[7], (const float*)a[8], (const float*)a[9], (const float*)a[10], (const float*)a[12], (const float*)a[13])) {
        st->skipped++; return 1;
    }
    if (!(st->tests & 0xFFFFF)) maybe_report();
    return 0;
}
static __declspec(naked) void tri_thunk(void)
{
    __asm {
        lea eax, [esp + 4]
        push eax
        call tri_skip
        add esp, 4
        test eax, eax
        jnz far_tri
        jmp dword ptr [g_test]
    far_tri:
        xor eax, eax
        ret
    }
}

static unsigned __cdecl tri_test(void* o1, void* o2, void* o3, void* o4, void* o5, void* o6, const float* rec, const float* p1, const float* v0,
                                 const float* e1, const float* e2, unsigned found, const float* ra, const float* rb)
{
    if (!g_ctl->enabled) return g_test(o1, o2, o3, o4, o5, o6, rec, p1, v0, e1, e2, found, ra, rb);
    Stat* st = my_stat(); st->tests++;
    float r = fabsf(*ra) > fabsf(*rb) ? fabsf(*ra) : fabsf(*rb);
    int usable = r > 0 && r < 1e30f;
    float gap = usable ? tri_gap(rec, p1, v0, e1, e2) : -1;
    int would_skip = tri_far(rec, p1, v0, e1, e2, ra, rb);                // check mode verifies the decision skip mode uses
    // the outputs are locals of one frame: compare that stretch of the frame around the call
    unsigned char* lo = (unsigned char*)o1; unsigned char* hi = (unsigned char*)o1;
    void* outs[6] = { o1, o2, o3, o4, o5, o6 };
    for (int i = 1; i < 6; ++i) { if ((unsigned char*)outs[i] < lo) lo = (unsigned char*)outs[i]; if ((unsigned char*)outs[i] > hi) hi = (unsigned char*)outs[i]; }
    hi += 12;
    unsigned char before[LT_FRAME]; size_t len = (size_t)(hi - lo); if (len > LT_FRAME) len = LT_FRAME;
    memcpy(before, lo, len);
    unsigned ret = g_test(o1, o2, o3, o4, o5, o6, rec, p1, v0, e1, e2, found, ra, rb);
    int effect = ret != 0 || memcmp(before, lo, len) != 0;
    if (g_mode == 2) { if (would_skip) { st->skipped++; if (effect) st->bad++; } }
    else if (!usable || gap < 0) st->nor++;
    else {
        int c = 0; while (c < LT_NB - 1 && gap >= g_hi[c] * r) ++c; st->n[c]++; if (effect) st->effect[c]++;
        float dx = p1[0] - rec[0], dy = p1[1] - rec[1], dz = p1[2] - rec[2], mv = sqrtf(dx * dx + dy * dy + dz * dz) / r;
        int k = 0; while (k < LT_MB - 1 && !(mv < g_mhi[k])) ++k;
        st->mt[k]++; if (effect) st->me[k]++;
        if (rec != t_last_rec) { st->mp[k]++; t_last_rec = rec; }       // a new particle (or mesh) visit
    }
    maybe_report();
    return ret;
}

void par_283_tri_install(unsigned char* base, const char* dir)
{
    char p[MAX_PATH * 2], b[16];
    if (GetEnvironmentVariableA("PXPAR_TRIMARGIN", b, sizeof(b)) > 0) { double m = atof(b); if (m >= 1.0 && m < 100.0) g_margin = m; }
    g_margin_f = (float)g_margin;
    wsprintfA(p, "%spar_tristat.txt", dir);
    if (GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES || GetEnvironmentVariableA("PXPAR_TRISTAT", NULL, 0) > 0) g_mode = 3;
    wsprintfA(p, "%spar_tricheck.txt", dir);
    if (!g_mode && (GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES || GetEnvironmentVariableA("PXPAR_TRICHECK", NULL, 0) > 0)) g_mode = 2;
    wsprintfA(p, "%spar_notriskip.txt", dir);
    if (!g_mode && GetFileAttributesA(p) == INVALID_FILE_ATTRIBUTES && GetEnvironmentVariableA("PXPAR_NOTRISKIP", NULL, 0) == 0) g_mode = 1;
    if (!g_mode) { logf_("par/tri: par_notriskip.txt present - every triangle test runs"); return; }
    // the call, the test's prologue (sub esp,3Ch / mov eax,[esp+70h] / fld [eax]) and the caller's cleanup (mov ecx,eax / add esp,38h)
    static const unsigned char test_sig[] = { 0x83, 0xEC, 0x3C, 0x8B, 0x44, 0x24, 0x70, 0xD9, 0x00 };
    static const unsigned char after_sig[] = { 0x8B, 0xC8, 0x83, 0xC4, 0x38 };
    unsigned char* s = base + LT_SITE;
    if (s[0] != 0xE8 || s + 5 + *(const int*)(s + 1) != base + LT_TEST || memcmp(base + LT_TEST, test_sig, sizeof(test_sig)) || memcmp(s + 5, after_sig, sizeof(after_sig))) {
        logf_("par/tri: triangle test signature mismatch - unchanged"); g_mode = 0; return;
    }
    g_test = (test_fn)(base + LT_TEST);
    DWORD old; VirtualProtect(s, 5, PAGE_EXECUTE_READWRITE, &old); *(int*)(s + 1) = (int)((unsigned char*)(g_mode == 1 ? (void*)tri_thunk : (void*)tri_test) - (s + 5)); VirtualProtect(s, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), s, 5);
    logf_("par/tri: %s (margin %.1f radii)", g_mode == 1 ? "particle-triangle tests that cannot reach are skipped" : g_mode == 2 ? "CHECK mode: every test runs, "
          "the ones that would be skipped are checked for any effect" : "statistics (par_tristat.txt)", g_margin);
}
