// Opt-in BL2 Mode 3 preview: UnhobbleX's own fluid (ux_fluid.h) simulates the fluids the game creates while Mode 3 is selected.
//
// PXPAR_BL2_OWNFLUID=1 arms it. par_bl2.c's createFluid hook then asks par_bl2_ownfluid_create() first: in Mode 3, for SPH and
// no-interaction fluids, the game gets a ux_fluid::Fluid instead of the core's NxFluid. The core also creates its own fluid from
// the same descriptor, without particles and writing into private counters: the standby. The scene's simulate/fetchResults/
// releaseFluid slots and the SDK's releaseScene slot are wrapped; simulate starts our workers and fetchResults waits/publishes,
// with collision geometry read from the scene by bl2_scene_link.h.
//
// Leaving Mode 3 copies each fluid into its standby under the same particle IDs over several fetches. The standby takes over the
// game's buffers and current settings, and the object the game holds switches to a vtable of thunks that pass each call
// straight to the standby. From then on that fluid is the core's own, so Exact never simulates with our code. Fluids created
// outside Mode 3 are never ours. Any fault while stepping hands the fluid over the same way and switches the preview off.
#define NOMINMAX
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <cstdio>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>
#include <memory>
#include <vector>
#include "bl2_scene_link.h"
extern "C" {
#include "par_ctl.h"
void logf_(const char*, ...);
void* __cdecl NxGetPhysicsSDK(void);
}

namespace {
using namespace ux_fluid;
using scene_link::call;

// Borderlands 2's 2.8.4.6 core: NxScene slots from createFluid on are one later than in the 2.8.4.4 headers (minisim.cpp,
// ux_fluid_test.cpp); everything the scene link uses sits below the extra slot (ux_scene_link_test.cpp).
const unsigned kSceneRelease=128,kSceneSimulate=141,kSceneFetch=143,kSdkReleaseScene=5,kSdkParameter=3,kMaxPackets=78;
typedef void* (__fastcall* CreateFn)(void*,void*,void*);
typedef void (__fastcall* ReleaseFn)(void*,void*,void*);
typedef void (__fastcall* SimulateFn)(void*,void*,float);
typedef bool (__fastcall* FetchFn)(void*,void*,unsigned,bool,unsigned*);

struct Entry {
    Fluid* ours; void* native; void* scene; scene_link::Link* link;
    uint32_t standby_count=0,standby_created=0,standby_deleted=0,standby_packets=0;   // where the standby writes while parked:
    V3 standby_row{}; uint32_t standby_ids[1]={}; Packet standby_packet{};               // it never holds particles, but the core
                                                                                      // rejects a counter without a buffer
    bool forwarded=false,keep_ours=false; uint32_t audit_logged=0,diag_frames=0;   // keep_ours: a handover failed, ours simulates it to the end
    // After a handover the core's fluid is audited the same way: ids it creates, deletes and publishes against the ids the game
    // holds (ledger, starting from ours at the handover). Its deletion reports for our throwaway ids are expected.
    std::vector<uint8_t> ledger,throwaway; std::vector<uint32_t> pending_throwaways;   // deleted 128 per frame after a handover
    uint32_t post_created_held=0,post_deleted_unknown=0,post_row_unknown=0,post_throwaways=0,post_logged=0,post_first_kind=0,post_first_id=0;
    // Handing over (see begin_transfer): our particles go into the standby 4096 per frame, id by id, while the standby writes into
    // these scratch buffers and ours keeps showing the game its last state.
    struct Transfer {
        bool active=false; uint32_t next=0,lost=0,saved_limit=0,waits=0;   // waits: fetches skipped, the standby's step in flight
        std::vector<V3> x,v,rows; std::vector<float> life; std::vector<uint8_t> keep; std::vector<uint32_t> created,deleted;
        std::vector<Packet> packets; uint32_t nrows=0,ncreated=0,ndeleted=0,npackets=0; const char* why="";
    } transfer;
};
struct SceneState { std::vector<std::unique_ptr<scene_link::Link>> links; };

bool g_armed=false,g_off=false,g_visual=true; unsigned char* g_core=nullptr; size_t g_core_size=0;
void** g_scene_vt=nullptr; void** g_sdk_vt=nullptr; void** g_forward_vt=nullptr;
ReleaseFn real_release; SimulateFn real_simulate; FetchFn real_fetch; void (__fastcall* real_release_scene)(void*,void*,void*);
std::vector<std::unique_ptr<Entry>> g_entries; std::map<void*,SceneState> g_scenes; std::unique_ptr<Pool> g_pool;
CRITICAL_SECTION g_lock; unsigned g_created=0,g_handed=0,g_released=0;
volatile LONG g_in_sim=0,g_adds_in_sim=0;                         // adds into core fluids between simulate and fetchResults
struct Lock { Lock() { EnterCriticalSection(&g_lock); } ~Lock() { LeaveCriticalSection(&g_lock); } };

bool requested() { return g_ctl && g_ctl->enabled && g_ctl->effects_mode==1; }
bool in_core(void* p) { return (unsigned char*)p>=g_core && (unsigned char*)p<g_core+g_core_size; }
Entry* find(void* fluid) { for (auto& e:g_entries) if (e->ours==fluid) return e.get(); return nullptr; }

// 81 thunks, one per NxFluid slot: this = Fluid::forward, then jump through the standby's own vtable. Arguments, the hidden
// return pointer of struct-returning methods and the callee's stack cleanup pass through untouched.
static_assert(sizeof(void*)==4,"x86 thunks");
void** make_forward_vt() {
    auto code=(unsigned char*)VirtualAlloc(nullptr,kSlots*16+kSlots*4,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE);
    if (!code) return nullptr;
    void** vt=(void**)(code+kSlots*16);
    for (unsigned k=0;k<kSlots;++k) {
        unsigned char* t=code+k*16; const unsigned char head[]={0x8B,0x49,0x08,0x8B,0x01,0xFF,0xA0};   // mov ecx,[ecx+8]; mov eax,[ecx]; jmp [eax+k*4]
        memcpy(t,head,sizeof(head)); *(uint32_t*)(t+7)=k*4; vt[k]=t;
    }
    FlushInstructionCache(GetCurrentProcess(),code,kSlots*16);
    return vt;
}

bool patch(void** slot,void* hook,void** original) {
    DWORD old; if (!VirtualProtect(slot,4,PAGE_READWRITE,&old)) return false;
    *original=*slot; *slot=hook; VirtualProtect(slot,4,old,&old); return true;
}

void copy_settings(Fluid& f,void* n) {                              // what the game may have changed since creation
    call<void>(n,14,f.cfg.reserve); call<void>(n,21,f.cfg.method);
    call<void>(n,23,f.cfg.stiffness); call<void>(n,25,f.cfg.viscosity); call<void>(n,27,f.cfg.surface); call<void>(n,29,f.cfg.damping);
    call<void>(n,31,f.cfg.fade_in); call<void>(n,33,&f.cfg.ext_acc); call<void>(n,35,&f.cfg.projection); call<void>(n,37,f.cfg.collision_method);
    call<void>(n,39,f.cfg.rest_static); call<void>(n,41,f.cfg.dfric_static); call<void>(n,43,f.cfg.sfric_static); call<void>(n,45,f.cfg.attr_static);
    call<void>(n,47,f.cfg.rest_dyn); call<void>(n,49,f.cfg.dfric_dyn); call<void>(n,51,f.cfg.sfric_dyn); call<void>(n,53,f.cfg.attr_dyn);
    call<void>(n,54,f.cfg.response); call<void>(n,80,f.cfg.ff_material);
    // Collision filtering should not change after creation (the core warns): touch it only if the game did change it.
    if (call<uint16_t>(n,69)!=f.cfg.group) call<void>(n,68,f.cfg.group);
    GroupsMask m; call<GroupsMask*>(n,71,&m); if (memcmp(&m,&f.cfg.groups,sizeof(m))) call<void>(n,70,&f.cfg.groups);
    static const uint32_t settable[]={1u,FF_DISABLE_GRAVITY,FF_TWOWAY,FF_ENABLED,FF_PRIORITY,FF_PROJECT};   // not FF_HARDWARE: fixed at creation
    for (uint32_t flag:settable)
        if ((call<int>(n,57,flag)!=0)!=((f.cfg.flags&flag)!=0)) call<void>(n,56,flag,(f.cfg.flags&flag)!=0);
    if (f.name) call<void>(n,76,f.name);
}
void standby_to(void* n,Entry::Transfer& t) {                       // the standby's output goes to the transfer scratch buffers
    ParticleData rows{}; rows.count=&t.nrows; rows.pos=&t.rows[0].x; rows.pos_stride=12;
    IdData created{&t.ncreated,t.created.data(),4,nullptr},deleted{&t.ndeleted,t.deleted.data(),4,nullptr}; PacketData pk{t.packets.data(),&t.npackets};
    call<void>(n,7,&rows); call<void>(n,9,&deleted); call<void>(n,11,&created); call<void>(n,18,&pk);
}

// Handing a fluid of ours to its standby without the game noticing: the game's tables are indexed by particle id, so the standby
// must hold our particles under the same ids. A fresh core fluid hands out ids 0, 1, 2 ... in the order particles are added
// (ux_fluid_test's contract probe), but takes at most 4096 between two of its steps. So the particles go in by id, 4096 per
// frame, with throwaway particles for ids we do not hold. Meanwhile ours is not stepped, keeps publishing the state the game
// knows and takes no new particles; lifetimes below 1 s are raised to 1 s so nothing expires before the copy is complete. At the
// end the throwaways and the particles the game deleted meanwhile are deleted in the standby (the game tolerates those deletion
// reports like the late reports of particles it killed itself), the standby takes the game's buffers, and the game's object
// forwards to it. If the standby deletes anything itself or hands out other ids, the copy starts over (3 tries, then the
// particles are reported deleted instead).
void plan_transfer(Entry& e) {
    Fluid& f=*e.ours; Entry::Transfer& t=e.transfer;
    t.x.clear(); t.v.clear(); t.life.clear(); t.keep.clear(); V3 lo{0,0,0},hi{0,0,0}; bool any=false;
    f.each_held([&](uint32_t id,V3 x,V3 v,float life,bool) {
        if (id>=t.keep.size()) { t.x.resize(id+1,V3{0,0,0}); t.v.resize(id+1,V3{0,0,0}); t.life.resize(id+1,0.f); t.keep.resize(id+1,0); }
        t.x[id]=x; t.v[id]=v; t.life[id]=life>0?std::max(life,1.f):0.f; t.keep[id]=1;
        if (!any) { lo=hi=x; any=true; } else { lo=vmin(lo,x); hi=vmax(hi,x); }
    });
    // Throwaways (ids we do not hold; ids are sparse after a pool emptied) sit in a grid two kernel radii apart, 100 m above our
    // particles: no SPH neighbours, nothing to collide with, a few packets. Piled on one point they made the standby's SPH step
    // take ~900 ms in-game and flung the real particles nearby. No lifetime: they are deleted when the copy ends.
    const float gap=2*f.cfg.kernel_mult/f.cfg.rest_ppm; uint32_t holes=0; for (uint8_t k:t.keep) holes+=!k;
    const uint32_t side=std::max(1u,(uint32_t)std::ceil(std::cbrt((double)std::max(1u,holes))));
    const V3 corner{(lo.x+hi.x)/2-side*gap/2,(lo.y+hi.y)/2-side*gap/2,hi.z+100};
    for (uint32_t i=0,k=0;i<(uint32_t)t.keep.size();++i) if (!t.keep[i]) {
        t.x[i]=corner+V3{(float)(k%side),(float)(k/side%side),(float)(k/(side*side))}*gap; t.v[i]=V3{0,0,0}; t.life[i]=0; ++k;
    }
    t.next=0;
}
// The core fluid behind an NpFluid: NpFluid+0x14 points at Fluid+0x58. Fluid: +0x2c4 particle count, +0x2cc/+0x2d0 adds waiting for
// the next step start (32 bytes each), +0x2f4 id map {u16* index, u16 count}, +0x58 low-level interface (slot 0x16c: its count),
// +0x30f set by the step start (0x163d50) and cleared when that step's results are written out (0x15f460). A fluid step can run
// across several of BL2's simulate/fetchResults calls; particles added meanwhile are counted by the step end's id map rebuild
// (0x1629c0) but were never taken in by its start. Into an empty standby that read a null id buffer and crashed the core
// (PhysXCore+0x162c95, 2026-10-14/15), so the copy adds only while the standby has no step in flight.
char* core_fluid(void* n) { char* p=*(char**)((char*)n+0x14); return p?p-0x58:nullptr; }
int core_in_step(void* n) {                                         // 1 in flight, 0 not, -1 unreadable
  __try { char* F=core_fluid(n); return F?*(uint8_t*)(F+0x30f)!=0:-1; } __except(EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
void finish_transfer(Entry& e,bool copied);
// One frame of the copy. The standby should delete nothing meanwhile (its priority mode is off, nothing expires), but if it does,
// the ids it freed are the lowest free ones, so the next adds re-add exactly those particles (the game still holds them) before
// continuing in order. Never removeAllParticles: on a standby with particles in it that crashed the core's next step in-game.
void cancel_transfer(Entry& e,const char* what);
void transfer_chunk(Entry& e) {
    void* n=e.native; Entry::Transfer& t=e.transfer; const uint32_t count=(uint32_t)t.keep.size();
    if (const int busy=core_in_step(n)) {                            // see core_fluid: add only between the standby's steps
        if (busy<0) { cancel_transfer(e,"the standby's step state is unreadable"); return; }
        if (++t.waits>=600) cancel_transfer(e,"the standby's step stayed in flight for 600 fetches");
        return;
    }
    std::vector<uint32_t> order;                                     // the ids the next adds must get, in the order they will get them
    if (t.ndeleted) {
        t.lost+=t.ndeleted; order.assign(t.deleted.begin(),t.deleted.begin()+t.ndeleted); std::sort(order.begin(),order.end());
        for (uint32_t id:order) if (id>=t.next) { cancel_transfer(e,"the standby deleted a particle it should not hold yet"); return; }
        t.ndeleted=0;
    }
    const uint32_t refill=(uint32_t)order.size();
    for (uint32_t id=t.next;id<count && order.size()<4096;++id) order.push_back(id);
    if (order.empty()) { finish_transfer(e,true); return; }
    if (order.size()>4096) order.resize(4096);
    std::vector<V3> x(order.size()),v(order.size()); std::vector<float> life(order.size());
    for (size_t i=0;i<order.size();++i) { x[i]=t.x[order[i]]; v[i]=t.v[order[i]]; life[i]=t.life[order[i]]; }
    uint32_t want=(uint32_t)order.size(); t.ncreated=0;
    ParticleData in{}; in.count=&want; in.pos=&x[0].x; in.pos_stride=12; in.vel=&v[0].x; in.vel_stride=12; in.life=life.data(); in.life_stride=4;
    if (g_in_sim) InterlockedIncrement(&g_adds_in_sim);
    const uint32_t got=call<uint32_t>(n,5,&in,false);
    bool same=got==want && t.ncreated==got; for (uint32_t i=0;same && i<got;++i) same=t.created[i]==order[i];
    if (!same) {
        uint32_t at=0; while (at<std::min(got,t.ncreated) && t.created[at]==order[at]) ++at;
        char what[200]; sprintf(what,"the standby took %u of %u, reported %u ids, first different at %u (got id %u, wanted %u)",got,want,t.ncreated,at,
                                at<t.ncreated?t.created[at]:~0u,at<want?order[at]:~0u);
        cancel_transfer(e,what); return;
    }
    if (refill) logf_("par/bl2/ownfluid: fluid %p: the standby deleted %u particles during the copy; added them again under their ids",e.ours,refill);
    if (order.back()>=t.next) t.next=order.back()+1;
    if (t.next>=count) finish_transfer(e,true);
}
// The copy cannot go on: ours keeps simulating this fluid (in any mode) until the game releases it, and the standby, which may
// hold some of our ids, is switched off, so it neither steps nor reports anything. Exact is then not exact for this one fluid,
// but the game's tables stay consistent, which reporting the particles deleted would not achieve (see begin_transfer).
void cancel_transfer(Entry& e,const char* what) {
    Fluid& f=*e.ours; Entry::Transfer& t=e.transfer;
    call<void>(e.native,56,(uint32_t)FF_ENABLED,false);
    f.limit=t.saved_limit; e.keep_ours=true;
    logf_("par/bl2/ownfluid: fluid %p: handover cancelled (%s, at id %u of %u); UnhobbleX keeps simulating it until the game releases it",
          e.ours,what,t.next,(uint32_t)t.keep.size());
    t=Entry::Transfer{};
}
void finish_transfer(Entry& e,bool copied) {
    Fluid& f=*e.ours; void* n=e.native; Entry::Transfer& t=e.transfer;
    std::vector<uint32_t> drop; std::vector<uint8_t> killed(t.keep.size(),0);
    f.each_held([&](uint32_t id,V3,V3,float,bool k) { if (k && id<killed.size()) killed[id]=1; });
    // Particles the game deleted during the copy go at once; throwaways go 128 per frame afterwards (delete_throwaways): BL2
    // never sees thousands of deletions in one frame from the core, and its deletion buffer may not be meant for it.
    std::vector<uint32_t> later;
    for (uint32_t i=0;i<(uint32_t)t.keep.size();++i) { if (killed[i]) drop.push_back(i); else if (!t.keep[i]) later.push_back(i); }
    if (!drop.empty()) {
        std::vector<uint32_t> flags(drop.size(),FP_DELETE);
        UpdateData u{}; u.count=(uint32_t)drop.size(); u.flags=flags.data(); u.ids=drop.data(); u.flags_stride=u.ids_stride=4;
        call<void>(n,17,&u);
    }
    call<void>(n,16,t.saved_limit);
    call<void>(n,7,&f.cfg.write); call<void>(n,9,&f.cfg.deletion); call<void>(n,11,&f.cfg.creation); call<void>(n,18,&f.cfg.packets);
    // Taking the buffers, the core writes 0 into the game's row count at once, and a count of 0 makes BL2 release the fluid. So
    // this frame shows the game our last state once more (the same particles under the same ids, nothing deleted); the core
    // writes its own from its next fetch on. Not after the fallback, whose deletion report must stay.
    if (copied) f.publish();
    if (copied) {
        e.ledger=f.engine_view(); e.throwaway.assign(e.ledger.size(),0);
        for (uint32_t id:later) if (id<e.ledger.size() && !e.ledger[id]) e.throwaway[id]=1;
        std::reverse(later.begin(),later.end()); e.pending_throwaways.swap(later);   // taken from the back: lowest ids first
    }
    f.forward=n; f.vt=g_forward_vt; e.forwarded=true; t.active=false; ++g_handed;
    logf_("par/bl2/ownfluid: fluid %p handed to the core's own fluid %p: %u particles under their ids (%s; waited %u fetches for its steps)",e.ours,n,
          (uint32_t)(t.keep.size()-drop.size()-e.pending_throwaways.size()),t.why,t.waits);
    t=Entry::Transfer{};
}
void begin_transfer(Entry& e,const char* why) {
    Fluid& f=*e.ours; void* n=e.native; Entry::Transfer& t=e.transfer;
    f.publish();                                                     // what our last step did reaches the game first
    if (!n) {                                                        // the game released the standby itself: nothing to hand to,
        f.retire_all(); f.publish(); f.limit=0; e.forwarded=true; ++g_handed;   // so ours empties and takes no more particles
        logf_("par/bl2/ownfluid: fluid %p emptied and closed (%s; its standby was already released)",e.ours,why); return;
    }
    copy_settings(f,n);
    const uint32_t cap=f.cfg.max_particles;
    t.rows.assign(cap,V3{0,0,0}); t.created.assign(cap,0); t.deleted.assign(cap,0); t.packets.assign(std::max(1u,f.cfg.max_packets),Packet{});
    t.active=true; t.why=why; t.saved_limit=f.limit; f.limit=0;   // ours takes no new particles meanwhile
    // Priority mode stays as it is. Switching it off for the copy and on again left the core's priority heap without the copied
    // particles; in-game the standby then deleted and reused the wrong ids (rows and creations the game did not hold, then a crash
    // in BL2's lifetime queue). Whatever priority mode deletes during the copy is added again (transfer_chunk).
    standby_to(n,t); plan_transfer(e);
    logf_("par/bl2/ownfluid: fluid %p: handing %u particles to the core's own fluid over %u frames (%s)",e.ours,f.live_count(),
          ((uint32_t)t.keep.size()+4095)/4096,why);
    transfer_chunk(e);
}
void transfer_frame(Entry& e) {                                     // each fetch while handing over
    e.ours->publish();                                               // the state the game knows, again: no deletions, same rows
    transfer_chunk(e);
}

bool seh_step(Fluid* f,float dt) { __try { f->step(dt); f->publish(); return true; } __except(EXCEPTION_EXECUTE_HANDLER) { return false; } }
int seh_update(scene_link::Link* l) { __try { return (int)l->update(); } __except(EXCEPTION_EXECUTE_HANDLER) { return -1; } }
bool seh_rebuild(scene_link::Link* l) { __try { l->rebuild(); return true; } __except(EXCEPTION_EXECUTE_HANDLER) { return false; } }

// Where the time goes, logged every 5 s while a fluid is ours; steps run on workers, fetchResults waits and publishes.
struct Timing {
    LARGE_INTEGER start{}; unsigned fetches=0,dynamic_rereads=0,static_rereads=0,fluids=0,peak=0; uint64_t particles=0;
    double core_ms=0,core_max=0,scene_ms=0,scene_max=0,step_ms=0,step_max=0,wait_ms=0,wait_max=0; Fluid::Times phases{};
    uint64_t sleeping=0,active=0,sph=0; double visual_hz=0; unsigned visual_fluids=0;
};
Timing g_time; double g_ms_per_tick=0;
double ms_since(const LARGE_INTEGER& t0) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return (t.QuadPart-t0.QuadPart)*g_ms_per_tick; }
void report_timing() {
    Timing& t=g_time; if (!t.start.QuadPart) { QueryPerformanceCounter(&t.start); return; }
    const double window=ms_since(t.start); if (window<5000 || !t.fetches) return;
    logf_("par/bl2/ownfluid: %.1f s: %u fetches | core fetch avg %.2f max %.1f ms | scene read avg %.2f max %.1f ms (%u dynamic, %u static re-reads) | "
          "our steps avg %.2f max %.1f ms per fetch (density %.2f, forces %.2f, collision %.2f, packets %.2f), fetch waited for them avg %.2f max %.1f ms, "
          "%.1f fluids, %I64u particles avg, %u peak",
          window/1000,t.fetches,t.core_ms/t.fetches,t.core_max,t.scene_ms/t.fetches,t.scene_max,t.dynamic_rereads,t.static_rereads,t.step_ms/t.fetches,t.step_max,
          t.phases.density/t.fetches,t.phases.forces/t.fetches,t.phases.collide/t.fetches,t.phases.sort/t.fetches,t.wait_ms/t.fetches,t.wait_max,
          (double)t.fluids/t.fetches,t.particles/t.fetches,t.peak);
    if (t.visual_fluids) logf_("par/bl2/ownfluid: visual quality: %I64u sleeping, %I64u active, %I64u detailed SPH particles avg per fetch, %.1f Hz avg",
                               t.sleeping/t.fetches,t.active/t.fetches,t.sph/t.fetches,t.visual_hz/t.visual_fluids);
    for (const auto& e:g_entries) if (!e->forwarded && (e->ours->cfg.method&SPH)) {
        const Fluid& f=*e->ours; const Fluid::Admissions& a=f.admissions;
        logf_("par/bl2/ownfluid: births %p: max %u, current limit %u, render ceiling %u, reserve %u, live %u | requested %I64u, accepted %I64u, zero calls %I64u, recycled %I64u",
              e->ours,f.cfg.max_particles,f.limit,std::min(f.cfg.max_particles,f.render_ceiling()),f.cfg.reserve,f.live_count(),a.requested,a.accepted,a.zero_calls,a.recycled);
    }
    t=Timing{}; QueryPerformanceCounter(&t.start);
}

void switch_off(const char* why) {
    if (!g_off) logf_("par/bl2/ownfluid: preview switched off (%s); fluids already ours go back to the core",why);
    g_off=true;
}

// Replay snapshot for minisim (ux_fluid_test replay): the collision world of the scene and every fluid of ours in it, particles
// included. unhobblex_ownfluid_replay.bin in the temp folder, written once per session; level geometry and particles only.
bool g_dumped=false,g_snapshot=false;                              // development only: PXPAR_BL2_OWNFLUID_SNAPSHOT=1 writes it; players get no file
void dump(void* scene) {
    char path[MAX_PATH]; DWORD n=GetTempPathA(MAX_PATH,path); if (!n || n>MAX_PATH-40) return;
    strcat(path,"unhobblex_ownfluid_replay.bin");
    FILE* f=fopen(path,"wb"); if (!f) { logf_("par/bl2/ownfluid: cannot write the replay snapshot %s",path); return; }
    auto put=[&](const void* p,size_t bytes) { fwrite(p,1,bytes,f); };
    auto u32=[&](uint32_t v) { put(&v,4); };
    put("UXR2",4);                                              // Config now includes Mode 3 visual quality settings
    const SceneState& st=g_scenes.at(scene); u32((uint32_t)st.links.size());
    for (auto& l:st.links) {
        const World& w=l->world; u32(l->group());
        u32((uint32_t)w.verts.size()); put(w.verts.data(),w.verts.size()*sizeof(V3));
        u32((uint32_t)w.tris.size()); put(w.tris.data(),w.tris.size()*4);
        u32((uint32_t)w.shapes.size()); put(w.shapes.data(),w.shapes.size()*sizeof(Shape));
    }
    uint32_t fluids=0; for (auto& e:g_entries) fluids+=e->scene==scene && !e->forwarded; u32(fluids);
    for (auto& e:g_entries) if (e->scene==scene && !e->forwarded) {
        u32(e->link->group()); put(&e->ours->cfg,sizeof(Config)); u32(e->ours->limit); u32(e->ours->live_count());
        e->ours->each_particle([&](V3 x,V3 v,float life) { put(&x,12); put(&v,12); put(&life,4); });
    }
    const long size=ftell(f); fclose(f);
    logf_("par/bl2/ownfluid: replay snapshot written to %s (%.1f MB, %u fluids)",path,size/1048576.0,fluids);
}

// The steps run between simulate and fetchResults on a thread of their own (plus the shared pool), like the core's own fluid
// simulation, so they overlap the game's frame. fetchResults waits for them, then publishes or hands over.
struct Job { Entry* e; float dt; bool ok; double ms; };
bool seh_step_only(Fluid* f,float dt) { __try { f->step(dt); return true; } __except(EXCEPTION_EXECUTE_HANDLER) { return false; } }
class Stepper {
public:
    Stepper() : thread_([this] { loop(); }) { thread_.detach(); }   // lives as long as the process
    void launch() { { std::lock_guard<std::mutex> l(m_); pending_=true; } cv_.notify_one(); }
    void join() { std::unique_lock<std::mutex> l(m_); done_.wait(l,[this] { return !pending_; }); }
    std::vector<Job> jobs;                                         // written before launch, read after join (game thread)
private:
    void loop() {
        for (;;) {
            { std::unique_lock<std::mutex> l(m_); cv_.wait(l,[this] { return pending_; }); }
            for (Job& j:jobs) if (j.e) {
                LARGE_INTEGER t0; QueryPerformanceCounter(&t0); j.ok=seh_step_only(j.e->ours,j.dt); j.ms=ms_since(t0);
            }
            { std::lock_guard<std::mutex> l(m_); pending_=false; } done_.notify_all();
        }
    }
    std::mutex m_; std::condition_variable cv_,done_; bool pending_=false; std::thread thread_;
};
Stepper* g_stepper=nullptr; void* g_flight_scene=nullptr;          // the scene whose steps are in flight, if any

void land(Timing& t) {                                             // caller holds the lock: wait for the flight, close its queues
    LARGE_INTEGER t0; QueryPerformanceCounter(&t0); g_stepper->join(); const double waited=ms_since(t0);
    t.wait_ms+=waited; t.wait_max=std::max(t.wait_max,waited);
    for (Job& j:g_stepper->jobs) if (j.e) j.e->ours->end_flight();
    g_flight_scene=nullptr;
}
void drop_job(Entry* e) { for (Job& j:g_stepper->jobs) if (j.e==e) j.e=nullptr; }   // after land: the entry is going away

int core_counts(void* n,uint32_t out[4]) {
  __try {
    char* F=core_fluid(n); if (!F) return 0;
    out[0]=*(uint32_t*)(F+0x2c4); out[1]=(uint32_t)((*(char**)(F+0x2d0)-*(char**)(F+0x2cc))>>5);
    char* map=*(char**)(F+0x2f4); out[2]=map?*(uint16_t*)(map+4):~0u;
    void* ll=F+0x58; typedef uint32_t (__fastcall* GetFn)(void*,void*); out[3]=((GetFn)(*(void***)ll)[0x16c/4])(ll,nullptr)&0xffff;
    return 1;
  } __except(EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
void log_core_counts(Entry& e,const char* when) {
    if (e.diag_frames>=90 || !e.native) return; ++e.diag_frames;
    uint32_t c[4]; if (!core_counts(e.native,c)) { logf_("par/bl2/ownfluid: diag %p (%s): counters unreadable",e.native,when); return; }
    if (e.diag_frames<=3 || e.diag_frames%30==0)                   // low-level differs from the map while a step is in flight
        logf_("par/bl2/ownfluid: core fluid %p (%s, frame %u): count %u, waiting adds %u, id map %u, low-level %u, step in flight %d; "
              "adds between simulate and fetch so far %ld",e.native,when,e.diag_frames,c[0],c[1],c[2],c[3],core_in_step(e.native),g_adds_in_sim);
}
void post_note(Entry& e,uint32_t& counter,uint32_t kind,uint32_t id) { if (!counter++ && !e.post_first_kind) { e.post_first_kind=kind; e.post_first_id=id; } }
// The game's view after a handover: called from the forward vtable's addParticles and after each fetch of a handed-over fluid.
// The game may move its buffers after the handover (its setters then go straight to the core's fluid), so the audit asks the
// core's fluid where they are now instead of trusting what ours recorded.
void post_created(Entry& e,uint32_t from,uint32_t count) {
    if (e.ledger.empty() || !e.native) return;
    IdData c; call<IdData*>(e.native,12,&c); if (!c.ids) return;
    for (uint32_t i=from;i<from+count;++i) {
        const uint32_t id=*(const uint32_t*)((const char*)c.ids+i*c.stride); if (id>=e.ledger.size()) continue;
        if (e.ledger[id]) post_note(e,e.post_created_held,1,id); e.ledger[id]=1; e.throwaway[id]=0;
    }
}
// The reads, separately so a fault is caught (no C++ objects here). Counts above the fluid's capacity are reported, not walked.
int post_reads(Entry& e,const IdData& d,const ParticleData& w,uint32_t cap) {
  __try {
    const uint32_t deletions=d.count && *d.count!=~0u?*d.count:0;   // BL2 writes 0xFFFFFFFF there for "none"
    if (deletions>cap) return 1;
    if (w.count && *w.count>cap) return 2;
    if (d.ids) for (uint32_t i=0;i<deletions;++i) {
        const uint32_t id=*(const uint32_t*)((const char*)d.ids+i*d.stride); if (id>=e.ledger.size()) continue;
        if (e.ledger[id]) e.ledger[id]=0; else if (e.throwaway[id]) { e.throwaway[id]=0; ++e.post_throwaways; } else post_note(e,e.post_deleted_unknown,2,id);
    }
    if (w.count && w.id) for (uint32_t i=0;i<*w.count;++i) {
        const uint32_t id=*(const uint32_t*)((const char*)w.id+i*w.id_stride);
        if (id>=e.ledger.size() || (!e.ledger[id] && !e.throwaway[id])) post_note(e,e.post_row_unknown,3,id);
    }
    return 0;
  } __except(EXCEPTION_EXECUTE_HANDLER) { return 3; }
}
void delete_throwaways(Entry& e) {
    if (e.pending_throwaways.empty() || !e.native) return;
    const size_t n=std::min<size_t>(128,e.pending_throwaways.size());
    std::vector<uint32_t> ids(e.pending_throwaways.end()-n,e.pending_throwaways.end()),flags(n,FP_DELETE);
    e.pending_throwaways.resize(e.pending_throwaways.size()-n);
    UpdateData u{}; u.count=(uint32_t)n; u.flags=flags.data(); u.ids=ids.data(); u.flags_stride=u.ids_stride=4;
    call<void>(e.native,17,&u);
}
void post_fetch(Entry& e) {
    if (e.ledger.empty() || !e.native) return;
    IdData d; call<IdData*>(e.native,10,&d); ParticleData w; call<ParticleData*>(e.native,8,&w);
    const uint32_t cap=(uint32_t)e.ledger.size();
    if (const int bad=post_reads(e,d,w,cap)) {
        static const char* why[]={"","deletion count above capacity","row count above capacity","read fault"};
        logf_("par/bl2/ownfluid: AUDIT STOPPED for fluid %p (%s): deletions %u at %p stride %u, rows %u at %p stride %u, capacity %u; "
              "game buffers when handed over: deletions at %p, rows at %p",e.ours,why[bad],d.count?*d.count:0,d.ids,d.stride,
              w.count?*w.count:0,w.id,w.id_stride,cap,e.ours->cfg.deletion.ids,e.ours->cfg.write.id);
        e.ledger.clear(); return;
    }
    const uint32_t total=e.post_created_held+e.post_deleted_unknown+e.post_row_unknown;
    if (total!=e.post_logged) {
        static const char* kinds[]={"","the core created an id the game still held","the core deleted an id the game did not hold",
                                    "the core published a row the game did not hold"};
        logf_("par/bl2/ownfluid: CONTRACT VIOLATION after handover, fluid %p: %u created while held, %u unknown deletions, %u unknown rows "
              "(%u throwaway deletions as expected); first: %s (id %u)",e.ours,e.post_created_held,e.post_deleted_unknown,e.post_row_unknown,
              e.post_throwaways,kinds[e.post_first_kind<4?e.post_first_kind:0],e.post_first_id);
        e.post_logged=total;
    }
}
uint32_t __fastcall forward_add(Fluid* f,void*,const ParticleData& in,bool append) {   // slot 5 of the forward vtable
    IdData c; call<IdData*>(f->forward,12,&c); const uint32_t before=append && c.count?*c.count:0;
    if (g_in_sim) InterlockedIncrement(&g_adds_in_sim);
    const uint32_t added=call<uint32_t>(f->forward,5,&in,append);
    Lock lock; if (Entry* e=find(f)) post_created(*e,before,added);
    return added;
}

void report_audit(Entry& e) {
    const Fluid::Audit& a=e.ours->audit; const uint32_t total=a.created_twice+a.deleted_unknown+a.row_unknown+a.rows_over+a.packet_id_over;
    if (total==e.audit_logged) return;
    static const char* kinds[]={"","an id created while the game still held it","a deletion of an id the game did not hold",
                                "a row the game did not hold","more rows than capacity","a packet id past the limit"};
    logf_("par/bl2/ownfluid: CONTRACT VIOLATION in fluid %p: %u created twice, %u unknown deletions, %u unknown rows, %u over capacity, "
          "%u packet ids over; first: %s (id %u)",e.ours,a.created_twice,a.deleted_unknown,a.row_unknown,a.rows_over,a.packet_id_over,
          kinds[a.first_kind<6?a.first_kind:0],a.first_id);
    e.audit_logged=total;
}

void after_fetch(void* scene,double core_ms) {
    Lock lock; auto it=g_scenes.find(scene); if (it==g_scenes.end()) return;
    Timing& t=g_time; const bool flew=g_flight_scene==scene;
    if (flew) land(t);
    bool own=false;
    for (size_t i=0;i<g_entries.size();++i) {                     // (finishing a transfer does not add or remove entries)
        Entry* e=g_entries[i].get(); if (e->scene!=scene) continue;
        if (e->forwarded) { log_core_counts(*e,"forwarded"); post_fetch(*e); delete_throwaways(*e); continue; }
        if (e->transfer.active) { log_core_counts(*e,"copying"); transfer_frame(*e); continue; }
        const Job* job=nullptr; if (flew) for (const Job& j:g_stepper->jobs) if (j.e==e) job=&j;
        if (job && !job->ok) { switch_off("a fluid step faulted"); begin_transfer(*e,"step fault"); continue; }
        if (!e->keep_ours) {
            if (g_off) { begin_transfer(*e,"preview off"); continue; }
            if (!requested()) { begin_transfer(*e,"left Mode 3"); continue; }
        }
        own=true;
        if (!job) continue;                                        // created during the flight: stepped from the next simulate on
        e->ours->publish(); report_audit(*e);
        const unsigned n=e->ours->live_count(); ++t.fluids; t.particles+=n; t.peak=std::max(t.peak,n);
        t.step_ms+=job->ms; t.step_max=std::max(t.step_max,job->ms);
        if (e->ours->cfg.visual.enabled) {
            const Fluid::VisualStats& v=e->ours->visual_stats; t.sleeping+=v.sleeping; t.active+=v.active; t.sph+=v.sph;
            t.visual_hz+=v.hz; ++t.visual_fluids;
        }
        Fluid::Times& ph=e->ours->times; t.phases.density+=ph.density; t.phases.forces+=ph.forces; t.phases.collide+=ph.collide; t.phases.sort+=ph.sort; ph=Fluid::Times{};
    }
    if (!own) return;
    LARGE_INTEGER t0; QueryPerformanceCounter(&t0);                 // the collision world for the next step
    for (auto& l:it->second.links) {
        const int change=seh_update(l.get());
        if (change<0) { switch_off("reading the scene failed"); break; }
        t.dynamic_rereads+=change==scene_link::Link::dynamic_reread; t.static_rereads+=change==scene_link::Link::static_reread;
    }
    const double scene_ms=ms_since(t0);
    ++t.fetches; t.core_ms+=core_ms; t.core_max=std::max(t.core_max,core_ms); t.scene_ms+=scene_ms; t.scene_max=std::max(t.scene_max,scene_ms);
    report_timing();
    if (!g_dumped && g_snapshot) {                                  // one replay snapshot per session, once the scene holds real work
        unsigned total=0; for (auto& e:g_entries) if (e->scene==scene && !e->forwarded) total+=e->ours->live_count();
        if (total>=5000) { g_dumped=true; dump(scene); }
    }
}

void __fastcall hook_simulate(void* scene,void*,float dt) {
    g_in_sim=1; real_simulate(scene,nullptr,dt);                    // the core's own simulation starts first
    Lock lock; if (g_flight_scene==scene || !g_scenes.count(scene)) return;
    if (g_flight_scene) land(g_time);                               // another scene's flight was never fetched
    g_stepper->jobs.clear();
    for (auto& e:g_entries) if (e->scene==scene && !e->forwarded && !e->transfer.active && (e->keep_ours || (!g_off && requested()))) {
        e->ours->begin_flight(); g_stepper->jobs.push_back({e.get(),dt,true,0});
    }
    if (g_stepper->jobs.empty()) return;
    const float budget=6.f/(float)g_stepper->jobs.size();        // share the soft scene budget across fluids
    for (Job& j:g_stepper->jobs) j.e->ours->cfg.visual.budget_ms=budget;
    g_flight_scene=scene; g_stepper->launch();
}
bool __fastcall hook_fetch(void* scene,void*,unsigned status,bool block,unsigned* error) {
    LARGE_INTEGER t0; QueryPerformanceCounter(&t0);
    const bool done=real_fetch(scene,nullptr,status,block,error);
    if (done) { g_in_sim=0; after_fetch(scene,ms_since(t0)); }
    return done;
}
void forget(Entry* e) {                                            // caller holds the lock; the standby is the core's to release
    if (g_flight_scene==e->scene) land(g_time);
    drop_job(e);
    e->ours->destroy(); ++g_released;
    void* scene=e->scene;
    for (size_t i=0;i<g_entries.size();++i) if (g_entries[i].get()==e) { g_entries.erase(g_entries.begin()+i); break; }
    bool left=false; for (auto& x:g_entries) left|=x->scene==scene;
    if (!left) g_scenes.erase(scene);                              // its collision geometry goes too
}
void __fastcall hook_release(void* scene,void*,void* fluid) {
    void* native=nullptr; bool ours=false;
    {
        Lock lock;
        if (Entry* e=find(fluid)) { ours=true; native=e->native; forget(e); }
        else for (auto& e:g_entries) if (e->native==fluid) {         // the game found a standby through NxScene::getFluids
            e->native=nullptr; logf_("par/bl2/ownfluid: the game released the standby of fluid %p directly",e->ours);
        }
    }
    if (!ours) real_release(scene,nullptr,fluid);
    else if (native) real_release(scene,nullptr,native);
    if (ours && (g_released<=3 || g_released%50==0)) {
        char census[512]; int n=0; volatile long* c=slot_calls();
        for (unsigned k=0;k<kSlots && n<(int)sizeof(census)-24;++k) if (c[k]) n+=sprintf(census+n," %u:%ld",k,c[k]);
        logf_("par/bl2/ownfluid: released fluid %p (%u created, %u handed over, %u released); NxFluid slot calls:%s",fluid,g_created,g_handed,g_released,census);
    }
}
void __fastcall hook_release_scene(void* sdk,void*,void* scene) {
    {
        Lock lock;
        for (size_t i=g_entries.size();i-->0;) if (g_entries[i]->scene==scene) forget(g_entries[i].get());
        if (g_flight_scene==scene) land(g_time);
    }
    real_release_scene(sdk,nullptr,scene);
}

bool hook_scene(void* scene) {                                       // once: the scene class's vtable (and the SDK's) in the core
    void** vt=*(void***)scene;
    if (g_scene_vt) return vt==g_scene_vt;
    void* sdk=NxGetPhysicsSDK(); void** svt=sdk?*(void***)sdk:nullptr;
    if (!in_core(vt) || !svt || !in_core(svt) || !in_core(vt[kSceneRelease]) || !in_core(vt[kSceneSimulate]) || !in_core(vt[kSceneFetch]) ||
        !in_core(svt[kSdkReleaseScene])) { switch_off("scene or SDK vtable is not the core's"); return false; }
    if (!patch(&vt[kSceneRelease],(void*)hook_release,(void**)&real_release) || !patch(&vt[kSceneSimulate],(void*)hook_simulate,(void**)&real_simulate) ||
        !patch(&vt[kSceneFetch],(void*)hook_fetch,(void**)&real_fetch) || !patch(&svt[kSdkReleaseScene],(void*)hook_release_scene,(void**)&real_release_scene)) {
        switch_off("cannot patch the scene vtable"); return false;
    }
    g_scene_vt=vt; g_sdk_vt=svt;
    logf_("par/bl2/ownfluid: scene simulate/fetchResults/releaseFluid and SDK releaseScene wrapped");
    return true;
}

scene_link::Link* link_for(void* scene,uint16_t group) {
    SceneState& st=g_scenes[scene];
    for (auto& l:st.links) if (l->group()==group) return l.get();
    st.links.emplace_back(new scene_link::Link(scene,scene_link::Slots(),group));
    scene_link::Link* l=st.links.back().get();
    if (!seh_rebuild(l)) { switch_off("reading the scene failed"); st.links.pop_back(); return nullptr; }
    const auto& s=l->stats;
    logf_("par/bl2/ownfluid: scene %p group %u: %u actors, %u shapes -> %u planes, %u spheres, %u boxes, %u capsules, %u triangles "
          "(%u meshes, %u convexes, %u cells, %u huge), %u dynamic, %u drains; left out %u by flags, %u by group, %u heightfield/wheel; %u kinematic meshes fixed",
          scene,group,s.actors,s.shapes,s.planes,s.spheres,s.boxes,s.capsules,s.triangles,s.meshes,s.convexes,(unsigned)l->world.cells(),
          (unsigned)l->world.huge_triangles(),s.dynamic,s.drains,s.skipped_flags,s.skipped_group,s.skipped_type,s.dynamic_meshes);
    return l;
}
} // namespace

extern "C" int par_bl2_ownfluid_install(unsigned char* core) {
    char hybrid[8]; if (GetEnvironmentVariableA("PXPAR_BL2_HYBRID",hybrid,sizeof(hybrid)) && !strcmp(hybrid,"1")) return 0;
    char v[8]; if (!GetEnvironmentVariableA("PXPAR_BL2_OWNFLUID",v,sizeof(v)) || strcmp(v,"1")) return 0;
    if (g_armed) return 1;
    InitializeCriticalSection(&g_lock);
    { LARGE_INTEGER hz; QueryPerformanceFrequency(&hz); g_ms_per_tick=1000.0/hz.QuadPart; }
    g_core=core; g_core_size=((IMAGE_NT_HEADERS32*)(core+((IMAGE_DOS_HEADER*)core)->e_lfanew))->OptionalHeader.SizeOfImage;
    if (!(g_forward_vt=make_forward_vt())) { logf_("par/bl2/ownfluid: no memory for the forwarding thunks - preview off"); return 0; }
    g_stepper=new Stepper;
    g_forward_vt[5]=(void*)forward_add;                              // the handed-over fluid's creations go through the audit
    { char w[8]; g_snapshot=GetEnvironmentVariableA("PXPAR_BL2_OWNFLUID_SNAPSHOT",w,sizeof(w)) && !strcmp(w,"1"); }
    { char w[8]; g_visual=!(GetEnvironmentVariableA("PXPAR_BL2_OWNFLUID_VISUAL",w,sizeof(w)) && !strcmp(w,"0")); }
    g_armed=true; logf_("par/bl2/ownfluid: own Mode 3 fluid preview armed (PXPAR_BL2_OWNFLUID=1): fluids created in Mode 3 are simulated by UnhobbleX");
    return 1;
}

// Called by the createFluid hook before the core's own createFluid. Returns the fluid to give the game, or NULL for "use the core".
extern "C" void* par_bl2_ownfluid_create(void* scene,void* desc,CreateFn native_create) {
    if (!g_armed || g_off || !requested() || !scene || !desc) return nullptr;
    const uint32_t method=at<uint32_t>(desc,d_method);
    if (method!=SPH && method!=NO_INTERACTION) return nullptr;      // mixed mode stays with the core
    Lock lock;
    if (!hook_scene(scene)) return nullptr;
    void* sdk=NxGetPhysicsSDK(); const float packets=call<float>(sdk,kSdkParameter,kMaxPackets);
    scene_link::Link* link=link_for(scene,at<uint16_t>(desc,d_group)); if (!link) return nullptr;

    // The standby: the core's fluid from the same descriptor, but without its initial particles and writing into our counters.
    std::unique_ptr<Entry> e(new Entry);
    unsigned char saved_initial[64],saved_out[d_flags-d_write]; unsigned char* d=(unsigned char*)desc;
    memcpy(saved_initial,d+d_initial,sizeof(saved_initial)); memcpy(saved_out,d+d_write,sizeof(saved_out));
    ParticleData quiet{}; quiet.count=&e->standby_count; quiet.pos=&e->standby_row.x; quiet.pos_stride=12; const ParticleData no_initial{};
    IdData created{&e->standby_created,e->standby_ids,4,nullptr},deleted{&e->standby_deleted,e->standby_ids,4,nullptr};
    PacketData pk{&e->standby_packet,&e->standby_packets};
    memcpy(d+d_initial,&no_initial,sizeof(no_initial)); memcpy(d+d_write,&quiet,sizeof(quiet));
    memcpy(d+d_deletion,&deleted,sizeof(deleted)); memcpy(d+d_creation,&created,sizeof(created)); memcpy(d+d_packets,&pk,sizeof(pk));
    void* native=native_create(scene,nullptr,desc);
    memcpy(d+d_initial,saved_initial,sizeof(saved_initial)); memcpy(d+d_write,saved_out,sizeof(saved_out));
    if (!native) { logf_("par/bl2/ownfluid: the core refused the standby fluid - this one stays the core's"); return nullptr; }

    Config c=from_desc(desc,link->gravity(),(uint32_t)packets);
    c.visual.enabled=g_visual;
    if (!g_pool) g_pool.reset(new Pool((unsigned)std::max(1,std::min(32,g_ctl->threads))));
    e->ours=Fluid::create(c,&link->world,scene,g_pool.get()); e->native=native; e->scene=scene; e->link=link;
    Fluid* ours=e->ours; g_entries.push_back(std::move(e)); ++g_created;
    logf_("par/bl2/ownfluid: fluid %p (max %u, %s, kernel %.2f, %.2f per m) simulated by UnhobbleX; standby %p, %u threads",
          ours,c.max_particles,c.method==SPH?"SPH":"no interaction",c.kernel_mult,c.rest_ppm,native,g_pool->threads());
    if (c.visual.enabled) logf_("par/bl2/ownfluid: visual solver: 30 Hz active / 15 Hz slow, sleeping puddles, at most %u SPH particles and %u neighbours, 6 ms soft scene budget",
                               c.visual.sph_limit,c.visual.neighbours);
    return ours;
}

// 1 if the game's fluid object is one of ours that UnhobbleX still simulates.
extern "C" int par_bl2_ownfluid_owns(void* fluid) {
    if (!g_armed) return 0;
    Lock lock; Entry* e=find(fluid); return e && !e->forwarded;
}

// Called by the two verified emitter-capacity hooks. Publish the actual renderer ceiling to the worker with an atomic store;
// the step's priority recycling must leave birth room below this ceiling, even when the fluid allocation is larger.
extern "C" unsigned par_bl2_ownfluid_render_limit(void* fluid,unsigned authored) {
    if (!g_armed || !authored || authored>60000) return 0;
    Lock lock; Entry* e=find(fluid);
    if (!e || e->forwarded) return 0;
    const unsigned ceiling=std::min(authored,e->ours->cfg.max_particles);
    e->ours->set_render_ceiling(ceiling); return ceiling;
}
