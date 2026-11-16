// Sync-time reserve maintenance for the Mode 3 liquid pool (FINDINGS.md section 3). Default OFF.
//
// The game drops newborns at the capacity gate (G1) before the adapter's add hook runs, so the slots must already be
// free when the next frame's emitters run. maintain() therefore runs inside the adapter's sync hook, after the
// native deletions and the resting-lifetime countdown and before publish(): it turns the oldest Resting blobs into
// ordinary engine deletions (Resting -> Dying, the same transition as lifetime expiry) so that the original sync of
// this very step releases their ownership and acknowledge_engine_deletes() returns the slots to the free list.
//
// SDK-free: the adapter, the Linux suites and the MSVC build all use this one definition.
#ifndef UNHOBBLEX_BL2_LIQUID_RESERVE_H
#define UNHOBBLEX_BL2_LIQUID_RESERVE_H
#include "bl2_liquid_renderer.h"
#include <cstdlib>
#include <string>

namespace bl2_liquid_reserve {

struct Config {
    bool enabled = false;
    unsigned low = 2048;         // evict when free + queued-for-release slots fall below this
    unsigned high = 4096;        // ... and stop once they reach this (hysteresis)
    unsigned max_evict = 2048;   // victims per sync step, bounds the engine-side work of one step
    // Pressure prototype (bl2_liquid_pressure.h); the fixed-band maintain() below ignores these.
    unsigned retire_floor = 256;       // settled blobs retired per sync even without pressure (the cap before this prototype)
    unsigned retire_max = 4096;        // hard cap on settled blobs retired per sync under pressure
    unsigned burst_max = 8192;         // cap on the adaptive reserve target
    bool native_fallback = true;       // delete the oldest native particles when no settled victim can be supplied in time
    unsigned native_max = 1024;        // native particles deleted per sync by the fallback
    unsigned native_min_age_ms = 500;  // never delete a native particle younger than this
    unsigned active_min = 0;          // protect this many unmarked Live particles from retirement/culling
    unsigned active_max = 0;          // optional soft active ceiling (0 disables); excess uses native fallback
    double spread_seconds = 0;        // >0: the pressure controller refills over about this long, not in one sync
};

struct Parsed { Config config; std::string warnings; };

// Environment switches (read once, when the adapter installs):
//   PXPAR_BL2_RESERVE=1            enable; any other value leaves it off
//   PXPAR_BL2_RESERVE_LOW=<n>      default 2048     1..65535
//   PXPAR_BL2_RESERVE_HIGH=<n>     default 4096     1..65535
//   PXPAR_BL2_RESERVE_MAX_EVICT=<n> default 2048    1..65535
//   PXPAR_BL2_RETIRE_MAX=<n>       default 4096     1..65535  (values under the 256 floor are raised to it)
//   PXPAR_BL2_BURST_MAX=<n>        default 8192     1..65535  (cap on the adaptive reserve)
//   PXPAR_BL2_NATIVE_FALLBACK=0|1  default 1        oldest-native fallback
//   PXPAR_BL2_NATIVE_MAX=<n>       default 1024     1..65535
//   PXPAR_BL2_NATIVE_MIN_AGE_MS=<n> default 500     1..65535
// lookup(name) returns the value or nullptr when unset. Spaces and tabs around a value are ignored (cmd's
// "set NAME=1 & command" stores "1 "). A malformed value keeps the default and adds a warning.
inline std::string trimmed(const char* text) {
    std::string s = text ? text : "";
    const size_t first = s.find_first_not_of(" \t"), last = s.find_last_not_of(" \t");
    return first == std::string::npos ? std::string() : s.substr(first, last - first + 1);
}
template <class Lookup>
Parsed parse(Lookup lookup) {
    Parsed out;
    auto number = [&](const char* name, unsigned& target) {
        const std::string text = trimmed(lookup(name));
        if (text.empty()) return;
        char* end = nullptr; unsigned long v = std::strtoul(text.c_str(), &end, 10);
        if (text[0] < '0' || text[0] > '9' || *end || v < 1 || v > 65535) {
            out.warnings += std::string(out.warnings.empty() ? "" : "; ") + name + "=" + text + " ignored (need 1..65535)";
            return;
        }
        target = (unsigned)v;
    };
    const std::string on = trimmed(lookup("PXPAR_BL2_RESERVE"));
    if (!on.empty()) {
        if (on == "1") out.config.enabled = true;
        else out.warnings += "PXPAR_BL2_RESERVE=" + on + " ignored (only 1 enables it)";
    }
    number("PXPAR_BL2_RESERVE_LOW", out.config.low);
    number("PXPAR_BL2_RESERVE_HIGH", out.config.high);
    number("PXPAR_BL2_RESERVE_MAX_EVICT", out.config.max_evict);
    number("PXPAR_BL2_RETIRE_MAX", out.config.retire_max);
    number("PXPAR_BL2_BURST_MAX", out.config.burst_max);
    number("PXPAR_BL2_NATIVE_MAX", out.config.native_max);
    number("PXPAR_BL2_NATIVE_MIN_AGE_MS", out.config.native_min_age_ms);
    auto active_number = [&](const char* name,unsigned& target) {
        const std::string text=trimmed(lookup(name));
        if(text=="0") target=0; else number(name,target);
    };
    active_number("PXPAR_BL2_ACTIVE_MIN",out.config.active_min);
    active_number("PXPAR_BL2_ACTIVE_MAX",out.config.active_max);
    const std::string fallback = trimmed(lookup("PXPAR_BL2_NATIVE_FALLBACK"));
    if (!fallback.empty()) {
        if (fallback == "0") out.config.native_fallback = false;
        else if (fallback == "1") out.config.native_fallback = true;
        else out.warnings += std::string(out.warnings.empty() ? "" : "; ") + "PXPAR_BL2_NATIVE_FALLBACK=" + fallback + " ignored (0 or 1)";
    }
    return out;
}

// Fit the configuration to one pool. Returns true if anything was changed.
//  - pools under 8 slots cannot hold a meaningful reserve: maintenance is switched off;
//  - the reserve never asks for more than half the pool (a typo must not evict everything that is resting);
//  - low < high is enforced, otherwise the hysteresis band would be empty.
inline bool normalize(Config& c, unsigned capacity) {
    if (!c.enabled) return false;
    const Config before = c;
    if (capacity < 8) { c.enabled = false; return true; }
    const unsigned limit = capacity / 2;
    if (c.high > limit) c.high = limit;
    if (c.low >= c.high) c.low = c.high / 2;
    if (c.low < 1) c.low = 1;
    if (c.retire_max < c.retire_floor) c.retire_max = c.retire_floor;
    if (c.burst_max > limit) c.burst_max = limit;
    if (c.burst_max < c.high) c.burst_max = c.high;
    c.active_min=std::min(c.active_min,limit);
    if(c.active_max) c.active_max=std::max(c.active_min,std::min(c.active_max,capacity-1));
    return before.high != c.high || before.low != c.low || before.burst_max != c.burst_max || before.retire_max != c.retire_max ||
        before.active_min!=c.active_min || before.active_max!=c.active_max;
}

struct Step {
    bool ran = false;              // soon_free was below low and eviction was attempted
    bool capped = false;           // the shortfall to high exceeded max_evict
    bool short_of_target = false;  // fewer resting blobs existed than were asked for
    unsigned soon_free = 0;        // free + queued-for-release slots seen at the start (valid when the config is enabled)
    unsigned wanted = 0;           // high - soon_free
    unsigned asked = 0;            // min(wanted, max_evict)
    unsigned evicted = 0;          // victims actually queued
};

// One maintenance decision. Call exactly once per sync step, after deletions() and advance_resting() and before
// retirement and publish(). Does nothing (and touches nothing) when disabled.
// `bias` shifts the free-slot figure for pools whose usable room differs from the free list (see bl2_liquid_pressure.h):
// soon_free = free + queued-for-release + bias, floored at zero.
inline Step maintain(bl2_liquid_renderer::Bridge& bridge, const Config& c, int bias = 0) {
    Step s;
    if (!c.enabled) return s;
    const long long soon = (long long)bridge.free_count() + bridge.pending_engine_deletes() + bias;
    s.soon_free = soon < 0 ? 0u : (unsigned)soon;
    if (s.soon_free >= c.low || c.high <= s.soon_free) return s;
    s.ran = true;
    s.wanted = c.high - s.soon_free;
    s.asked = s.wanted < c.max_evict ? s.wanted : c.max_evict;
    s.capped = s.wanted > s.asked;
    s.evicted = bridge.evict_oldest_resting(s.asked);
    s.short_of_target = s.evicted < s.asked;
    return s;
}

}  // namespace bl2_liquid_reserve
#endif
