// Mode 3 prototype policy. No hooks, SDK calls, or changes to the exact solver.
// An adapter must submit native deletions between fetchResults and simulate,
// acknowledge their completion, and render BOTH populations with visual IDs.
// Native IDs are reusable; they are never renderer identities in this store.
#ifndef UNHOBBLEX_SETTLED_LIQUID_H
#define UNHOBBLEX_SETTLED_LIQUID_H
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <vector>

namespace settled_liquid {
struct Vec3 { float x, y, z; };
// std::isfinite is an out-of-line call under MSVC's default float model; this is the same test inline, for per-particle loops.
inline bool finite(float v) { uint32_t b; memcpy(&b, &v, 4); return (b & 0x7f800000u) != 0x7f800000u; }
inline float distance2(Vec3 a, Vec3 b) {
    float x = a.x-b.x, y = a.y-b.y, z = a.z-b.z;
    return x*x+y*y+z*z;
}
struct Sample {
    uint32_t id, flags;
    Vec3 position, velocity, normal;
    float density, life;
};
struct RenderParticle {
    uint64_t visual_id;
    Sample sample;
    bool resting;
};
struct Config {
    float min_age = 2.0f, dwell = 0.5f, speed = 0.25f, drift = 0.05f;
    float ground_cos = 0.7f;
    Vec3 up = {0, 1, 0};
    size_t resting_capacity = 30000;
    // When false the Store does not keep its own list of retired (resting) records: the adapter's
    // renderer bridge is then the only owner of resting state. observe() stops expiring/gating on
    // that list and retire() only tracks the pending native deletion. Default true keeps behaviour.
    bool track_resting = true;
};
struct Tracked {
    uint64_t visual_id;
    Sample sample;
    Vec3 anchor;
    float age = 0, stable = 0;
    bool seen = false, eligible = false;
};
class Store {
    Config config;
    uint64_t next_visual = 1;
    std::map<uint32_t, Tracked> active;
    std::vector<RenderParticle> resting;
    std::map<uint32_t, uint64_t> pending;
    static bool finite(Vec3 v) { return settled_liquid::finite(v.x) && settled_liquid::finite(v.y) && settled_liquid::finite(v.z); }
public:
    uint64_t retired_total = 0, expired_total = 0, woke_total = 0;
    explicit Store(Config c = Config()) : config(c) {
        if (!std::isfinite(c.min_age) || c.min_age < 0 || !std::isfinite(c.dwell) || c.dwell <= 0 ||
            !std::isfinite(c.speed) || c.speed < 0 || !std::isfinite(c.drift) || c.drift < 0 ||
            !std::isfinite(c.ground_cos) || c.ground_cos <= 0 || c.ground_cos > 1 || !finite(c.up) ||
            std::fabs(distance2(c.up, {0,0,0})-1) > 1e-4f || !c.resting_capacity)
            throw std::invalid_argument("Invalid settled-liquid thresholds");
    }
    // Called exactly once per completed simulation step; dt=0 freezes clocks.
    // enable is an explicit Mode 3-only control, independent of worker count.
    std::vector<uint32_t> observe(const std::vector<Sample>& samples, float dt, bool enable) {
        if (!std::isfinite(dt) || dt < 0 || dt > 0.25f) throw std::invalid_argument("Invalid simulation dt");
        if (config.track_resting) {
            for (auto& p : resting) p.sample.life -= dt;
            auto last = std::remove_if(resting.begin(), resting.end(), [](const RenderParticle& p) { return p.sample.life <= 0; });
            expired_total += (uint64_t)(resting.end()-last);
            resting.erase(last, resting.end());
        }
        for (auto& p : active) { p.second.seen = false; p.second.eligible = false; }
        std::vector<uint32_t> retire;
        for (const auto& s : samples) {
            if (pending.count(s.id)) throw std::runtime_error("Native retirement was not acknowledged before reusing its ID");
            auto it = active.find(s.id);
            if (it == active.end()) {
                Tracked t; t.visual_id = next_visual++; t.sample = s; t.anchor = s.position;
                it = active.emplace(s.id, t).first;
            }
            auto& t = it->second;
            if (t.seen) throw std::runtime_error("Duplicate native particle ID");
            t.seen = true; t.sample = s;
            if (!dt) continue;
            t.age += dt;
            float up_dot = s.normal.x*config.up.x+s.normal.y*config.up.y+s.normal.z*config.up.z;
            float normal2 = distance2(s.normal, {0,0,0});
            bool ground = (s.flags & 1u) && finite(s.normal) && normal2 > 0 &&
                          up_dot >= config.ground_cos*std::sqrt(normal2);
            bool slow = finite(s.velocity) && distance2(s.velocity, {0,0,0}) <= config.speed*config.speed;
            bool valid = finite(s.position) && std::isfinite(s.life) && s.life > 0 && std::isfinite(s.density);
            if (!enable || !ground || !slow || !valid || distance2(s.position,t.anchor) > config.drift*config.drift) {
                t.stable = 0; t.anchor = s.position;
            } else t.stable += dt;
            if (enable && t.age >= config.min_age && t.stable >= config.dwell &&
                (!config.track_resting || resting.size()+retire.size() < config.resting_capacity)) {
                retire.push_back(s.id); t.eligible = true;
            }
        }
        for (auto it = active.begin(); it != active.end();) {
            if (!it->second.seen) it = active.erase(it); else ++it;
        }
        return retire;
    }
    // The adapter queued NX_FP_DELETE for this exact candidate. Keep it visible
    // until the next completed step confirms deletion; never reuse an ID early.
    void retire(uint32_t id) {
        auto it = active.find(id);
        if (it == active.end() || (config.track_resting && resting.size() >= config.resting_capacity) || pending.count(id) || !it->second.eligible)
            throw std::runtime_error("Invalid retirement transaction");
        auto& t = it->second;
        if (config.track_resting) resting.push_back({t.visual_id,t.sample,true});
        pending.emplace(id,t.visual_id); active.erase(it); ++retired_total;
    }
    // Feed EVERY native deletion, including natural expiry/priority eviction:
    // the same ID can otherwise be reused by a newborn in the same step.
    void acknowledge_deleted(uint32_t id) { pending.erase(id); active.erase(id); }
    bool deletions_pending() const { return !pending.empty(); }
    size_t pending_deletions() const { return pending.size(); }
    const std::vector<RenderParticle>& resting_particles() const { return resting; }
    std::vector<RenderParticle> wake_candidates(Vec3 center, float radius, size_t limit, bool all = false) const {
        if (!finite(center) || !std::isfinite(radius) || radius < 0) throw std::invalid_argument("Invalid disturbance");
        std::vector<RenderParticle> out;
        for (const auto& p : resting) if (out.size() < limit && (all || distance2(center,p.sample.position) <= radius*radius)) {
            // Wait for native removal before a wake can allocate a replacement.
            bool awaiting = false;
            for (const auto& q : pending) if (q.second == p.visual_id) { awaiting = true; break; }
            if (!awaiting) out.push_back(p);
        }
        return out;
    }
    // Called only after addParticles returned one success and its creation ID.
    // Failed/full-buffer adds leave the resting record visible for retry.
    void wake(uint64_t visual_id, uint32_t native_id, Vec3 velocity) {
        auto it = std::find_if(resting.begin(),resting.end(),[&](const RenderParticle& p) { return p.visual_id == visual_id; });
        if (it == resting.end() || active.count(native_id) || pending.count(native_id) || !finite(velocity))
            throw std::runtime_error("Invalid wake transaction");
        Tracked t; t.visual_id = visual_id; t.sample = it->sample; t.sample.id = native_id;
        t.sample.velocity = velocity; t.sample.flags = 0; t.sample.normal = {0,0,0};
        t.anchor = t.sample.position; t.seen = true;
        active.emplace(native_id,t); resting.erase(it); ++woke_total;
    }
    std::vector<RenderParticle> render_particles() const {
        std::vector<RenderParticle> out = resting;
        for (const auto& p : active) out.push_back({p.second.visual_id,p.second.sample,false});
        std::sort(out.begin(),out.end(),[](const RenderParticle& a,const RenderParticle& b) { return a.visual_id < b.visual_id; });
        return out;
    }
    void clear() { active.clear(); resting.clear(); pending.clear(); }
};
// Dense native-ID tracking for the hybrid path. The renderer bridge owns all converted particles, so the policy only needs
// age/contact history and pending deletion marks. No tree lookup, allocation, or full active-map sweep per sampled particle.
class DenseStore {
    struct Record { Vec3 anchor{}; float age=0,stable=0,ground_age=1e9f; uint64_t seen=0; bool eligible=false,pending=false; };
    Config config; std::vector<Record> records; uint64_t epoch=0; unsigned pending_count=0; float ground_grace=0;
    static bool finite(Vec3 v) { return settled_liquid::finite(v.x) && settled_liquid::finite(v.y) && settled_liquid::finite(v.z); }
public:
    uint64_t retired_total=0;
    DenseStore(Config c,unsigned capacity,float grace=0) : config(c),records(capacity),ground_grace(grace) {
        Store validate(c);
        if (!capacity || c.track_resting) throw std::invalid_argument("Dense policy requires bridge-owned resting particles");
    }
    std::vector<uint32_t> observe(const std::vector<Sample>& samples,float dt,bool enabled) {
        if (!std::isfinite(dt) || dt<0 || dt>.25f) throw std::invalid_argument("Invalid simulation dt");
        ++epoch; std::vector<uint32_t> candidates;
        for (const Sample& s:samples) {
            Record& r=records.at(s.id);
            if (r.pending) throw std::runtime_error("Native retirement was not acknowledged before reusing its ID");
            if (r.seen==epoch) throw std::runtime_error("Duplicate native particle ID");
            if (!r.seen || r.seen+1!=epoch) { r=Record{}; r.anchor=s.position; }
            r.seen=epoch; r.eligible=false; if (!dt) continue;
            r.age+=dt; const float normal2=distance2(s.normal,{0,0,0});
            const float up=s.normal.x*config.up.x+s.normal.y*config.up.y+s.normal.z*config.up.z;
            const bool contact=(s.flags&1u) && finite(s.normal) && normal2>0 && up>=config.ground_cos*std::sqrt(normal2);
            r.ground_age=contact?0:r.ground_age+dt;
            const bool ground=contact || (ground_grace>0 && r.ground_age<=ground_grace);
            const bool slow=finite(s.velocity) && distance2(s.velocity,{0,0,0})<=config.speed*config.speed;
            const bool valid=finite(s.position) && std::isfinite(s.life) && s.life>0 && std::isfinite(s.density);
            if (!enabled || !ground || !slow || !valid || distance2(s.position,r.anchor)>config.drift*config.drift) { r.stable=0; r.anchor=s.position; }
            else r.stable+=dt;
            if (enabled && r.age>=config.min_age && r.stable>=config.dwell) { r.eligible=true; candidates.push_back(s.id); }
        }
        return candidates;
    }
    void retire(uint32_t id,bool immediate=false) {
        Record& r=records.at(id);
        if (r.seen!=epoch || (!r.eligible && !immediate) || r.pending) throw std::runtime_error("Invalid retirement transaction");
        r.pending=true; ++pending_count; ++retired_total;
    }
    void acknowledge_deleted(uint32_t id) {
        Record& r=records.at(id); if (r.pending) --pending_count; r=Record{};
    }
    bool deletions_pending() const { return pending_count!=0; }
};
}
#endif
