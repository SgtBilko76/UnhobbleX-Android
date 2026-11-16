// W1 acceptance counters for the Mode 3 liquid adapter. No Windows, SDK or game headers: the adapter, the
// Linux test suites and the scene-script reader all take their field list from here.
//
// The counters are bookkeeping only. Nothing in the adapter reads them to make a decision.
//
// Export layout (PhysXParLiquidCounters): out[0] = kVersion, out[1] = kFieldCount, out[2 + i] = field i.
// Field order is the ABI: append new scalars at the END of BL2_W1_SCALARS and bump kVersion; never reorder.
// Version 1: fields up to maint_us_max. Version 2 appends reserve_checked_steps, reserve_capped_steps, reserve_soon_free_min.
// Version 3 corrects transfer-kept accounting and appends companion-emitter capacity counters.
// Version 4 appends the pressure prototype: retirement budget, oldest-native fallback, adaptive targets, held slots, kill queue.
// Version 5 adds stage timings; version 6 adds bounded goo interaction counters.
// PhysXParLiquidCounterNames returns the same order as "name:kind,..." where kind is
//   c  cumulative counter (monotonic; use differences over a window)
//   g  gauge (latest value, or a running extreme where the name says so)
//   h  one bucket of a log2 histogram (cumulative sample count)
#ifndef UNHOBBLEX_BL2_LIQUID_W1_H
#define UNHOBBLEX_BL2_LIQUID_W1_H
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace bl2_liquid_w1 {

static const uint32_t kVersion = 7;
static const unsigned kBuckets = 16;                // log2 histogram buckets
static const uint64_t kUnset = 0xffffffffull;       // initial value of "minimum" gauges until a sample exists

#define BL2_W1_SCALARS(X) \
    /* state and configuration */ \
    X(attached,g) X(broken,g) X(upstream_hooks,g) X(budget_hook,g) X(reserve_enabled,g) \
    X(reserve_low,g) X(reserve_high,g) X(reserve_max_evict,g) X(track_resting,g) \
    X(cap,g) X(owner_max,g) X(owner_reserve,g) X(packet_cap,g) X(priority_flag_attach,g) X(priority_flag_after,g) \
    /* pool state, sampled at the end of every sync */ \
    X(free_now,g) X(free_min,g) X(events_last_sync,g) X(frozen_now,g) X(resting_now,g) X(native_live_now,g) \
    X(visible_now,g) X(registered_now,g) \
    /* sync */ \
    X(sync_steps,c) X(sync_free_zero_steps,c) X(native_deletions,c) X(retire_candidates,c) X(retire_clipped,c) \
    X(retired,c) X(frozen_mismatch,c) X(sync_births_max,g) \
    /* adapter hooks */ \
    X(add_calls,c) X(add_requested,c) X(add_admitted,c) X(add_clipped_free,c) X(add_clipped_native,c) \
    X(add_zero_free_calls,c) X(add_errors,c) X(add_broken_calls,c) \
    X(upd_calls,c) X(upd_ids,c) X(upd_dismissed,c) X(upd_forwarded,c) X(remove_calls,c) \
    /* renderer bridge transitions (BridgeStats) */ \
    X(br_births,c) X(br_retired,c) X(br_confirmed,c) X(br_native_deaths,c) X(br_expired,c) X(br_dismissed,c) \
    X(br_dismiss_deferred,c) X(br_evicted,c) X(br_woken,c) X(br_acknowledged,c) \
    /* upstream spawn demand: observed around the emitter transfer functions (needs PXPAR_BL2_W1=1) */ \
    X(xfer_sprite_calls,c) X(xfer_mesh_calls,c) X(xfer_demand,c) X(xfer_removed,c) X(xfer_kept,c) \
    X(xfer_g1_floor,c) X(xfer_full_calls,c) X(xfer_full_demand,c) X(xfer_overcommit_calls,c) \
    X(xfer_mirror_calls,c) X(xfer_probe_errors,c) \
    X(xfer_room_last,g) X(xfer_room_min,g) X(xfer_committed_last,g) X(xfer_cap_last,g) X(xfer_stride_last,g) \
    /* global particle-budget cull, observed (needs PXPAR_BL2_W1=1) */ \
    X(budget_calls,c) X(budget_skipped_calls,c) X(budget_over_calls,c) X(budget_cull_events,c) \
    X(budget_culled_total,c) X(budget_culled_ours,c) X(budget_probe_errors,c) \
    X(budget_value,g) X(budget_total_last,g) X(budget_total_max,g) X(budget_flag4,g) X(budget_global_a,g) \
    X(budget_global_b,g) X(resize_limit,g) \
    /* sync-time reserve maintenance (default off; PXPAR_BL2_RESERVE=1) */ \
    X(reserve_runs,c) X(reserve_evicted,c) X(reserve_short_steps,c) X(reserve_work_max,g) \
    /* wall time in microseconds (needs PXPAR_BL2_W1=1) */ \
    X(sync_us_total,c) X(sync_us_max,g) X(osync_us_total,c) X(osync_us_max,g) X(add_us_total,c) X(add_us_max,g) \
    X(maint_us_total,c) X(maint_us_max,g) \
    /* appended in version 2 (reserve maintenance); the field order of version 1 is unchanged */ \
    X(reserve_checked_steps,c) X(reserve_capped_steps,c) X(reserve_soon_free_min,g) \
    /* version 3: distinguish successful companion-emitter handoff from rejection */ \
    X(xfer_companion_clipped,c) X(xfer_companion_full_calls,c) X(xfer_companion_room_last,g) \
    /* version 4: pressure prototype (PXPAR_BL2_RESERVE=1) */ \
    X(pressure_steps,c) X(target_low_last,g) X(target_high_last,g) X(target_high_max,g) \
    X(room_after_last,g) X(room_after_min,g) X(ceiling,g) X(retire_max,g) X(burst_max,g) X(native_fallback,g) \
    X(retire_budget_last,g) X(retire_budget_max,g) X(retire_eligible_max,g) X(retire_limited_steps,c) \
    X(cull_wanted_steps,c) X(cull_selected,c) X(cull_short_steps,c) \
    X(br_culled,c) X(br_cull_confirmed,c) X(br_held,c) X(br_released,c) X(br_release_timeouts,c) \
    X(flushes,c) X(kill_queue_max,g) X(kill_queue_errors,c) X(kill_hold_all_steps,c) X(upd_stale_kill,c) X(held_now,g) \
    /* version 5: diagnostic stage timings only, enabled by W1 */ \
    X(deletions_us_total,c) X(deletions_us_max,g) X(advance_us_total,c) X(advance_us_max,g) \
    X(samples_us_total,c) X(samples_us_max,g) X(pressure_us_total,c) X(pressure_us_max,g) \
    X(native_update_us_total,c) X(native_update_us_max,g) X(publish_us_total,c) X(publish_us_max,g) \
    X(ack_scan_us_total,c) X(ack_scan_us_max,g) X(xfer_us_total,c) X(xfer_us_max,g) \
    /* version 6: bounded neighbor interactions in the native NPI pool */ \
    X(goo_passes,c) X(goo_checks,c) X(goo_corrected,c) X(goo_limited,c) X(goo_us_total,c) X(goo_us_max,g) \
    /* version 7: the NPI pool's own sync work outside the goo pass, and the adaptive controller */ \
    X(simple_move_us_total,c) X(simple_move_us_max,g) X(simple_scan_us_total,c) X(simple_scan_us_max,g) \
    X(adaptive_us_total,c) X(adaptive_us_max,g)

// Native admissions are queued in the destination emitter's pending count.
// Source removal also happens for successful handoffs, so it cannot measure rejection.
inline uint64_t transfer_kept(uint64_t demand,int pending_before,int pending_after) {
    if (pending_before<0 || pending_after<pending_before) return 0;
    const uint64_t added=(uint64_t)(pending_after-pending_before);
    return added<demand?added:demand;
}

// Log2 histograms, kBuckets buckets each: bucket 0 holds the value 0, bucket b >= 1 holds [2^(b-1), 2^b - 1],
// the last bucket also holds everything larger. births and demand are recorded only for steps where they are
// non-zero, so their quantiles describe "a step with spawns".
#define BL2_W1_HISTOGRAMS(X) X(h_births) X(h_demand) X(h_sync_us) X(h_osync_us) X(h_maint_us)

enum Field : unsigned {
#define X(name, kind) f_##name,
    BL2_W1_SCALARS(X)
#undef X
    f_scalar_count
};
// Histograms follow the scalars, kBuckets fields each.
enum HistBase : unsigned {
#define X(name) hb_##name,
    BL2_W1_HISTOGRAMS(X)
#undef X
    hb_count
};
static const unsigned kHistogramCount = hb_count;
static const unsigned kFieldCount = f_scalar_count + hb_count * kBuckets;
inline unsigned hist_field(HistBase h) { return f_scalar_count + (unsigned)h * kBuckets; }

inline unsigned log2_bucket(uint64_t x) {
    if (!x) return 0;
    unsigned b = 1;
    while (x > 1 && b < kBuckets - 1) { x >>= 1; ++b; }
    return b;
}
// Largest value that falls into bucket b (the last bucket is open-ended; its bound is a lower bound there).
inline uint64_t bucket_upper(unsigned b) { return b == 0 ? 0 : ((uint64_t)1 << b) - 1; }
// Smallest bucket upper bound covering at least fraction q of the samples; 0 when there are no samples.
inline uint64_t hist_quantile_upper(const uint64_t* buckets, double q) {
    uint64_t total = 0; for (unsigned i = 0; i < kBuckets; ++i) total += buckets[i];
    if (!total) return 0;
    uint64_t need = (uint64_t)(q * (double)total); if ((double)need < q * (double)total) ++need; if (!need) need = 1;
    uint64_t seen = 0;
    for (unsigned i = 0; i < kBuckets; ++i) { seen += buckets[i]; if (seen >= need) return bucket_upper(i); }
    return bucket_upper(kBuckets - 1);
}

struct Counters {
    uint64_t v[kFieldCount];
    Counters() { for (unsigned i = 0; i < kFieldCount; ++i) v[i] = 0; v[f_free_min] = kUnset; v[f_xfer_room_min] = kUnset; v[f_reserve_soon_free_min] = kUnset; v[f_room_after_min] = kUnset; }
    void add(Field f, uint64_t n = 1) { v[f] += n; }
    void set(Field f, uint64_t x) { v[f] = x; }
    void raise(Field f, uint64_t x) { if (x > v[f]) v[f] = x; }
    void lower(Field f, uint64_t x) { if (x < v[f]) v[f] = x; }
    void sample(HistBase h, uint64_t x) { ++v[hist_field(h) + log2_bucket(x)]; }
    uint64_t get(Field f) const { return v[f]; }
    const uint64_t* histogram(HistBase h) const { return v + hist_field(h); }
};

inline std::vector<std::string> field_names() {
    std::vector<std::string> n;
#define X(name, kind) n.push_back(#name ":" #kind);
    BL2_W1_SCALARS(X)
#undef X
#define X(name) for (unsigned b = 0; b < kBuckets; ++b) { char s[48]; snprintf(s, sizeof(s), #name "_%02u:h", b); n.push_back(s); }
    BL2_W1_HISTOGRAMS(X)
#undef X
    return n;
}
inline std::string names_csv() {
    std::string out; for (const auto& s : field_names()) { if (!out.empty()) out += ','; out += s; } return out;
}
// Returns kFieldCount + 2 values written, or 0 if the buffer is too small.
inline unsigned pack_export(const Counters& c, uint64_t* out, unsigned capacity) {
    if (!out || capacity < kFieldCount + 2) return 0;
    out[0] = kVersion; out[1] = kFieldCount;
    for (unsigned i = 0; i < kFieldCount; ++i) out[2 + i] = c.v[i];
    return kFieldCount + 2;
}

}  // namespace bl2_liquid_w1
#endif
