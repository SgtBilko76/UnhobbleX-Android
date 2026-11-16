// Pressure-responsive Mode 3 slot supply (default off together with reserve maintenance). SDK-free.
//
// Why a controller instead of a fixed band (Windows round 2, WINDOWS_ROUND2_REVIEW.md):
//  * The game stops accepting births when the companion emitter reaches its ceiling (owner[0x44], 60000 rows), not when
//    the renderer's 61000 slots are used up. The usable room is therefore  free - max(0, spare - held)  with
//    spare = capacity - ceiling, not the free-list size.
//  * Retiring a blob frees nothing; only evicting a Resting blob (or deleting a native particle) does. Under sustained
//    fire the pool filled with native-live particles faster than 256 retirements per sync could settle them, so the
//    reserve had no victims. The retirement budget now follows the shortfall, the births per sync and the backlog of
//    eligible blobs, and is bounded by retire_max.
//  * Every supply path has a delay: a retirement becomes a victim one sync later (native deletion is confirmed at the
//    next sync), a native-fallback deletion is freed one sync later. The planner counts that in-flight supply, so it does
//    not over-order, and keeps room for the births expected before it arrives.
//  * When nothing settled can be supplied in time, the oldest native particles are deleted (bounded per sync, never
//    younger than native_min_age) so fresh shots replace older ones instead of being dropped.
//
// Call order inside one sync step:  begin() -> evict() -> [observe, select candidates] -> retire_budget() ->
// [retire] -> cull_wanted() -> [Bridge::select_oldest_live and queue the native deletions].
#ifndef UNHOBBLEX_BL2_LIQUID_PRESSURE_H
#define UNHOBBLEX_BL2_LIQUID_PRESSURE_H
#include "bl2_liquid_reserve.h"
#include <algorithm>

namespace bl2_liquid_pressure {

using bl2_liquid_reserve::Config;
using bl2_liquid_reserve::Step;
using bl2_liquid_renderer::Bridge;

static const unsigned kEvictHard = 4096;       // most victims one sync may evict when the target is raised
static const unsigned kBuckets = 32;           // one-second buckets of demand history: the peak is remembered for 32 s

struct Inputs {
    uint32_t capacity = 0;     // allocated renderer slots
    uint32_t ceiling = 0;      // companion-emitter ceiling (owner[0x44]); 0 means "same as capacity"
    uint64_t births = 0;       // particles admitted since the previous sync
    uint64_t demand = 0;       // upstream demand since the previous sync (needs the W1 hooks), else 0
    uint64_t clipped = 0;      // births the adapter refused (free-list clip) since the previous sync
    double dt = 1.0 / 60;      // seconds since the previous sync
};

class Controller {
    Config cfg;
    uint32_t spare = 0;
    uint32_t buckets[kBuckets] = {};
    unsigned bucket_pos = 0;
    uint32_t bucket_max = 0;
    double bucket_time = 0;
    double ema = 0;
    double dt = 1.0 / 60;
    unsigned low_t = 0, high_t = 0, evict_cap = 0;
    long long room_after = 0;
    uint32_t peak_now = 0;
public:
    explicit Controller(const Config& c) : cfg(c), low_t(c.low), high_t(c.high), evict_cap(c.max_evict) {}
    const Config& config() const { return cfg; }
    unsigned retirable_live(const Bridge& bridge) const {
        const unsigned live=bridge.live_count()-bridge.culling_count();
        return live>cfg.active_min?live-cfg.active_min:0;
    }

    // Usable room for the next frame's births: the free slots minus the part of the allocation spare that the companion
    // ceiling hides from the game. Held slots are not free, but the engine has already released their ownership, so
    // they take the place of that much of the spare.
    static long long room_of(long long free_slots, long long held, long long spare_slots) {
        const long long hidden = spare_slots > held ? spare_slots - held : 0;
        return free_slots - hidden;
    }

    // Start of a sync, after deletions() and advance_resting(): update the demand estimate and the targets.
    void begin(const Bridge& bridge, const Inputs& in) {
        const uint32_t ceiling = in.ceiling && in.ceiling < in.capacity ? in.ceiling : in.capacity;
        spare = in.capacity - ceiling;
        // What the emitters wanted: admitted plus refused by the adapter, or the upstream demand when the W1 hooks report it.
        const uint64_t observed = std::max(in.births + in.clipped, in.demand);
        dt = in.dt > 0 && in.dt < 1.0 ? in.dt : 1.0 / 60;
        bucket_max = std::max(bucket_max, (uint32_t)std::min<uint64_t>(observed, 0xffffffffu));
        bucket_time += dt;
        if (bucket_time >= 1.0) { buckets[bucket_pos++ % kBuckets] = bucket_max; bucket_max = 0; bucket_time -= 1.0; }
        peak_now = std::max(bucket_max, *std::max_element(buckets, buckets + kBuckets));
        ema += ((double)observed - ema) / 8.0;
        const double want_high = std::max<double>((double)cfg.high, 2.0 * peak_now + 2.0 * ema);
        high_t = (unsigned)std::min<double>(std::max<double>(want_high, cfg.high), cfg.burst_max);
        const double want_low = std::max<double>(cfg.low, (double)peak_now + std::ceil(ema));
        low_t = (unsigned)std::min<double>(want_low, (double)(high_t - 1));
        if (low_t < 1) low_t = 1;
        evict_cap = std::max(cfg.max_evict, std::min(high_t, kEvictHard));
        (void)bridge;
    }

    // Evict the oldest Resting blobs when the usable room (counting slots queued for release this step) is under the
    // low target. Same transaction as the fixed band: Resting -> Dying, released by this step's original sync.
    Step evict(Bridge& bridge) {
        Config c = cfg; c.low = low_t; c.high = high_t; c.max_evict = evict_cap;
        const long long hidden = spare > bridge.held_count() ? (long long)spare - bridge.held_count() : 0;
        if (cfg.spread_seconds > 0) {
            // A share of the refill per sync: thousands of blobs evicted in one sync remove whole puddles in one frame
            // (Mode 3 -> Pro Max, where adaptive hands a full pool to this controller). The births expected over the next
            // two syncs still get their room at once.
            const long long soon = std::max<long long>(0, (long long)bridge.free_count() + bridge.pending_engine_deletes() - hidden);
            const long long births = 2 * (long long)std::ceil(ema) - soon;
            const long long share = (long long)std::ceil((double)std::max<long long>(0, (long long)high_t - soon) * std::min(1.0, dt / cfg.spread_seconds));
            c.max_evict = (unsigned)std::max<long long>(1, std::min<long long>(evict_cap, std::max(births, share)));
        }
        const Step s = bl2_liquid_reserve::maintain(bridge, c, (int)-hidden);
        room_after = room_of((long long)bridge.free_count() + bridge.pending_engine_deletes(), bridge.held_count(), spare);
        return s;
    }

    // Settled blobs to retire this sync (at most `eligible`). Follows the shortfall to the high target that eviction
    // could not cover, minus what is already in flight, plus the births expected per sync; drains a backlog over about
    // eight syncs while the pool is under pressure. Never below retire_floor (the old cap of 256), never above retire_max.
    unsigned retire_budget(const Bridge& bridge, unsigned eligible) const {
        const long long room = std::max<long long>(room_after, 0);
        const bool pressure = room < (long long)high_t;
        const long long shortfall = room < (long long)high_t ? (long long)high_t - room : 0;
        const long long in_flight = (long long)bridge.retiring_count() + bridge.culling_count();
        const long long net = std::max<long long>(0, shortfall - in_flight);
        long long budget = cfg.retire_floor;
        budget = std::max<long long>(budget, (long long)std::ceil(1.25 * ema) + (pressure ? net : 0));
        if (pressure) budget = std::max<long long>(budget, (eligible + 7) / 8);
        budget = std::min<long long>(budget, cfg.retire_max);
        if(cfg.active_min) budget=std::min<long long>(budget,retirable_live(bridge));
        return (unsigned)std::min<long long>(budget, eligible);
    }

    // Native particles to delete this sync because no settled victim can arrive in time. Call after the retirements
    // of this sync have been applied to the bridge. In-flight supply (Resting blobs left, Retiring blobs, earlier
    // deletions) arrives by the next sync and counts against the need; the births expected meanwhile are added to it.
    unsigned cull_wanted(const Bridge& bridge) const {
        if (!cfg.native_fallback) return 0;
        const long long room = std::max<long long>(room_after, 0);
        const long long expected_births = (long long)std::ceil(ema);
        const long long deficit = (long long)low_t + expected_births - room;
        const long long supply = std::min<long long>((long long)bridge.resting_count() + bridge.retiring_count() + bridge.culling_count(), evict_cap);
        const long long need = deficit - supply;
        const unsigned live=bridge.live_count()-bridge.culling_count();
        const unsigned excess=cfg.active_max && live>cfg.active_max?live-cfg.active_max:0;
        unsigned wanted=(unsigned)std::min<long long>(std::max<long long>(need,excess),cfg.native_max);
        if(cfg.active_min) wanted=std::min(wanted,retirable_live(bridge));
        return wanted;
    }

    unsigned low_target() const { return low_t; }
    unsigned high_target() const { return high_t; }
    unsigned evict_limit() const { return evict_cap; }
    long long room() const { return room_after; }
    uint32_t peak() const { return peak_now; }
    double births_ema() const { return ema; }
    uint32_t spare_slots() const { return spare; }
};

// Everything one sync decides about slot supply, in the order the adapter runs it. The caller has already done the
// native deletions and advance_resting() and passes the Live, not-being-culled samples. retire_one(native_id) must do
// the caller's part of a retirement (bridge.retire with the particle's row, store.retire). The returned natives are the
// particles whose NX_FP_DELETE the caller must queue (retired first, then the oldest-native fallback).
struct StepResult {
    Step evict;
    uint64_t evict_ticks = 0;     // clock() units spent in the eviction decision (0 without a clock)
    unsigned eligible = 0, budget = 0, retired = 0, cull_wanted = 0, culled = 0;
    std::vector<uint32_t> retire_natives, cull_natives;
};
template <class StoreT, class RetireFn, class ClockFn>
StepResult step(Bridge& bridge, StoreT& store, Controller& ctl, const std::vector<settled_liquid::Sample>& samples,
                float dt, bool retirement_enabled, RetireFn retire_one, ClockFn clock) {
    StepResult r;
    const uint64_t t0 = clock();
    r.evict = ctl.evict(bridge);
    r.evict_ticks = clock() - t0;
    std::vector<uint32_t> candidates = store.observe(samples, dt, retirement_enabled);
    r.eligible = (unsigned)candidates.size();
    r.budget = ctl.retire_budget(bridge, r.eligible);
    if (candidates.size() > r.budget) candidates.resize(r.budget);
    for (uint32_t id : candidates) { retire_one(id); r.retire_natives.push_back(id); }
    r.retired = (unsigned)candidates.size();
    r.cull_wanted = ctl.cull_wanted(bridge);
    if (r.cull_wanted)
        r.culled = bridge.select_oldest_live(r.cull_wanted, ctl.config().native_min_age_ms / 1000.0, r.cull_natives);
    return r;
}
template <class StoreT, class RetireFn>
StepResult step(Bridge& bridge, StoreT& store, Controller& ctl, const std::vector<settled_liquid::Sample>& samples,
                float dt, bool retirement_enabled, RetireFn retire_one) {
    return step(bridge, store, ctl, samples, dt, retirement_enabled, retire_one, []() -> uint64_t { return 0; });
}

}  // namespace bl2_liquid_pressure
#endif
