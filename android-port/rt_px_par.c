/* rt_px_par.c — parallelises the PhysX 2.8.0 particle-collision stage on Quest.
 *
 * Port of UnhobbleX's loader/par_280.c (MIT, Ville Vuorinen): the same
 * algorithm, but the workers are guest threads of this interpreter
 * (rt_thread_new) instead of Win32 threads, and the record lists live in
 * guest memory (rt_heap_alloc). PhysX 2.x's per-shape routine writes nothing
 * but the particles it is working on, so each collision packet's particle
 * range can be split into index ranges and handed to worker threads — every
 * particle still meets its shapes in the original order, and a packet that
 * runs on one thread behaves exactly like the serial one.
 *
 * The generated wrappers (lift.py DEFER_HOOKS/STAGE_HOOKS) call
 * rt_px_par_pkt for every per-packet processor call (guest 0x212347D0) and
 * bracket the collision stage (0x21234880) with rt_px_par_stage_begin/end.
 *
 * ME_PC_PXPAR=<n>      total threads for the collision stage (physics thread
 *                      + n-1 helpers). Default 4. Set to 1 (or 0) for the old
 *                      serial behaviour.
 * ME_PC_PXPARUNIT=<u>  force the piece size in particle-shape units (testing).
 */
#include "rt.h"
#include <stdlib.h>
#include <string.h>

#define NARGS 13
#define MAX_WORKERS 31
#define REC 10 /* bytes per record: { u32 shape; u16; u16 count@6; u16 first@8 } */

typedef struct PxDef { uint32_t self; uint32_t a[NARGS]; uint32_t local[2]; uint32_t weight; uint64_t dt; } PxDef;
typedef struct PxJob { PxDef *d; unsigned n; volatile uint32_t next; uint32_t fcw; uint32_t mxcsr; } PxJob;

/* The per-packet processor body, emitted by lift.py next to its wrapper. */
extern void (*const rt_px_par_body_fn)(X86Ctx *X86_RESTRICT);

/* Owned by the game's physics thread except the job counter and the workers'
 * FP mode; g_busy guards re-entry (a nested stage queues nothing). */
static PxDef *g_d; static unsigned g_n, g_cap;
static PxDef *g_t; static unsigned g_tcap;
static uint32_t g_arena; static uint32_t g_acap; /* guest memory: narrowed records */
static volatile int g_active, g_quit;
static volatile uint32_t g_busy;
static PxJob *volatile g_job;
static uint32_t g_gen;        /* published under g_m */
static unsigned g_ndone;      /* accumulated under g_m */
static HostMutex *g_m; static HostCond *g_wake, *g_done;
static int g_nw;              /* helper threads started */
static uint32_t g_want;       /* ME_PC_PXPAR: 0 = off */
static unsigned g_unit_override; /* ME_PC_PXPARUNIT */
static int g_env_read;
static uint64_t g_qstart;
static unsigned g_calls_ser, g_calls_busy;
static double g_st_ser_us, g_st_par_us;
static double g_st_work_us, g_st_max_us;
static unsigned g_st_pieces, g_st_units, g_st_helpers, g_st_calls;
static uint64_t g_st_last;

/* Per-fluid cost model: EMA of microseconds per particle-shape unit, keyed by
 * the fluid scene, LRU-16 evicted. Only touched by the thread holding g_busy. */
typedef struct PxCost { uint32_t key; double us; uint32_t stamp; } PxCost;
static PxCost g_cost[16]; static uint32_t g_cost_stamp;
static PxCost *cost_of(uint32_t key)
{
    PxCost *old = &g_cost[0];
    for (int i = 0; i < 16; ++i) {
        if (g_cost[i].key == key) { g_cost[i].stamp = ++g_cost_stamp; return &g_cost[i]; }
        if (g_cost[i].stamp < old->stamp) old = &g_cost[i];
    }
    old->key = key; old->us = 20.0; old->stamp = ++g_cost_stamp;
    return old;
}

/* Particle range [first, first+count) of every record in [b, e): the unit count
 * and the overall [lo, hi) span the pieces are cut from. Guest memory, so the
 * loads go through ld16. */
static unsigned rec_units(uint32_t b, uint32_t e, uint32_t *lo, uint32_t *hi)
{
    unsigned u = 0; *lo = 0xFFFFFFFFu; *hi = 0;
    for (; b < e; b += REC) {
        unsigned cnt = ld16(b + 6), first = ld16(b + 8);
        if (!cnt) continue;
        u += cnt;
        if (first < *lo) *lo = first;
        if (first + cnt > *hi) *hi = first + cnt;
    }
    return u;
}

/* Copy the records whose particle range meets [s, t) into the guest arena,
 * rewriting count/first to the clipped range. Returns the first free slot. */
static uint32_t rec_narrow(uint32_t b, uint32_t e, unsigned s, unsigned t, uint32_t out, unsigned *units)
{
    *units = 0;
    for (; b < e; b += REC) {
        unsigned cnt = ld16(b + 6), first = ld16(b + 8);
        unsigned f = first > s ? first : s, l = first + cnt < t ? first + cnt : t;
        if (!cnt || l <= f) continue;
        memcpy(rt_ptr(out), rt_ptr(b), REC);
        st16(out + 6, (uint16_t)(l - f));
        st16(out + 8, (uint16_t)f);
        out += REC;
        *units += l - f;
    }
    return out;
}

static int cmp_def(const void *pa, const void *pb)
{
    const PxDef *a = pa, *b = pb;
    return a->weight < b->weight ? 1 : a->weight > b->weight ? -1 : 0;
}

static void run_one(RtThread *t, uint32_t local_buf, uint32_t E0, PxDef *d)
{
    X86Ctx *ctx = &t->ctx;
    uint64_t a = host_ticks_ns();
    ctx->ecx = d->self;
    ctx->edx = 0;
    ctx->esp = E0;
    /* a1..a13 at [E0+4 .. E0+0x34], the frame the stage builds for the body */
    st32(E0 + 0x04, d->a[0]);
    st32(E0 + 0x08, d->a[1]);   /* a2: record list */
    st32(E0 + 0x0C, d->a[2]);   /* a3: end of record list */
    st32(E0 + 0x10, d->a[3]);
    st32(E0 + 0x14, d->a[4]);
    st32(E0 + 0x18, d->a[5]);
    st32(E0 + 0x1C, local_buf); /* a7: the stage's stack slot, snapshotted */
    st32(E0 + 0x20, d->a[7]);
    st32(E0 + 0x24, d->a[8]);
    st32(E0 + 0x28, d->a[9]);
    st32(E0 + 0x2C, d->a[10]);
    st32(E0 + 0x30, d->a[11]);
    st32(E0 + 0x34, d->a[12]);
    st32(local_buf, d->local[0]);      /* incoming *a7, as at the call */
    st32(local_buf + 4, d->local[1]);
    rt_px_par_body_fn(ctx);
    d->dt = host_ticks_ns() - a;
}

static void run_loop(RtThread *t, PxJob *j, uint32_t local_buf, uint32_t E0)
{
    for (;;) {
        uint32_t i = __atomic_add_fetch(&j->next, 1u, __ATOMIC_SEQ_CST) - 1u;
        if (i >= j->n) break;
        run_one(t, local_buf, E0, &j->d[i]);
    }
}

static void px_worker(void *arg)
{
    (void)arg;
    RtThread *t = rt_thread_new(4u << 20);
    rt_thread_bind(t);
    rt_thread_set_name(0xFFFFFFFFu, "pxpar");
    uint32_t local_buf = rt_heap_alloc(8, 1);
    const uint32_t E0 = t->ctx.esp;
    uint32_t seen = 0;
    for (;;) {
        host_lock(g_m);
        while (g_gen == seen && !g_quit) host_cond_wait(g_wake, g_m, 0xFFFFFFFFu);
        uint32_t gen = g_gen;
        PxJob *j = g_job;
        host_unlock(g_m);
        if (g_quit) break;
        seen = gen;
        if (j) {
            t->ctx.fcw = j->fcw;   /* same x87/SSE mode as the physics thread */
            t->ctx.mxcsr = j->mxcsr;
            run_loop(t, j, local_buf, E0);
        }
        host_lock(g_m); g_ndone++; host_cond_broadcast(g_done); host_unlock(g_m);
    }
}

static void ensure_pool(int helpers)
{
    while (g_nw < helpers && g_nw < MAX_WORKERS) {
        if (!host_thread_start(px_worker, NULL)) break;
        g_nw++;
    }
}

static void pxpar_env_init(void)
{
    if (g_env_read) return;
    g_env_read = 1;
    const char *m = getenv("ME_PC_PXPAR");
    /* Parallel by default: 4 threads total (the physics thread + 3 helpers). The knob still
       overrides both ways: ME_PC_PXPAR=1 (or 0) forces the old serial staging for diagnostics. */
    g_want = m ? (uint32_t)strtoul(m, NULL, 10) : 4;
    const char *u = getenv("ME_PC_PXPARUNIT");
    g_unit_override = u ? (unsigned)strtoul(u, NULL, 10) : 0;
    g_m = host_mutex_new(); g_wake = host_cond_new(); g_done = host_cond_new();
    if (g_want > 1) rt_log("pxpar: ME_PC_PXPAR=%u — %u helper thread(s)", g_want, g_want - 1);
    else rt_log("pxpar: serial (ME_PC_PXPAR unset or < 2)");
}

/* Per-packet processor wrapper (guest 0x212347D0): queue the work while the
 * collision stage is open, otherwise run the body inline. */
void rt_px_par_pkt(X86Ctx *ctx)
{
    if (!g_active) { rt_px_par_body_fn(ctx); return; }
    if (g_n == g_cap) {
        g_cap = g_cap ? g_cap * 2 : 1024;
        PxDef *nd = (PxDef *)realloc(g_d, sizeof(PxDef) * g_cap);
        if (!nd) { rt_fatal("pxpar: out of memory"); }
        g_d = nd;
    }
    PxDef *d = &g_d[g_n++];
    d->self = ctx->ecx;
    for (int i = 0; i < NARGS; ++i) d->a[i] = ld32(ctx->esp + 4 + 4 * (uint32_t)i);
    uint32_t a7 = d->a[6];
    d->local[0] = ld32(a7); d->local[1] = ld32(a7 + 4); /* the stage reuses this slot */
    unsigned lo, hi;
    d->weight = rec_units(d->a[1], d->a[2], &lo, &hi);
    ctx->esp += 0x38; /* the body's `ret 0x34` consumed the 13 arguments */
}

/* Collision-stage brackets (guest 0x21234880). */
void rt_px_par_stage_begin(void)
{
    pxpar_env_init();
    g_n = 0; g_active = 0;
    g_qstart = host_ticks_ns();
    if (g_want < 2) { g_calls_ser++; return; }
    if (__atomic_exchange_n(&g_busy, 1u, __ATOMIC_SEQ_CST) != 0u) { g_calls_busy++; return; }
    g_active = 1;
}

void rt_px_par_stage_end(void)
{
    uint64_t t0 = host_ticks_ns();
    if (!g_active) {
        g_st_ser_us += (double)(t0 - g_qstart) / 1000.0;
        g_st_calls++;
        uint64_t e = host_ticks_ns();
        if (!g_st_last) g_st_last = e;
        else if (e - g_st_last > 5000000000ull) {
            rt_log("pxpar: last 5 s: %u stage calls, %.0f us/call serial (stage body, queueing)",
                   g_st_calls, g_st_ser_us / (double)g_st_calls);
            g_st_last = e; g_st_ser_us = 0; g_st_calls = 0;
        }
        return;
    }
    g_active = 0;
    uint32_t want = g_want;
    if (want > MAX_WORKERS + 1) want = MAX_WORKERS + 1;
    if (want < 1) want = 1;

    if (g_n) {
        unsigned total = 0;
        for (unsigned i = 0; i < g_n; ++i) total += g_d[i].weight;
        PxCost *cost = cost_of(g_d[0].self);
        double pred_us = (double)total * cost->us, target_us = pred_us / (want * 4.0);
        if (target_us < 100.0) target_us = 100.0;
        unsigned unit = (unsigned)(target_us / cost->us);
        if (unit < 1) unit = 1;
        if (g_unit_override) unit = g_unit_override;

        unsigned nt = 0; uint32_t bytes = 0;
        for (unsigned i = 0; i < g_n; ++i) {
            PxDef *d = &g_d[i];
            unsigned lo, hi, k = 1;
            rec_units(d->a[1], d->a[2], &lo, &hi);
            if (d->weight > unit && hi > lo + 1) {
                k = (d->weight + unit - 1) / unit;
                if (k > hi - lo) k = hi - lo;
                if (k > 64) k = 64;
            }
            d->dt = k; nt += k;
            if (k > 1) bytes += k * (d->a[2] - d->a[1]);
        }

        if (g_tcap < nt) {
            free(g_t);
            g_tcap = nt + nt / 2 + 64;
            g_t = (PxDef *)malloc(sizeof(PxDef) * g_tcap);
            if (!g_t) rt_fatal("pxpar: out of memory");
        }
        int split_ok = 1;
        if (bytes > g_acap) {
            uint32_t need = bytes + bytes / 2 + 4096;
            uint32_t na = g_arena ? rt_heap_realloc(g_arena, need, 0) : rt_heap_alloc(need, 0);
            if (!na) { split_ok = 0; }
            else { g_arena = na; g_acap = need; }
        }

        uint32_t out = g_arena; nt = 0;
        for (unsigned i = 0; i < g_n; ++i) {
            PxDef *d = &g_d[i];
            unsigned k = (unsigned)d->dt;
            d->dt = 0;
            if (k <= 1 || !split_ok) { g_t[nt++] = *d; continue; }
            unsigned lo, hi;
            rec_units(d->a[1], d->a[2], &lo, &hi);
            for (unsigned p = 0; p < k; ++p) {
                unsigned s = lo + (unsigned)((unsigned long long)(hi - lo) * p / k);
                unsigned e = lo + (unsigned)((unsigned long long)(hi - lo) * (p + 1) / k);
                unsigned units;
                uint32_t end = rec_narrow(d->a[1], d->a[2], s, e, out, &units);
                if (end == out) continue;
                PxDef *t = &g_t[nt++];
                *t = *d;
                t->a[1] = out; t->a[2] = end; t->weight = units;
                out = end;
            }
        }

        PxJob j; j.d = g_t; j.n = nt; j.next = 0;
        j.fcw = rt_thread_self()->ctx.fcw;
        j.mxcsr = rt_thread_self()->ctx.mxcsr;
        int helpers = (int)nt - 1;
        if (helpers > (int)want - 1) helpers = (int)want - 1;

        /* The physics thread takes pieces too, but on a private call frame: its
         * own guest stack must not serve as the body's frame base, or the body
         * would grow into the game's live frames below the current esp. */
        static uint32_t phys_E0, phys_local;
        if (!phys_E0) {
            phys_local = rt_heap_alloc(8, 1);
            phys_E0 = rt_heap_alloc((4u << 20) + 64, 0) + (4u << 20);
        }
        RtThread *me = rt_thread_self();
        X86Ctx *pctx = &me->ctx;
        uint32_t saved_esp = pctx->esp;
        pctx->esp = phys_E0;
        run_loop(me, &j, phys_local, phys_E0);
        pctx->esp = saved_esp;

        if (helpers > 0) {
            ensure_pool(helpers);
            if (helpers > g_nw) helpers = g_nw;
            qsort(g_t, nt, sizeof(PxDef), cmp_def);
            host_lock(g_m);
            g_job = &j; g_ndone = 0; g_gen++;
            host_cond_broadcast(g_wake);
            host_unlock(g_m);
            host_lock(g_m);
            while (g_ndone < (unsigned)helpers) host_cond_wait(g_done, g_m, 0xFFFFFFFFu);
            host_unlock(g_m);
        }

        uint64_t t1 = host_ticks_ns();
        g_st_par_us += (double)(t1 - t0) / 1000.0;
        double work_us = 0, mx_us = 0;
        for (unsigned i = 0; i < nt; ++i) {
            double us = (double)g_t[i].dt / 1000.0;
            work_us += us;
            if (us > mx_us) mx_us = us;
        }
        if (total) cost->us = 0.7 * cost->us + 0.3 * (work_us / (double)total);
        g_st_work_us += work_us; g_st_max_us += mx_us;
        g_st_pieces += nt; g_st_units += total; g_st_helpers += (unsigned)helpers;
        g_st_calls++;
        uint64_t e = host_ticks_ns();
        if (!g_st_last) g_st_last = e;
        else if (e - g_st_last > 5000000000ull) {
            rt_log("pxpar: last 5 s: %u stage calls, per call %.0f us serial + %.0f us parallel; "
                   "work %.0f us in %.1f pieces (%.1f units, %.1f helpers), longest piece %.0f us",
                   g_st_calls, g_st_ser_us / (double)g_st_calls, g_st_par_us / (double)g_st_calls,
                   g_st_work_us / (double)g_st_calls, g_st_pieces / (double)g_st_calls,
                   g_st_units / (double)g_st_calls, g_st_helpers / (double)g_st_calls,
                   g_st_max_us / (double)g_st_calls);
            g_st_last = e;
            g_st_ser_us = g_st_par_us = g_st_work_us = g_st_max_us = 0;
            g_st_pieces = g_st_units = g_st_helpers = g_st_calls = 0;
        }
    }
    __atomic_store_n(&g_busy, 0u, __ATOMIC_RELEASE);
}