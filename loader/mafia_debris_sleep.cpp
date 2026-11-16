// Mafia II / verified 2010 core only. Keep native particles and lifetimes;
// persist settled debris between native support probes instead of repeating
// mesh collisions. Conservative reuse and forced-age debug modes are retained.
#define NOMINMAX
#include <windows.h>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <malloc.h>
#include <cstdio>
#include "mafia_update_policy.h"
extern "C" {
#include "par_ctl.h"
#include "par_calls.h"
}
extern "C" void logf_(const char*, ...);
extern "C" void mafia_debris_poll(void);

namespace {
typedef void (__fastcall *PacketFn)(void*,void*,void*,void*,void*,void*,void*,void*,void*);
PacketFn original;
void native_collision(void* self,void* edx,void* pkt,void* particles,void* a2,void* a3,void* a4,void* context,void* transforms,unsigned purpose=PCOLL_AWAKE) {
    LONGLONG start=par_call_begin();original(self,edx,pkt,particles,a2,a3,a4,context,transforms);
    if(start){unsigned char* cell=*(unsigned char**)((unsigned char*)pkt+0x30);par_call_end(start,PCALL_NATIVE_COLLISION,particles,cell?*(unsigned short*)(cell+6):0,cell?*(unsigned short*)(cell+8):0,purpose);}
}
const unsigned slots=65536, ways=4, limit=300, deep_limit=1024;
struct Entry {
    volatile LONG busy; volatile uintptr_t owner; volatile unsigned id; volatile DWORD stamp;
    unsigned epoch;DWORD born,resting_since,due;bool asleep;uint64_t shapes,parameters;float dt;
    float pos[3],input[3],life,dwell,refresh;
    MafiaCollisionRate rate;uint64_t rate_geometry;
};
Entry entries[slots];
// A validated hint into the existing four-way table. Entries never move; a
// stale hint only costs the original search, and never changes victim policy.
volatile unsigned fast_slots[slots];
bool cheap_bookkeeping=true;
struct LookupWork {unsigned hits=0,misses=0;};
__declspec(align(8)) volatile LONG64 lookup_hits=0,lookup_misses=0;
volatile LONG epoch=1,active=0;
__declspec(align(8)) volatile LONG64 skipped=0,checked=0,rechecks=0,disturbed=0,identity_ok=0,geometry_ok=0,parameters_ok=0,coherent_count=0,settled_count=0;
void add(volatile LONG64* value,LONG64 count){InterlockedExchangeAdd64(value,count);}
bool fixture;
bool owns_status; // Last Light: no cloth bridge reports Enhanced, so this hook does
// Last Light statistics (PXPAR_LL_SLEEPSTAT=1): output speed and displacement since the last stored position after a native
// collision, for support probes and for awake contact rows; buckets <.05 <.1 <.2 <.5 <1 >=1 (speed) and <.01 <.02 <.05 <.1 <.2 >=.2 (distance).
bool ll_stat;
// Stillness (squared): output speed and step displacement that count as resting, and the displacement that wakes a sleeper.
// Mafia II's values; ll_debris_install sets Last Light's. still_vy > 0: still_v2 limits only the horizontal speed and the
// vertical (y) speed may be up to still_vy - a resting Last Light particle keeps most of one step of gravity (0.05-0.1 down).
float still_v2=.0025f,still_d2=.0001f,wake_d2=.0001f,still_vy=0;
bool resting_speed(const float* v){return still_vy>0?v[0]*v[0]+v[2]*v[2]<=still_v2 && fabsf(v[1])<=still_vy:v[0]*v[0]+v[1]*v[1]+v[2]*v[2]<=still_v2;}
__declspec(align(8)) volatile LONG64 st_probe_v[6],st_probe_d[6],st_probe_nocontact,st_awake_v[6],st_awake_d[6],st_awake_nocontact;
bool contact(const unsigned char* p);
int bucket(float x,const float* edges){int k=0;while(k<5 && x>=edges[k])++k;return k;}
const float v_edges[5]={.01f,.02f,.05f,.1f,.2f},d_edges[5]={.0005f,.001f,.002f,.005f,.01f};
__declspec(align(8)) volatile LONG64 st_probe_h[6],st_awake_h[6],st_probe_dt_us,st_probe_n;
void sleep_stat(const unsigned char* p,const float* old,bool probe) {
    if(!contact(p)){InterlockedIncrement64(probe?&st_probe_nocontact:&st_awake_nocontact);return;}
    const float* v=(const float*)(p+16);const float* x=(const float*)p;
    float dx=x[0]-old[0],dy=x[1]-old[1],dz=x[2]-old[2];
    InterlockedIncrement64(&(probe?st_probe_v:st_awake_v)[bucket(fabsf(v[1]),v_edges)]);                    // vertical (y up)
    InterlockedIncrement64(&(probe?st_probe_h:st_awake_h)[bucket(sqrtf(v[0]*v[0]+v[2]*v[2]),v_edges)]);       // horizontal
    InterlockedIncrement64(&(probe?st_probe_d:st_awake_d)[bucket(sqrtf(dx*dx+dy*dy+dz*dz),d_edges)]);
}
bool force_deep,settled_deep;
bool collision_rate=false;
__declspec(align(8)) volatile LONG64 rate_skipped=0,rate_native=0,rate_recoveries=0,rate_fragmented=0;
__declspec(align(8)) volatile LONG64 deep_checked=0,deep_slept=0,deep_entered=0,deep_bypassed=0,deep_busy=0,deep_rechecks=0,deep_wakes=0,deep_wake_velocity=0,deep_wake_position=0,deep_wake_support=0;
__declspec(align(8)) volatile LONG64 deep_native_calls=0,deep_probe_calls=0,deep_probe_deferred=0,deep_complex_clones=0,deep_guards[11]={};
volatile LONG deep_max_shapes=0;
Entry* acquire(void* owner,unsigned id,DWORD now,LookupWork* work=nullptr) {
    unsigned key=(((unsigned)(uintptr_t)owner>>4)*2654435761u)^(id*2246822519u);
    unsigned hint=key&(slots-1);
    if(cheap_bookkeeping) {
        unsigned index=fast_slots[hint];
        if(index && index<=slots) {
            Entry& e=entries[index-1];
            if(e.owner==(uintptr_t)owner && e.id==id) {
                if(InterlockedCompareExchange(&e.busy,1,0))return nullptr;
                if(e.owner==(uintptr_t)owner && e.id==id){if(work)++work->hits;return &e;}
                InterlockedExchange(&e.busy,0);
            }
        }
        if(work)++work->misses;
    }
    unsigned base=(key%(slots/ways))*ways;unsigned victim=base;DWORD oldest=0;
    for(unsigned i=base;i<base+ways;++i) {
        Entry& e=entries[i];
        if(e.owner==(uintptr_t)owner && e.id==id) {
            if(InterlockedCompareExchange(&e.busy,1,0))return nullptr;
            if(cheap_bookkeeping)fast_slots[hint]=i+1;
            return &e;
        }
        DWORD age=now-e.stamp;if(!e.busy && (age>=oldest || !e.owner)){oldest=age;victim=i;}
    }
    Entry& e=entries[victim];if(InterlockedCompareExchange(&e.busy,1,0))return nullptr;
    if(cheap_bookkeeping)fast_slots[hint]=victim+1;
    return &e;
}
float input_scale(float dt,float previous) {
    return cheap_bookkeeping && dt==previous?1.f:dt/previous;
}
uint64_t hash(const void* data,unsigned n,uint64_t h=1469598103934665603ULL) {
    const unsigned char* b=(const unsigned char*)data;
    for(unsigned i=0;i<n;++i){h^=b[i];h*=1099511628211ULL;}return h;
}
float length2(const float* a){return a[0]*a[0]+a[1]*a[1]+a[2]*a[2];}
float distance2(const float* a,const float* b){float x=a[0]-b[0],y=a[1]-b[1],z=a[2]-b[2];return x*x+y*y+z*z;}
bool finite3(const float* a){return std::isfinite(a[0])&&std::isfinite(a[1])&&std::isfinite(a[2]);}
bool contact(const unsigned char* p){unsigned f=*(const unsigned short*)(p+46);return (f&3)==1;}

// Only stable static support is eligible. Include the native transform bytes and
// physical coefficients so moving/changed geometry forces the original checks.
bool collision_geometry(void* packet,void* transforms,void* self,uint64_t& value) {
    unsigned n=transforms?*(unsigned*)((unsigned char*)transforms+8):0;
    void* data=transforms?*(void**)transforms:nullptr;
    if(!data || !n || n>4096)return false;
    value=hash(data,n*56);value=hash(self,0x3c,value);
    value=hash((unsigned char*)self+0x44,0x14,value);
    unsigned char* head=(unsigned char*)packet+0x38;unsigned char* previous=head;unsigned count=0;
    for(unsigned char* node=*(unsigned char**)(head+4);node!=head;node=*(unsigned char**)(node+4)) {
        if(!node || ++count>4096 || *(unsigned char**)node!=previous)return false;
        value=hash(node+8,8,value);previous=node;
    }
    return count && *(unsigned char**)head==previous;
}

// A resting spatial cell shares a support deadline. This replaces independent
// per-ID probes with contiguous native ranges, keeping the original row indices.
const unsigned probe_period=2000,probe_budget=64,probe_max_deferral=500;
DWORD probe_deadline(void* owner,const unsigned char* cell,DWORD now,unsigned minimum_delay) {
    unsigned key=((unsigned)(uintptr_t)owner>>3)*2654435761u;
    for(unsigned i=0;i<3;++i)key=(key^((const unsigned short*)cell)[i])*2246822519u;
    unsigned delay=(key%probe_period+probe_period-now%probe_period)%probe_period;
    if(delay<minimum_delay)delay+=probe_period;
    return now+delay;
}
void shape_event(void* owner,unsigned count,unsigned capacity,unsigned reason) {
    LONG old=InterlockedCompareExchange(&deep_max_shapes,0,0);
    while(count>(unsigned)old){LONG seen=InterlockedCompareExchange(&deep_max_shapes,(LONG)count,old);if(seen==old)break;old=seen;}
    if(count>128 || reason)par_call_end(par_call_begin(),PCALL_PACKET_SHAPES,owner,count,capacity,reason);
}
void bypass(void* owner,unsigned n,unsigned first,unsigned reason) {
    add(&deep_bypassed,n);if(reason<11)add(&deep_guards[reason],1);
    par_call_end(par_call_begin(),PCALL_BYPASS,owner,n,first,reason);
}
struct ShapeScratch {
    unsigned char* nodes=nullptr;unsigned capacity=0;bool busy=false;
    ~ShapeScratch(){_aligned_free(nodes);}
};
thread_local ShapeScratch shape_scratch;
// Native code receives a private list only for partial packets. Scratch grows
// per thread and is released at thread exit; it is never shared with workers.
struct PacketClone {
    unsigned char packet[0x48],cell[16];ShapeScratch* lease=nullptr;
    ~PacketClone(){if(lease)lease->busy=false;}
    unsigned prepare(void* source,const unsigned char* source_cell,void* owner) {
        const unsigned max_shapes=4096;
        if(shape_scratch.busy){shape_event(owner,0,shape_scratch.capacity,PCBY_SCRATCH_BUSY);return PCBY_SCRATCH_BUSY;}
        lease=&shape_scratch;lease->busy=true;
        unsigned char* head=(unsigned char*)source+0x38;unsigned char* previous=head;
        unsigned count=0;
        for(unsigned char* node=*(unsigned char**)(head+4);node!=head;node=*(unsigned char**)(node+4)) {
            if(count==max_shapes){shape_event(owner,count+1,lease->capacity,PCBY_SHAPE_LIMIT);return PCBY_SHAPE_LIMIT;}
            if(!node || *(unsigned char**)node!=previous){shape_event(owner,count,lease->capacity,PCBY_SHAPE_LINKS);return PCBY_SHAPE_LINKS;}
            ++count;previous=node;
        }
        if(*(unsigned char**)head!=previous){shape_event(owner,count,lease->capacity,PCBY_SHAPE_LINKS);return PCBY_SHAPE_LINKS;}
        if(count>lease->capacity) {
            unsigned capacity=lease->capacity?lease->capacity:128;
            while(capacity<count)capacity*=2;
            unsigned char* data=(unsigned char*)_aligned_malloc(capacity*16,16);
            if(!data){shape_event(owner,count,capacity,PCBY_SCRATCH_ALLOC);return PCBY_SCRATCH_ALLOC;}
            _aligned_free(lease->nodes);lease->nodes=data;lease->capacity=capacity;
        }
        memcpy(packet,source,0x44);memcpy(cell,source_cell,10);*(void**)(packet+0x30)=cell;
        unsigned char* clone_head=packet+0x38;previous=clone_head;unsigned j=0;
        for(unsigned char* node=*(unsigned char**)(head+4);node!=head;node=*(unsigned char**)(node+4)) {
            unsigned char* copy=lease->nodes+j++*16;
            memcpy(copy,node,16);*(void**)copy=previous;*(void**)(previous+4)=copy;previous=copy;
        }
        *(void**)(previous+4)=clone_head;*(void**)clone_head=previous;
        if(count>128)add(&deep_complex_clones,1);shape_event(owner,count,lease->capacity,0);return 0;
    }
};

// Persistent resting sleep with grouped, budgeted native support probes. The optional
// forced-age diagnostic ignores contact and wake conditions for comparison.
void deep_packet(void* self,void* edx,void* pkt,void* particles,void* a2,void* a3,void* a4,void* context,void* transforms,
                 unsigned char* cell,unsigned char* begin,unsigned n,unsigned first,float dt) {
    Entry* history[deep_limit];bool frozen[deep_limit],probe[deep_limit],rateSkip[deep_limit];float input[deep_limit][3];unsigned total=0,entered=0,busy=0,rechecked=0,woken=0,wakeVelocity=0,wakePosition=0,wakeSupport=0;
    unsigned deferred=0,nativeCalls=0,probeCalls=0;
    unsigned reduced=0,recovered=0,rateRows=0;uint64_t geometry=0;bool geometryChecked=false,geometryValid=false;
    unsigned generation=(unsigned)InterlockedCompareExchange(&epoch,0,0),now=GetTickCount();
    LookupWork lookup;
    LONGLONG phaseStart=par_call_begin();
    for(unsigned i=0;i<n;++i) {
        unsigned char* p=begin+i*64;unsigned id=*(unsigned short*)(p+44);float life=*(float*)(p+28);
        memcpy(input[i],p+16,12);probe[i]=rateSkip[i]=false;
        Entry* row=history[i]=acquire(particles,id,now,&lookup);frozen[i]=false;if(!row){++busy;continue;}
        bool same=row->owner==(uintptr_t)particles && row->id==id && row->epoch==generation &&
                  now-row->stamp<250 && std::isfinite(life) && life==row->life;
        if(!same){row->born=now;row->resting_since=0;row->asleep=false;mafia_collision_reset(&row->rate);row->rate_geometry=0;}
        bool wasAsleep=row->asleep;
        if(force_deep) {
            bool was_frozen=same && row->asleep;
            frozen[i]=now-row->born>=2000 && finite3((float*)p);
            row->asleep=frozen[i];
            if(frozen[i]&&!was_frozen){memcpy(row->pos,p,12);++entered;}
        } else if(row->asleep) {
            float expected[3]={};if(row->dt>0)for(unsigned k=0;k<3;++k)expected[k]=row->input[k]*input_scale(dt,row->dt);
            // Ignore contact-flag churn until the scheduled native probe.
            // Small gravity/timestep residuals are not meaningful impulses.
            bool moved=!finite3((float*)p)||distance2((float*)p,row->pos)>wake_d2;
            bool impulse=!finite3(input[i])||distance2(input[i],expected)>(.25f+.0625f*length2(expected));
            if(moved||impulse){row->asleep=false;row->resting_since=0;++woken;if(moved)++wakePosition;if(impulse)++wakeVelocity;}
            else if((LONG)(now-row->due)>=0) {
                // A bounded delay prevents a dense cell producing a burst of
                // probes, without postponing motion/impulse wakes above.
                if(rechecked<probe_budget || now-row->due>=probe_max_deferral){probe[i]=true;++rechecked;}
                else {frozen[i]=true;++deferred;}
            }
            else frozen[i]=true;
        }
        if(collision_rate && !force_deep && !frozen[i] && !probe[i] && !row->asleep) {
            bool slow=same && row->dt>0 && finite3((float*)p) && finite3(input[i]) &&
                      length2(input[i])<=2.25f && distance2((float*)p,row->pos)<=.25f*dt*dt;
            // Let native contacts complete the existing settling dwell first.
            // Alternating checks must not continually erase progress to sleep.
            bool staticContact=slow && contact(p) && !row->resting_since;
            if(staticContact && row->rate.age>=.9f && !geometryChecked) {
                geometryChecked=true;geometryValid=collision_geometry(pkt,transforms,self,geometry);
            }
            bool stable=staticContact && geometryValid && row->rate_geometry==geometry;
            // The native input already contains this step's gravity. Compare
            // against the previous input with timestep normalization; comparing
            // against post-contact output falsely treats gravity as an impact.
            float expected[3]={};if(same && row->dt>0)for(unsigned k=0;k<3;++k)expected[k]=row->input[k]*input_scale(dt,row->dt);
            bool impulse=same && (!finite3(input[i]) || distance2(input[i],expected)>.25f+.0625f*length2(expected));
            bool changed=geometryValid && row->rate_geometry && row->rate_geometry!=geometry;
            bool recover=wasAsleep || (same && !slow) || impulse || changed;
            if(recover && row->rate.age>=1 && row->rate.hold<=0)++recovered;
            rateSkip[i]=mafia_collision_skip(&row->rate,dt,stable,recover)!=0;
            if(geometryChecked)row->rate_geometry=geometryValid?geometry:0;
            ++rateRows;if(rateSkip[i])++reduced;
        }
        if(frozen[i])++total;
        row->owner=(uintptr_t)particles;row->id=id;row->epoch=generation;row->stamp=now;row->life=life;
    }
    par_call_end(phaseStart,PCALL_SLEEP_LOOKUP,particles,n,total,busy);
    if(cheap_bookkeeping){add(&lookup_hits,lookup.hits);add(&lookup_misses,lookup.misses);}
    auto collide=[&](void* packet,unsigned start,unsigned end) {
        unsigned support=0;for(unsigned i=start;i<end;++i)if(probe[i])++support;
        unsigned purpose=support==end-start?PCOLL_SUPPORT:support?PCOLL_MIXED:PCOLL_AWAKE;
        native_collision(self,edx,packet,particles,a2,a3,a4,context,transforms,purpose);
        ++nativeCalls;if(purpose==PCOLL_SUPPORT)++probeCalls;
    };
    // Keep exceptions from turning a large native batch into many tiny calls.
    if(reduced) {
        unsigned runs=0;bool previous=false;
        for(unsigned i=0;i<n;++i){bool native=!frozen[i]&&!rateSkip[i];if(native&&!previous)++runs;previous=native;}
        if(runs>8){for(unsigned i=0;i<n;++i)rateSkip[i]=false;add(&rate_fragmented,reduced);reduced=0;}
    }
    unsigned omitted=total+reduced;
    PacketClone clone;
    phaseStart=par_call_begin();
    if(omitted && omitted<n) {
        unsigned reason=clone.prepare(pkt,cell,particles);
        par_call_end(phaseStart,PCALL_SLEEP_PREPARE,particles,n,omitted,reason);
        if(reason) {
            // Nothing has been passed to native code yet. Drop these history
            // observations before the untouched packet takes its native path.
            for(unsigned i=0;i<n;++i)if(history[i]){history[i]->epoch=0;InterlockedExchange(&history[i]->busy,0);}
            bypass(particles,n,first,reason);
            native_collision(self,edx,pkt,particles,a2,a3,a4,context,transforms,PCOLL_FALLBACK);
            add(&deep_native_calls,1);return;
        }
    }
    if(!omitted || omitted==n)par_call_end(phaseStart,PCALL_SLEEP_PREPARE,particles,n,omitted,0);
    if(!omitted)collide(pkt,0,n);
    else for(unsigned i=0;i<n;) {
        if(frozen[i]) {
            unsigned char* p=begin+i*64;memcpy(p,history[i]->pos,12);memset(p+16,0,12);
            *(unsigned short*)(p+60)=0xffff;++i;continue;
        }
        if(rateSkip[i]){*(unsigned short*)(begin+i*64+60)=0xffff;++i;continue;}
        unsigned start=i;while(i<n&&!frozen[i]&&!rateSkip[i])++i;
        *(unsigned short*)(clone.cell+6)=(unsigned short)(i-start);
        *(unsigned short*)(clone.cell+8)=(unsigned short)(first+start);
        collide(clone.packet,start,i);
    }
    phaseStart=par_call_begin();
    DWORD nextProbe=0,nextSleep=0;bool haveProbe=false,haveSleep=false;
    for(unsigned i=0;i<n;++i) {
        Entry* row=history[i];if(!row)continue;unsigned char* p=begin+i*64;
        if(!force_deep && !frozen[i] && !rateSkip[i]) {
            if(ll_stat && (probe[i] || (i&15)==0))sleep_stat(p,row->pos,probe[i]);   // awake rows sampled 1 in 16
            if(ll_stat && probe[i]){InterlockedExchangeAdd64(&st_probe_dt_us,(LONG64)(dt*1e6f));InterlockedIncrement64(&st_probe_n);}
            bool supported=contact(p) && finite3((float*)p) && finite3((float*)(p+16)) && resting_speed((float*)(p+16));
            bool still=supported && distance2((float*)p,row->pos)<=still_d2;
            if(probe[i]) {
                row->asleep=still;
                if(!still){row->resting_since=0;++woken;++wakeSupport;}
                if(!cheap_bookkeeping || !haveProbe){nextProbe=probe_deadline(particles,cell,now,1);haveProbe=true;}
                row->due=nextProbe;
            } else {
                if(!still)row->resting_since=0;
                else if(!row->resting_since)row->resting_since=now;
                bool settled=still && row->resting_since && now-row->resting_since>=250;
                // Age fallback still requires actual static support and low
                // output speed; airborne particles never freeze by age alone.
                if(supported && (settled || now-row->born>=1500)) {
                    if(!cheap_bookkeeping || !haveSleep){nextSleep=probe_deadline(particles,cell,now,500);haveSleep=true;}
                    row->asleep=true;row->due=nextSleep;++entered;
                }
            }
        }
        // Skipped collisions do not establish support; a pending settling dwell
        // is always checked natively above and is never reset merely by cadence.
        if(!frozen[i])memcpy(row->pos,p,12);
        memcpy(row->input,input[i],12);row->dt=dt;
        InterlockedExchange(&row->busy,0);
    }
    add(&deep_checked,n);add(&deep_slept,total);add(&deep_entered,entered);add(&deep_busy,busy);
    add(&deep_rechecks,rechecked);add(&deep_wakes,woken);add(&deep_wake_velocity,wakeVelocity);add(&deep_wake_position,wakePosition);add(&deep_wake_support,wakeSupport);
    add(&deep_native_calls,nativeCalls);add(&deep_probe_calls,probeCalls);add(&deep_probe_deferred,deferred);
    add(&rate_skipped,reduced);add(&rate_native,rateRows-reduced);add(&rate_recoveries,recovered);
    par_call_end(phaseStart,PCALL_SLEEP_FINISH,particles,n,nativeCalls,rechecked);
}

void __fastcall packet_impl(void* self,void* edx,void* pkt,void* particles,void* a2,void* a3,void* a4,void* context,void* transforms) {
    if(owns_status && g_ctl){g_ctl->effects_status=g_ctl->enabled && g_ctl->effects_mode==1?2:1;mafia_debris_poll();}
    if(!g_ctl || !g_ctl->enabled || g_ctl->effects_mode!=1) {
        if(InterlockedExchange(&active,0))InterlockedIncrement(&epoch);
        native_collision(self,edx,pkt,particles,a2,a3,a4,context,transforms);return;
    }
    InterlockedExchange(&active,1);
    unsigned char* cell=*(unsigned char**)((unsigned char*)pkt+0x30);
    unsigned n=cell?*(unsigned short*)(cell+6):0,first=cell?*(unsigned short*)(cell+8):0;
    float dt=*(float*)((unsigned char*)self+0x3c);
    unsigned char* data=particles?*(unsigned char**)((unsigned char*)particles+4):nullptr;
    unsigned nt=transforms?*(unsigned*)((unsigned char*)transforms+8):0;
    void* td=transforms?*(void**)transforms:nullptr;
    if(force_deep||settled_deep) {
        unsigned reason=!data?PCBY_DATA:!n?PCBY_EMPTY:n>deep_limit?PCBY_SIZE:first+n>65535?PCBY_INDEX:
                        (!std::isfinite(dt)||dt<=0||dt>1.f)?PCBY_TIMESTEP:0;
        if(!reason){deep_packet(self,edx,pkt,particles,a2,a3,a4,context,transforms,cell,data+first*64,n,first,dt);return;}
        bypass(particles,n,first,reason);
        native_collision(self,edx,pkt,particles,a2,a3,a4,context,transforms,PCOLL_FALLBACK);add(&deep_native_calls,1);return;
    }
    // A large/malformed or shape-less packet always follows the native path.
    if(!data || !n || n>limit || first+n>65535 || !std::isfinite(dt) || dt<=0 || dt>.05f || !nt || nt>128 || !td) {
        native_collision(self,edx,pkt,particles,a2,a3,a4,context,transforms);return;
    }
    unsigned char* begin=data+first*64;bool any_static=false;
    for(unsigned i=0;i<n;++i)if(contact(begin+i*64)){any_static=true;break;}
    if(!any_static){native_collision(self,edx,pkt,particles,a2,a3,a4,context,transforms);return;}
    uint64_t geometry=hash(td,nt*56);
    unsigned char* head=(unsigned char*)pkt+0x38;
    unsigned seen=0;
    for(unsigned char* node=*(unsigned char**)(head+4);node!=head;node=*(unsigned char**)(node+4)) {
        if(++seen>128){native_collision(self,edx,pkt,particles,a2,a3,a4,context,transforms);return;}
        void* shape=*(void**)(node+8);geometry=hash(&shape,sizeof shape,geometry);
        if(!shape){native_collision(self,edx,pkt,particles,a2,a3,a4,context,transforms);return;}
        geometry=hash((unsigned char*)shape+0x10,4,geometry);
        geometry=hash((unsigned char*)shape+0x20,4,geometry);
    }
    if(seen!=nt){native_collision(self,edx,pkt,particles,a2,a3,a4,context,transforms);return;}
    // Timestep and reciprocal timestep vary naturally with the game frame.
    // Preserve physical coefficients/flags in the key, not these clocks.
    uint64_t parameters=hash(self,0x3c);
    parameters=hash((unsigned char*)self+0x44,0x14,parameters);
    unsigned generation=(unsigned)InterlockedCompareExchange(&epoch,0,0),now=GetTickCount();
    float input[limit][3];bool coherent[limit],sleeping[limit],stable[limit];Entry* history[limit];unsigned sleep_count=0,runs=0,nIdentity=0,nGeometry=0,nParameters=0,nCoherent=0,nSettled=0,nRechecked=0,nDisturbed=0;
    for(unsigned i=0;i<n;++i) {
        unsigned char* p=begin+i*64;float* pos=(float*)p;float* velocity=(float*)(p+16);
        unsigned id=*(unsigned short*)(p+44);memcpy(input[i],velocity,12);
        Entry* row=history[i]=contact(p)?acquire(particles,id,now):nullptr;
        bool identity=row && row->owner==(uintptr_t)particles && row->id==id && row->epoch==generation && now-row->stamp<250;
        if(identity)++nIdentity;
        if(identity && row->shapes==geometry)++nGeometry;
        if(identity && row->parameters==parameters)++nParameters;
        float expected[3]={};if(identity && row->dt>0)for(unsigned k=0;k<3;++k)expected[k]=row->input[k]*(dt/row->dt);
        stable[i]=identity && finite3(pos) && finite3(velocity) && contact(p) && distance2(pos,row->pos)<=.000004f && std::isfinite(*(float*)(p+28)) && *(float*)(p+28)<=row->life+.00001f;
        coherent[i]=identity && row->shapes==geometry && row->parameters==parameters && row->dt>0 && finite3(pos) && finite3(velocity) && contact(p) &&
            distance2(pos,row->pos)<=.000004f && distance2(velocity,expected)<=.0004f && std::isfinite(*(float*)(p+28)) && *(float*)(p+28)<=row->life+.00001f;
        if(coherent[i])++nCoherent;
        sleeping[i]=coherent[i] && row->dwell>=.5f && row->refresh<.10f;
        if(sleeping[i])++sleep_count;
        else if(i==0 || sleeping[i-1])++runs;
    }
    // Avoid fragmenting native collision into hundreds of tiny calls.
    if(sleep_count<n && (sleep_count<8 || runs>8)) {
        memset(sleeping,0,n);sleep_count=0;
    }
    add(&checked,n);
    if(!sleep_count)native_collision(self,edx,pkt,particles,a2,a3,a4,context,transforms);
    else {
        // The native particle/contact arrays retain global first/count indices.
        // A private packet/list clone narrows only the awake contiguous ranges.
        unsigned char clone[0x48],clone_cell[16],nodes[128][16];
        memcpy(clone,pkt,0x44);memcpy(clone_cell,cell,10);*(void**)(clone+0x30)=clone_cell;
        unsigned char* clone_head=clone+0x38;unsigned char* previous=clone_head;unsigned j=0;
        for(unsigned char* node=*(unsigned char**)(head+4);node!=head;node=*(unsigned char**)(node+4)) {
            memcpy(nodes[j],node,16);*(void**)nodes[j]=previous;*(void**)(previous+4)=nodes[j];previous=nodes[j++];
        }
        *(void**)(previous+4)=clone_head;*(void**)clone_head=previous;
        for(unsigned i=0;i<n;) {
            if(sleeping[i]) {
                unsigned char* p=begin+i*64;memset(p+16,0,12);
                *(unsigned short*)(p+60)=0xffff; // discard transient contact index
                ++i;continue;
            }
            unsigned start=i;while(i<n && !sleeping[i])++i;
            *(unsigned short*)(clone_cell+6)=(unsigned short)(i-start);
            *(unsigned short*)(clone_cell+8)=(unsigned short)(first+start);
            native_collision(self,edx,clone,particles,a2,a3,a4,context,transforms);
        }
        add(&skipped,sleep_count);
    }
    for(unsigned i=0;i<n;++i) {
        Entry* row=history[i];if(!row)continue;unsigned char* p=begin+i*64;
        if(sleeping[i])row->refresh+=dt;
        else {
            if(coherent[i] && row->dwell>=.5f)++nRechecked;
            if(!coherent[i] && row->dwell>=.5f)++nDisturbed;
            bool settled=stable[i] && finite3((float*)p) && finite3((float*)(p+16)) && contact(p) && length2((float*)(p+16))<=.0025f;
            if(settled)++nSettled;
            row->dwell=settled?row->dwell+dt:0;row->refresh=0;
        }
        row->owner=(uintptr_t)particles;row->id=*(unsigned short*)(p+44);row->epoch=generation;row->stamp=now;row->shapes=geometry;row->parameters=parameters;row->dt=dt;
        memcpy(row->pos,p,12);memcpy(row->input,input[i],12);row->life=*(float*)(p+28);
        InterlockedExchange(&row->busy,0);
    }
    add(&identity_ok,nIdentity);add(&geometry_ok,nGeometry);add(&parameters_ok,nParameters);add(&coherent_count,nCoherent);add(&settled_count,nSettled);add(&rechecks,nRechecked);add(&disturbed,nDisturbed);
    // Fixture-only layout evidence. Public fixture output must agree with this.
    static LONG audit;
    if(fixture && !InterlockedCompareExchange(&audit,1,0)) {
        unsigned* w=(unsigned*)(begin+(n-1)*64);
        logf_("par/mafia/sleep: native row audit %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X",w[0],w[1],w[2],w[3],w[4],w[5],w[6],w[7],w[8],w[9],w[10],w[11],w[12],w[13],w[14],w[15]);
    }
}
void __fastcall packet(void* self,void* edx,void* pkt,void* particles,void* a2,void* a3,void* a4,void* context,void* transforms) {
    LONGLONG start=par_call_begin();packet_impl(self,edx,pkt,particles,a2,a3,a4,context,transforms);
    if(start){unsigned char* cell=*(unsigned char**)((unsigned char*)pkt+0x30);par_call_end(start,PCALL_PACKET,particles,cell?*(unsigned short*)(cell+6):0,cell?*(unsigned short*)(cell+8):0,0);}
}

// The same 2.8 per-packet collision routine (64-byte rows, 300-row chunks,
// packet cell at +30h) sits at 0x19c770 in Mafia II's core and 0x167540 in
// Metro: Last Light's; only the address differs.
bool hook_packet(unsigned char* core,unsigned rva,int test) {
    char flag[8];if(GetEnvironmentVariableA("PXPAR_MAFIA_DEBRIS_SLEEP",flag,sizeof flag)&&flag[0]=='0')return false;
    const unsigned char signature[]={0xb8,0x04,0xe5,0,0,0xe8};
    unsigned char* target=core+rva;
    if(memcmp(target,signature,sizeof signature)){logf_("par/mafia/sleep: collision signature mismatch; native retained");return false;}
    unsigned char* tramp=(unsigned char*)VirtualAlloc(nullptr,16,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE);
    if(!tramp)return false;memcpy(tramp,target,5);tramp[5]=0xe9;*(int*)(tramp+6)=(int)(target+5-(tramp+10));
    par_calls_register(PCALL_PACKET_HOOK);
    fixture=test!=0;original=(PacketFn)tramp;DWORD protection;
    force_deep=GetEnvironmentVariableA("PXPAR_MAFIA_DEEP_SLEEP_2S",flag,sizeof flag)&&flag[0]=='1';
    settled_deep=!(GetEnvironmentVariableA("PXPAR_MAFIA_SETTLED_DEEP_SLEEP",flag,sizeof flag)&&flag[0]=='0');
    cheap_bookkeeping=!(GetEnvironmentVariableA("PXPAR_MAFIA_SLEEP_LOOKUP",flag,sizeof flag)&&flag[0]=='0');
    collision_rate=GetEnvironmentVariableA("PXPAR_MAFIA_UPDATE_RATES",flag,sizeof flag)&&flag[0]=='1';
    if(GetEnvironmentVariableA("PXPAR_MAFIA_COLLISION_RATE",flag,sizeof flag))collision_rate=flag[0]=='1';
    if(!VirtualProtect(target,5,PAGE_EXECUTE_READWRITE,&protection)){original=nullptr;return false;}
    target[0]=0xe9;*(int*)(target+1)=(int)((unsigned char*)packet-(target+5));
    VirtualProtect(target,5,protection,&protection);FlushInstructionCache(GetCurrentProcess(),target,5);
    logf_("par/mafia/sleep: resting contact reuse installed: 0.5 s dwell, 0.1 s native recheck, mode 3 only");
    if(cheap_bookkeeping)logf_("par/mafia/sleep: validated direct history hints, shared packet deadlines and equal-timestep fast path enabled; sleep/wake policy unchanged");
    if(settled_deep&&!force_deep)logf_("par/mafia/deep: settling sleep installed: 0.25 s stable static contact, 1.5 s supported fallback, grouped 2 s support probes (64 rows/packet/visit, at most 0.5 s budget deferral), private shape clones up to 4096 nodes, tolerant velocity/displacement wake; mode 3 only");
    if(force_deep)logf_("par/mafia/deep: DEBUG forced freeze after 2 elapsed seconds from first observation; no support rechecks or force wake; native lifetime/deletion retained; mode 3 only");
    if(collision_rate && settled_deep && !force_deep)logf_("par/mafia/rate: active collision reduction ready: >=1 s simulation grace, stable static support <=0.5 units/s, alternate checks up to 1/30 s; impulses/geometry changes restore checks for 0.5 s; movement/lifetimes unchanged");
    return true;
}
}
extern "C" void mafia_debris_install(unsigned char* core,int test){hook_packet(core,0x19c770,test);}
extern "C" void ll_debris_install(unsigned char* core,const char* dir) {
    if(!hook_packet(core,0x167540,0))return;
    owns_status=true;if(g_ctl)g_ctl->effects_status=1;
    still_vy=.12f;   // measured in the benchmark: probes 90% 0.05-0.1 down, 94% under 0.01 sideways, 87% moved under 0.5 mm
    {char f[MAX_PATH];snprintf(f,sizeof f,"%spar_ll_stillvy.txt",dir?dir:"");FILE* t=fopen(f,"r");   // tuning: the vertical allowance (0 = Mafia II's test)
     if(t){float v;if(fscanf(t,"%f",&v)==1 && v>=0 && v<1)still_vy=v;fclose(t);}}
    logf_("par/ll/sleep: resting = horizontal speed <= %.3f, vertical <= %.3f (0: total speed), step displacement <= %.3f",sqrtf(still_v2),still_vy,sqrtf(still_d2));
    {char v[8];ll_stat=GetEnvironmentVariableA("PXPAR_LL_SLEEPSTAT",v,sizeof v)&&v[0]=='1';}
    {char f[MAX_PATH];snprintf(f,sizeof f,"%spar_sleepstat.txt",dir?dir:"");if(GetFileAttributesA(f)!=INVALID_FILE_ATTRIBUTES)ll_stat=true;}
    if(ll_stat)logf_("par/ll/sleep: statistics on (speed and displacement after native collision, probes and 1 in 16 awake contact rows)");
    char start[MAX_PATH];snprintf(start,sizeof start,"%spar_enhanced.txt",dir?dir:"");
    bool enhanced=GetFileAttributesA(start)!=INVALID_FILE_ATTRIBUTES;
    if(GetEnvironmentVariableA("PXPAR_LL_START_MODE",start,sizeof start))enhanced=!_stricmp(start,"enhanced");
    if(enhanced && g_ctl){g_ctl->enabled=1;g_ctl->effects_mode=1;logf_("par/ll/sleep: starting in Enhanced (par_enhanced.txt / PXPAR_LL_START_MODE)");}
    logf_("par/ll/sleep: Metro: Last Light settled-particle sleep on the shared 2.8 packet routine; Enhanced (mode 3) only");
}
extern "C" void mafia_debris_report(void) {
    if(original && cheap_bookkeeping)logf_("par/mafia/sleep: direct history hits %I64d, searches %I64d",InterlockedCompareExchange64(&lookup_hits,0,0),InterlockedCompareExchange64(&lookup_misses,0,0));
    if(original && (force_deep||settled_deep))logf_("par/mafia/deep: particle visits checked %I64d, frozen %I64d, sleep entries %I64d",InterlockedCompareExchange64(&deep_checked,0,0),InterlockedCompareExchange64(&deep_slept,0,0),InterlockedCompareExchange64(&deep_entered,0,0));
    if(original && (force_deep||settled_deep))logf_("par/mafia/deep: bypassed visits %I64d, busy cache visits %I64d",InterlockedCompareExchange64(&deep_bypassed,0,0),InterlockedCompareExchange64(&deep_busy,0,0));
    if(original && (force_deep||settled_deep))logf_("par/mafia/deep: support probes %I64d, wakes %I64d",InterlockedCompareExchange64(&deep_rechecks,0,0),InterlockedCompareExchange64(&deep_wakes,0,0));
    if(original && settled_deep&&!force_deep)logf_("par/mafia/deep: wake causes velocity %I64d, displacement %I64d, support %I64d",InterlockedCompareExchange64(&deep_wake_velocity,0,0),InterlockedCompareExchange64(&deep_wake_position,0,0),InterlockedCompareExchange64(&deep_wake_support,0,0));
    if(original && (force_deep||settled_deep)) {
        if(collision_rate&&!force_deep)logf_("par/mafia/rate: collision visits skipped %I64d, native %I64d, recoveries %I64d, fragmentation-kept %I64d",InterlockedCompareExchange64(&rate_skipped,0,0),InterlockedCompareExchange64(&rate_native,0,0),InterlockedCompareExchange64(&rate_recoveries,0,0),InterlockedCompareExchange64(&rate_fragmented,0,0));
        logf_("par/mafia/deep: native collision calls %I64d, support-only calls %I64d, budget-deferred visits %I64d",InterlockedCompareExchange64(&deep_native_calls,0,0),InterlockedCompareExchange64(&deep_probe_calls,0,0),InterlockedCompareExchange64(&deep_probe_deferred,0,0));
        logf_("par/mafia/deep: complex shape clones %I64d, maximum cloned/guarded nodes %ld; guards size %I64d, timestep %I64d, data %I64d, index %I64d, shape-limit %I64d, links %I64d, allocation %I64d, scratch-busy %I64d, empty %I64d",InterlockedCompareExchange64(&deep_complex_clones,0,0),InterlockedCompareExchange(&deep_max_shapes,0,0),
              InterlockedCompareExchange64(&deep_guards[PCBY_SIZE],0,0),InterlockedCompareExchange64(&deep_guards[PCBY_TIMESTEP],0,0),InterlockedCompareExchange64(&deep_guards[PCBY_DATA],0,0),InterlockedCompareExchange64(&deep_guards[PCBY_INDEX],0,0),
              InterlockedCompareExchange64(&deep_guards[PCBY_SHAPE_LIMIT],0,0),InterlockedCompareExchange64(&deep_guards[PCBY_SHAPE_LINKS],0,0),InterlockedCompareExchange64(&deep_guards[PCBY_SCRATCH_ALLOC],0,0),InterlockedCompareExchange64(&deep_guards[PCBY_SCRATCH_BUSY],0,0),InterlockedCompareExchange64(&deep_guards[PCBY_EMPTY],0,0));
    }
    if(original)logf_("par/mafia/sleep: particle visits checked %I64d, slept %I64d, support rechecks %I64d, disturbed %I64d",InterlockedCompareExchange64(&checked,0,0),InterlockedCompareExchange64(&skipped,0,0),InterlockedCompareExchange64(&rechecks,0,0),InterlockedCompareExchange64(&disturbed,0,0));
    if(original)logf_("par/mafia/sleep: candidate identity %I64d geometry %I64d parameters %I64d coherent %I64d settled %I64d",InterlockedCompareExchange64(&identity_ok,0,0),InterlockedCompareExchange64(&geometry_ok,0,0),InterlockedCompareExchange64(&parameters_ok,0,0),InterlockedCompareExchange64(&coherent_count,0,0),InterlockedCompareExchange64(&settled_count,0,0));
}

static void ll_stat_report(void) {
    if(!ll_stat)return;
    auto row=[](const char* what,volatile LONG64* h,volatile LONG64* none,const char* unit){
        LONG64 t=*none;for(int k=0;k<6;++k)t+=h[k];if(!t)return;
        logf_("par/ll/stat: %s %I64d: no contact %.1f%%, %s %.1f %.1f %.1f %.1f %.1f %.1f%%",what,t,100.*(*none)/t,unit,
              100.*h[0]/t,100.*h[1]/t,100.*h[2]/t,100.*h[3]/t,100.*h[4]/t,100.*h[5]/t);};
    const char* V="<.01 <.02 <.05 <.1 <.2 >=.2:";const char* D="moved <.0005 <.001 <.002 <.005 <.01 >=.01:";
    row("probes vertical speed",st_probe_v,&st_probe_nocontact,V);row("probes horizontal speed",st_probe_h,&st_probe_nocontact,V);
    row("probes",st_probe_d,&st_probe_nocontact,D);
    row("awake contact vertical speed",st_awake_v,&st_awake_nocontact,V);row("awake contact horizontal speed",st_awake_h,&st_awake_nocontact,V);
    row("awake contact",st_awake_d,&st_awake_nocontact,D);
    if(st_probe_n)logf_("par/ll/stat: probe timestep avg %.2f ms",st_probe_dt_us/1000./st_probe_n);
}
extern "C" void mafia_debris_poll(void) {
    static DWORD last;DWORD now=GetTickCount();
    if(original && now-last>=3000 && (InterlockedCompareExchange64(&checked,0,0)>0 || InterlockedCompareExchange64(&deep_checked,0,0)>0)) {
        last=now;mafia_debris_report();ll_stat_report();
    }
}
