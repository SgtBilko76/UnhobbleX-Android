// Verified BL2 renderer wire layout and ID lifecycle. No executable hooks here.
// A native adapter owns the original 8-byte renderer ownership table; this
// bridge keeps its IDs stable while PhysX's IDs are deleted and reused.
#ifndef UNHOBBLEX_BL2_LIQUID_RENDERER_H
#define UNHOBBLEX_BL2_LIQUID_RENDERER_H
#include "settled_liquid.h"
#include <limits>
#include <tuple>

namespace bl2_liquid_renderer {
using settled_liquid::Vec3;
struct Particle { Vec3 position,velocity; float density; uint32_t id,opaque; };
struct Ownership { uint32_t emitter; uint16_t emitter_index,output_index; };
struct Packet { Vec3 minimum,maximum; uint32_t first,count,id; };
static_assert(sizeof(Particle)==36,"BL2 particle output stride");
static_assert(sizeof(Ownership)==8,"BL2 renderer ownership stride");
static_assert(sizeof(Packet)==36,"BL2 fluid packet stride");
static const uint32_t absent = UINT32_MAX;
enum State { Free,Live,Retiring,Resting,Dying };
struct Slot {
    uint64_t generation=0;
    uint64_t birth_order=0;
    State state = Free;
    uint32_t native = absent;
    Particle frozen = {};
    Vec3 normal = {};
    float life = 0;
    bool hold_density_until_step = false;
    // Links of the intrusive resting list (see Bridge). Meaningful only while state == Resting.
    uint32_t rest_prev = UINT32_MAX, rest_next = UINT32_MAX;
    // Links of the intrusive live list (native-live slots in birth order) and the birth time on the bridge clock.
    // Links are meaningful only while state == Live. Birth time survives retirement.
    // `culling` marks a Live slot whose native deletion has been requested.
    uint32_t live_prev = UINT32_MAX, live_next = UINT32_MAX;
    double born = 0;
    bool culling = false;
};
// Renderer IDs whose release must wait until the engine has delivered its queued kill notifications.
struct Hold { const std::vector<uint32_t>* ids = nullptr; bool all = false; uint64_t epoch = 0; };
struct Output { std::vector<Particle> particles; std::vector<Vec3> normals; std::vector<Packet> packets; };
// Cumulative state-transition counts. Pure bookkeeping: nothing reads them to make a decision.
//   births - acknowledged           = slots in use (Live + Retiring + Resting + Dying)
//   retired - confirmed             = slots currently Retiring
//   confirmed - (expired + dismissed + evicted + woken) = slots currently Resting
struct BridgeStats {
    uint64_t births=0, retired=0, confirmed=0, native_deaths=0, expired=0, dismissed=0,
             dismiss_deferred=0, evicted=0, woken=0, acknowledged=0,
             culled=0, cull_confirmed=0, held=0, released=0, release_timeouts=0;
};

class Bridge {
    uint64_t next_generation=0;
    std::vector<Slot> slots;
    std::vector<uint32_t> native_to_renderer,free_slots,engine_deletes;
    uint32_t packet_capacity;
    float cell_size;
    bool layout_dirty = true;
    std::vector<std::vector<uint32_t>> resting_groups;
    std::vector<unsigned char> compose_seen;
    // Resting list: exactly the slots in state Resting. In the direct-birth pool, expiry and eviction use birth order.
    // The legacy pool uses oldest resting episode first. A slot is linked when
    // native deletion is confirmed (Retiring -> Resting) and unlinked on EVERY exit from Resting (expiry,
    // dismissal, eviction, wake). There are no stale entries, so the list is never longer than the number of
    // Resting slots (<= capacity), a woken blob that freezes again re-enters at the tail as a new episode,
    // and eviction does one pop per victim regardless of history.
    uint32_t rest_head = UINT32_MAX, rest_tail = UINT32_MAX, resting_total = 0;
    bool birth_ordered_resting, resting_order_dirty = false;
    uint64_t eviction_pops = 0;
    uint32_t overdue_last = 0;   // resting blobs past their lifetime at the last advance_resting
    BridgeStats counts;
    uint32_t frozen = 0;      // Retiring + Resting slots, maintained incrementally
    // Live list: native-live slots, oldest birth first (birth order; a woken blob is a new, youngest entry).
    uint32_t live_head = UINT32_MAX, live_tail = UINT32_MAX, live_total = 0, culling_total = 0;
    double clock = 0;         // sum of the dt passed to advance_resting()
    struct HeldSlot { uint32_t id; uint64_t epoch; uint32_t syncs; };
    std::vector<HeldSlot> held;
    void link_live(uint32_t id) {
        Slot& s=slots[id]; s.live_prev=live_tail; s.live_next=UINT32_MAX; s.born=clock; s.culling=false;
        if (live_tail!=UINT32_MAX) slots[live_tail].live_next=id; else live_head=id;
        live_tail=id; ++live_total;
    }
    void unlink_live(uint32_t id) {
        Slot& s=slots[id];
        if (s.live_prev!=UINT32_MAX) slots[s.live_prev].live_next=s.live_next; else live_head=s.live_next;
        if (s.live_next!=UINT32_MAX) slots[s.live_next].live_prev=s.live_prev; else live_tail=s.live_prev;
        s.live_prev=s.live_next=UINT32_MAX; --live_total;
    }
    void link_resting(uint32_t id) {
        Slot& s=slots[id]; s.rest_prev=rest_tail; s.rest_next=UINT32_MAX;
        if (birth_ordered_resting && rest_tail!=absent && slots[rest_tail].birth_order>s.birth_order)
            resting_order_dirty=true;
        if (rest_tail!=UINT32_MAX) slots[rest_tail].rest_next=id; else rest_head=id;
        rest_tail=id; ++resting_total;
    }
    void unlink_resting(uint32_t id) {
        Slot& s=slots[id];
        if (s.rest_prev!=UINT32_MAX) slots[s.rest_prev].rest_next=s.rest_next; else rest_head=s.rest_next;
        if (s.rest_next!=UINT32_MAX) slots[s.rest_next].rest_prev=s.rest_prev; else rest_tail=s.rest_prev;
        s.rest_prev=s.rest_next=UINT32_MAX; --resting_total;
    }
    void order_resting_births() {
        if (!resting_order_dirty) return;
        // The normal direct-birth path already appends in order. Bootstrap
        // and mode changes can confirm older native particles afterwards.
        std::vector<uint32_t> ids;
        ids.reserve(resting_total);
        for (uint32_t id=rest_head;id!=absent;id=slots[id].rest_next) ids.push_back(id);
        std::sort(ids.begin(),ids.end(),[&](uint32_t a,uint32_t b) { return slots[a].birth_order<slots[b].birth_order; });
        rest_head=rest_tail=absent; resting_total=0;
        for (uint32_t id:ids) link_resting(id);
        resting_order_dirty=false;
    }
    void remove_resting(uint32_t id) {
        unlink_resting(id); slots[id].state=Dying; engine_deletes.push_back(id); layout_dirty=true; --frozen;
    }
    Slot& known(uint32_t renderer) {
        if (renderer>=slots.size() || slots[renderer].state==Free) throw std::runtime_error("Unknown renderer ID");
        return slots[renderer];
    }
    void rebuild_resting_groups() {
        if (!layout_dirty) return;
        // Sorted cell keys instead of a node-per-cell map: the same groups in the same (x,y,z) order, far less allocation.
        struct Key { int x,y,z; uint32_t id; };
        std::vector<Key> keys; keys.reserve(frozen);
        for (uint32_t i=0;i<slots.size();++i) if (slots[i].state==Resting || slots[i].state==Retiring) {
            auto p = slots[i].frozen.position;
            auto cell = [&](float v) {
                double index = std::floor((double)v/cell_size);
                if (!std::isfinite(index) || index < INT32_MIN || index > INT32_MAX)
                    throw std::runtime_error("Resting packet coordinate overflow");
                return (int)index;
            };
            keys.push_back({cell(p.x),cell(p.y),cell(p.z),i});
        }
        std::sort(keys.begin(),keys.end(),[](const Key& a,const Key& b) { return std::tie(a.x,a.y,a.z,a.id)<std::tie(b.x,b.y,b.z,b.id); });
        size_t used=0;
        for (size_t k=0;k<keys.size();) {
            size_t e=k; while (e<keys.size() && keys[e].x==keys[k].x && keys[e].y==keys[k].y && keys[e].z==keys[k].z) ++e;
            if (used==resting_groups.size()) resting_groups.emplace_back();
            auto& group=resting_groups[used++]; group.clear();
            for (size_t j=k;j<e;++j) group.push_back(keys[j].id);
            k=e;
        }
        resting_groups.resize(used);
        layout_dirty = false;
    }
public:
    Bridge(uint32_t capacity,uint32_t packets,float packet_world_size,bool direct_births=false) : slots(capacity),native_to_renderer(capacity,absent),
        packet_capacity(packets),cell_size(packet_world_size),birth_ordered_resting(direct_births) {
        if (!capacity || capacity>65535 || !packets || packets>65535 || !std::isfinite(cell_size) || cell_size<=0)
            throw std::invalid_argument("Invalid BL2 renderer capacity");
        for (uint32_t i=capacity;i>0;--i) free_slots.push_back(i-1);
    }
    // When attaching to an already-rendered fluid, existing ownership is
    // indexed by native ID. Adopt that identity without relocating any payload.
    // Validate the complete batch before changing state (no partial adoption).
    void adopt_existing(const std::vector<uint32_t>& natives) {
        if (free_slots.size()!=slots.size()) throw std::runtime_error("Renderer bridge already initialized");
        std::vector<unsigned char> seen(slots.size(),0);
        for (uint32_t id : natives) if (id>=slots.size() || seen[id]++)
            throw std::runtime_error("Invalid existing renderer IDs");
        for (uint32_t id : natives) {
            slots[id].birth_order=slots[id].generation=++next_generation;
            slots[id].state=Live; slots[id].native=id; native_to_renderer[id]=id; link_live(id);
        }
        free_slots.clear();
        for (uint32_t i=(uint32_t)slots.size();i>0;--i) if (slots[i-1].state==Free) free_slots.push_back(i-1);
    }
    // Before calling native addParticles, clamp its count to free_count().
    // Dying ownership is not free until BL2 has consumed the deletion event.
    uint32_t free_count() const { return (uint32_t)free_slots.size(); }
    uint32_t birth(uint32_t native) {
        if (native>=native_to_renderer.size() || native_to_renderer[native]!=absent || free_slots.empty())
            throw std::runtime_error("Unbudgeted or duplicate native birth");
        uint32_t renderer = free_slots.back(); free_slots.pop_back();
        slots[renderer].birth_order=slots[renderer].generation=++next_generation;
        slots[renderer].state=Live; slots[renderer].native=native; native_to_renderer[native]=renderer;
        link_live(renderer); ++counts.births;
        return renderer; // deliver this ID to BL2's creation buffer
    }
    uint32_t renderer_id(uint32_t native) const {
        if (native>=native_to_renderer.size() || native_to_renderer[native]==absent)
            throw std::runtime_error("Unmapped native particle ID");
        return native_to_renderer[native];
    }
    // A Mode 3 birth owned by the cheap pool from its first frame. No native
    // SPH ID is allocated, so there is no native deletion acknowledgement.
    uint32_t birth_resting(Particle p,Vec3 normal,float life) {
        if (free_slots.empty() || !std::isfinite(life) || life<=0)
            throw std::runtime_error("Invalid direct particle birth");
        uint32_t id=free_slots.back(); free_slots.pop_back();
        Slot& s=slots[id]; s=Slot{}; s.birth_order=s.generation=++next_generation;
        s.state=Resting; s.frozen=p; s.frozen.id=id; s.normal=normal; s.life=life; s.born=clock;
        link_resting(id); layout_dirty=true; ++frozen;
        ++counts.births; ++counts.retired; ++counts.confirmed;
        return id;
    }
    uint32_t native_id(uint32_t renderer) const {
        if (renderer>=slots.size() || slots[renderer].state!=Live) return absent;
        return slots[renderer].native;
    }
    State state(uint32_t renderer) const { return slots.at(renderer).state; }
    float age(uint32_t renderer) const { return float(std::max(0.0,clock-slots.at(renderer).born)); }
    void retire(const Particle& p,Vec3 normal,float life) {
        uint32_t id = renderer_id(p.id); Slot& s = slots[id];
        if (s.state!=Live || s.culling || !std::isfinite(life) || life<=0) throw std::runtime_error("Invalid renderer retirement");
        unlink_live(id); s.state=Retiring; s.frozen=p; s.frozen.id=id; s.normal=normal; s.life=life; layout_dirty=true; ++frozen; ++counts.retired;
        // Do not emit an engine deletion; the emitter and its payload remain.
    }
    void deleted(uint32_t native) {
        uint32_t id = renderer_id(native); Slot& s = slots[id];
        native_to_renderer[native]=absent; s.native=absent;
        if (s.state==Retiring) { s.state=Resting; link_resting(id); ++counts.confirmed; }
        else if (s.state==Live) {
            if (s.culling) { --culling_total; ++counts.cull_confirmed; } else unlink_live(id);
            s.culling=false; s.state=Dying; engine_deletes.push_back(id); ++counts.native_deaths;
        }
        else throw std::runtime_error("Unexpected native deletion state");
    }
    const std::vector<uint32_t>& deletion_events() const { return engine_deletes; }
    // Returns the slots whose ownership the engine just released to the free list. With a Hold, slots named in
    // hold.ids (or all of them) are kept out of the free list until release_held() sees a later flush epoch: the engine
    // may still have a kill notification queued for such an ID, and a newborn that reused the slot before delivery
    // would receive it. Without a Hold this is the original behaviour.
    void acknowledge_engine_deletes(const Hold& hold=Hold()) {
        std::vector<uint32_t> named; if (hold.ids) { named=*hold.ids; std::sort(named.begin(),named.end()); }
        for (auto id : engine_deletes) {
            Slot& s=known(id);
            if (s.state!=Dying || s.native!=absent) throw std::runtime_error("Premature renderer ownership release");
            s=Slot(); ++counts.acknowledged;
            if (hold.all || std::binary_search(named.begin(),named.end(),id)) { held.push_back({id,hold.epoch,0}); ++counts.held; }
            else free_slots.push_back(id);
        }
        engine_deletes.clear();
    }
    // Call once per sync, before births of the next frame can use the slots. A held slot is released once the engine's
    // flush epoch has advanced past the one it was acknowledged in (the queued notification has been delivered), or after
    // max_syncs calls as a safety net (counted in release_timeouts).
    uint32_t release_held(uint64_t epoch,uint32_t max_syncs) {
        uint32_t done=0; size_t keep=0;
        for (size_t i=0;i<held.size();++i) {
            HeldSlot h=held[i]; ++h.syncs;
            if (epoch>h.epoch || h.syncs>=max_syncs) {
                if (epoch<=h.epoch) ++counts.release_timeouts;
                free_slots.push_back(h.id); ++counts.released; ++done;
            } else held[keep++]=h;
        }
        held.resize(keep); return done;
    }
    uint32_t held_count() const { return (uint32_t)held.size(); }
    // gradual: expire at most a share of the overdue blobs per call (at least 48), the rest stay drawn a little longer.
    // Goo born in one burst shares its lifetime, and removing a whole burst in one frame is visible.
    void advance_resting(float dt,bool gradual=false) {
        if (!std::isfinite(dt) || dt<0 || dt>0.25f) throw std::invalid_argument("Invalid renderer dt");
        clock+=dt;
        const bool fifo_expiry=gradual && birth_ordered_resting;
        uint32_t budget=gradual?std::max(48u,overdue_last/60):UINT32_MAX,overdue=0;
        for (uint32_t id=0;id<slots.size();++id) {
            Slot& s=slots[id];
            s.hold_density_until_step=false;
            if (s.state!=Resting && s.state!=Retiring) continue;
            s.life-=dt;
            if (s.life<=0 && s.state==Resting) {
                if (fifo_expiry) { ++overdue; continue; }
                if (!budget) { ++overdue; continue; }
                --budget;
                remove_resting(id); ++counts.expired;
            }
        }
        if (fifo_expiry && overdue) {
            order_resting_births();
            for (uint32_t id=rest_head;id!=absent && budget && overdue;) {
                const uint32_t next=slots[id].rest_next;
                if (slots[id].life<=0) {
                    --budget; --overdue; remove_resting(id); ++counts.expired;
                }
                id=next;
            }
        }
        overdue_last=overdue;
    }
    const Slot& resting(uint32_t renderer) const { return slots.at(renderer); }
    // A separate noninteracting PhysX pool may move a retired visual without returning it to SPH.
    // Existing packet groups remain valid: compose recomputes their bounds from current positions.
    void move_resting(uint32_t renderer,Vec3 position,Vec3 velocity,Vec3 normal) {
        Slot& s=known(renderer);
        if(s.state!=Resting) throw std::runtime_error("Moving a non-resting renderer particle");
        const float values[]={position.x,position.y,position.z,velocity.x,velocity.y,velocity.z,normal.x,normal.y,normal.z};
        for(float v:values) if(!settled_liquid::finite(v)) throw std::runtime_error("Nonfinite simple particle output");
        s.frozen.position=position; s.frozen.velocity=velocity; s.normal=normal;
    }
    // Retiring + Resting slots, O(1).
    uint32_t frozen_count() const { return frozen; }
    // Engine deletions queued but not yet consumed/acknowledged: these slots become free after the next
    // original sync, so reserve maintenance must count them as soon-to-be-free.
    uint32_t pending_engine_deletes() const { return (uint32_t)engine_deletes.size(); }
    // Resting slots only (a Retiring slot still has its native particle until deletion is confirmed). O(1).
    uint32_t resting_count() const { return resting_total; }
    // Queue ordinary engine deletions for up to max_count of the oldest Resting blobs. This is the same
    // Resting->Dying transition as lifetime expiry and LOD removal, so ownership is
    // released by the original owner callbacks and the slot is recycled only by acknowledge_engine_deletes().
    // Age-filtered eviction skips young entries and bounds how far it scans.
    uint32_t evict_oldest_resting(uint32_t max_count,double min_age=0) {
        if (max_count) order_resting_births();
        uint32_t done=0,scanned=0,id=rest_head;
        while (done<max_count && id!=UINT32_MAX && scanned<std::max(1024u,max_count)) {
            Slot& s=slots[id]; uint32_t next=s.rest_next; ++scanned;
            if(clock-s.born<min_age) { id=next; continue; }
            remove_resting(id); ++eviction_pops; ++done; ++counts.evicted;
            id=next;
        }
        return done;
    }
    // Keep room for the next active burst under the same authored ceiling.
    // Pending renderer deletes already left the visible count but still occupy
    // slots until BL2 consumes them. Count this supply once.
    uint32_t recycle_for_births(uint32_t ceiling,uint32_t demand) {
        const uint32_t occupied=live_count()+frozen_count();
        const uint32_t room=std::min(ceiling>occupied?ceiling-occupied:0,free_count()+pending_engine_deletes());
        const uint32_t target=std::min({demand,ceiling,4096u});
        return target>room?evict_oldest_resting(target-room):0;
    }
    // Native-live slots (including those being culled), Retiring slots, and slots with a requested native deletion.
    uint32_t live_count() const { return live_total+culling_total; }
    uint32_t retiring_count() const { return frozen-resting_total; }
    uint32_t culling_count() const { return culling_total; }
    bool culling(uint32_t renderer) const { return slots.at(renderer).culling; }
    // Age in clock seconds of the oldest native-live slot that is not already being culled, or -1.
    double oldest_live_age() const { return live_head==UINT32_MAX ? -1.0 : clock-slots[live_head].born; }
    // Oldest-native fallback. Picks up to max_count of the oldest native-live slots (birth order) that are at least
    // min_age seconds old, marks them as being deleted and appends their NATIVE IDs to `natives`. The caller must then
    // queue NX_FP_DELETE for exactly these particles. The deletion is confirmed by a later deleted(native) call, which
    // turns the slot into an ordinary Live -> Dying engine deletion; a marked slot cannot be retired or picked twice.
    uint32_t select_oldest_live(uint32_t max_count,double min_age,std::vector<uint32_t>& natives) {
        uint32_t done=0;
        while (done<max_count && live_head!=UINT32_MAX) {
            uint32_t id=live_head; Slot& s=slots[id];
            if (clock-s.born<min_age) break;
            unlink_live(id); s.culling=true; ++culling_total; ++counts.culled;
            natives.push_back(s.native); ++done;
        }
        return done;
    }
    // Renderer ID of the oldest Resting slot, or absent. Diagnostics and tests.
    uint32_t oldest_resting() const { return rest_head; }
    // Next younger Resting slot after `renderer` in eviction order, or absent. Diagnostics and tests.
    uint32_t next_resting(uint32_t renderer) const { return slots.at(renderer).rest_next; }
    uint64_t total_eviction_pops() const { return eviction_pops; }
    const BridgeStats& stats() const { return counts; }
    // Walks the resting list and checks every invariant: only Resting slots, consistent links, no cycle,
    // length equal to the counter, and every Resting slot present. O(capacity); for tests and diagnostics.
    bool verify_resting_list() const {
        uint32_t walked=0, prev=UINT32_MAX;
        for (uint32_t id=rest_head; id!=UINT32_MAX; id=slots[id].rest_next) {
            if (id>=slots.size() || walked>=slots.size()) return false;
            const Slot& s=slots[id];
            if (s.state!=Resting || s.rest_prev!=prev) return false;
            prev=id; ++walked;
        }
        if (prev!=rest_tail || walked!=resting_total) return false;
        uint32_t resting_slots=0;
        for (const Slot& s : slots) if (s.state==Resting) ++resting_slots;
        return resting_slots==walked;
    }
    // Same for the live list: only unmarked Live slots, birth order non-decreasing, counters consistent.
    bool verify_live_list() const {
        uint32_t walked=0, prev=UINT32_MAX; double last=-1;
        for (uint32_t id=live_head; id!=UINT32_MAX; id=slots[id].live_next) {
            if (id>=slots.size() || walked>=slots.size()) return false;
            const Slot& s=slots[id];
            if (s.state!=Live || s.culling || s.live_prev!=prev || s.born<last) return false;
            last=s.born; prev=id; ++walked;
        }
        if (prev!=live_tail || walked!=live_total) return false;
        uint32_t live_slots=0, marked=0;
        for (const Slot& s : slots) if (s.state==Live) { if (s.culling) ++marked; else ++live_slots; }
        return live_slots==walked && marked==culling_total;
    }
    // Engine LOD/emitter removals may target a blob that no longer has a
    // native particle. Deliver its ordinary ownership deletion at next sync.
    void dismiss(uint32_t renderer) {
        Slot& s=known(renderer);
        if (s.state==Resting) { remove_resting(renderer); ++counts.dismissed; }
        else if (s.state==Retiring) { s.life=0; ++counts.dismiss_deferred; } // finish native deletion first
    }
    void wake(uint32_t renderer,uint32_t native) {
        Slot& s=known(renderer);
        if (s.state!=Resting || s.life<=0 || native>=native_to_renderer.size() || native_to_renderer[native]!=absent)
            throw std::runtime_error("Invalid renderer wake transaction");
        unlink_resting(renderer);
        // A new generation: a cheap-pool copy or sleep mark of the resting blob must never match it again.
        s.state=Live; s.native=native; s.generation=++next_generation; native_to_renderer[native]=renderer; layout_dirty=true; --frozen; ++counts.woken;
        link_live(renderer);
        // addParticles writes a freshly allocated particle before its first
        // density pass. Preserve the old visible density for that interval.
        s.hold_density_until_step=true;
        // Suppress the native creation event: this renderer ID is still owned.
    }
    Output compose(const std::vector<Particle>& particles,const std::vector<Vec3>& normals,const std::vector<Packet>& packets) {
        if (particles.size()!=normals.size() || particles.size()>slots.size()) throw std::runtime_error("Invalid native output size");
        Output out;
        compose_into(particles.data(),normals.data(),(uint32_t)particles.size(),packets.data(),(uint32_t)packets.size(),out);
        return out;
    }
    // Input buffers must be separate from out. Retain scratch/output capacity
    // between publications; callers publish only after all validation succeeds.
    void compose_into(const Particle* particles,const Vec3* normals,uint32_t particle_count,
                      const Packet* packets,uint32_t packet_count,Output& out) {
        if (particle_count>slots.size() || (particle_count && (!particles || !normals)) || (packet_count && !packets))
            throw std::runtime_error("Invalid native output size");
        if ((particle_count && (particles==out.particles.data() || normals==out.normals.data())) ||
            (packet_count && packets==out.packets.data()))
            throw std::runtime_error("Aliased renderer composition buffers");
        out.particles.clear(); out.normals.clear(); out.packets.clear();
        out.particles.reserve(slots.size()); out.normals.reserve(slots.size()); out.packets.reserve(packet_capacity);
        compose_seen.assign(slots.size(),0); auto& seen=compose_seen;
        uint32_t consumed=0;
        for (uint32_t packet=0;packet<packet_count;++packet) {
            const auto& p=packets[packet];
            if (p.first+(uint64_t)p.count>particle_count) throw std::runtime_error("Invalid native packet partition");
            consumed+=p.count; Packet merged=p; merged.first=(uint32_t)out.particles.size(); merged.count=0;
            for (uint32_t i=p.first;i<p.first+p.count;++i) {
                auto row=particles[i]; uint32_t id=renderer_id(row.id);
                if (seen[id]++) throw std::runtime_error("Duplicate native renderer ID");
                if (slots[id].state==Retiring) continue;
                if (slots[id].state!=Live) throw std::runtime_error("Inactive particle in native output");
                if (slots[id].hold_density_until_step) { row.density=slots[id].frozen.density; row.opaque=slots[id].frozen.opaque; }
                row.id=id; out.particles.push_back(row); out.normals.push_back(normals[i]); ++merged.count;
            }
            if (merged.count) out.packets.push_back(merged);
        }
        if (consumed!=particle_count) throw std::runtime_error("Native particles missing from spatial packets");
        for (uint32_t id=0;id<slots.size();++id)
            if ((slots[id].state==Live || slots[id].state==Retiring) && !seen[id])
                throw std::runtime_error("Native deletion event missing from renderer lifecycle");
        rebuild_resting_groups();
        for (const auto& group : resting_groups) {
            Vec3 first=slots[group.front()].frozen.position;
            Packet p={first,first,(uint32_t)out.particles.size(),0,absent};
            for (uint32_t id : group) {
                const Slot& s=slots[id]; auto pos=s.frozen.position;
                p.minimum={std::min(p.minimum.x,pos.x),std::min(p.minimum.y,pos.y),std::min(p.minimum.z,pos.z)};
                p.maximum={std::max(p.maximum.x,pos.x),std::max(p.maximum.y,pos.y),std::max(p.maximum.z,pos.z)};
                out.particles.push_back(s.frozen); out.normals.push_back(s.normal); ++p.count;
            }
            out.packets.push_back(p);
        }
        // Frozen spatial cells can exceed BL2's fixed packet allocation even
        // while visible particle capacity has plenty of room. Coalesce the
        // tail's adjacent output ranges, expanding their render bounds. The
        // native solver packets remain private and are never coalesced here.
        // Usually this merges only resting groups; at a fully occupied native
        // packet budget it can merge the last live packet with frozen records.
        while (out.packets.size()>packet_capacity) {
            Packet tail=out.packets.back(); out.packets.pop_back();
            Packet& previous=out.packets.back();
            if (previous.first+(uint64_t)previous.count!=tail.first)
                throw std::runtime_error("Non-contiguous renderer packet coalescing");
            previous.minimum={std::min(previous.minimum.x,tail.minimum.x),std::min(previous.minimum.y,tail.minimum.y),std::min(previous.minimum.z,tail.minimum.z)};
            previous.maximum={std::max(previous.maximum.x,tail.maximum.x),std::max(previous.maximum.y,tail.maximum.y),std::max(previous.maximum.z,tail.maximum.z)};
            previous.count+=tail.count;
        }
        if (out.particles.size()>slots.size())
            throw std::runtime_error("Combined renderer output exceeds allocation budget");
    }
};
}
#endif
