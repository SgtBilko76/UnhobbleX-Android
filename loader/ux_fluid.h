// UnhobbleX own fluid (Mode 3 only): an object the game can call exactly like a PhysX 2.8.4 NxFluid.
//
// The first member is a vtable pointer with the 81 NxFluid slots of the 2.8.4.4 headers (Borderlands 2's 2.8.4.6 core uses the
// same order, see par_bl2_liquid.cpp). Each slot is a __fastcall function with a dummy edx, which is how the loader already
// implements thiscall; methods that return a struct take the hidden return pointer as their first stack argument.
//
// Mode 3's createFluid hook returns this object. Scene hooks step/publish it and a scene link supplies collision geometry.
// The visual solver trades simulation detail for visible particle count; the original solver remains available for comparisons.
//
// Everything a step reads comes from the previous state, and the work is split by particle, so the result does not depend on
// the thread count. It is NOT the PhysX solver: compare it with the native fluid through minisim/ux_fluid_test.cpp.
#pragma once
#if defined(min) || defined(max)
#error "ux_fluid.h: define NOMINMAX before including windows.h"
#endif
#include <intrin.h>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <vector>
#include <algorithm>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <functional>
#include <memory>
#include <unordered_map>
#include <chrono>

namespace ux_fluid {

struct V3 { float x,y,z; };
inline V3 operator+(V3 a,V3 b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
inline V3 operator-(V3 a,V3 b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
inline V3 operator*(V3 a,float s) { return {a.x*s,a.y*s,a.z*s}; }
inline float dot(V3 a,V3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
inline V3 cross(V3 a,V3 b) { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
inline float len(V3 a) { return std::sqrt(dot(a,a)); }
inline V3 vmin(V3 a,V3 b) { return {std::min(a.x,b.x),std::min(a.y,b.y),std::min(a.z,b.z)}; }
inline V3 vmax(V3 a,V3 b) { return {std::max(a.x,b.x),std::max(a.y,b.y),std::max(a.z,b.z)}; }
inline float clampf(float v,float lo,float hi) { return v<lo?lo:v>hi?hi:v; }

// ---- 32-bit PhysX 2.8.4 ABI (sizes and descriptor offsets are checked against sdk284 by minisim/ux_fluid_test.cpp) -------------
struct ParticleData {
    uint32_t* count; float *pos,*vel,*life,*density; uint32_t *id,*flags; float* normal;
    uint32_t pos_stride,vel_stride,life_stride,density_stride,id_stride,flags_stride,normal_stride; const char* name;
};
struct IdData { uint32_t* count; uint32_t* ids; uint32_t stride; const char* name; };
struct Packet { V3 minimum,maximum; uint32_t first,count,id; };
struct PacketData { Packet* packets; uint32_t* count; };
struct UpdateData { uint32_t force_mode,count; float* force; uint32_t *flags,*ids; uint32_t force_stride,flags_stride,ids_stride; };
struct Plane { V3 n; float d; };                   // NxPlane: n.x + d = 0 (shape planes in World use n.x = d, like NxPlaneShapeDesc)
struct GroupsMask { uint32_t bits[4]; };
static_assert(sizeof(ParticleData)==64 && sizeof(IdData)==16 && sizeof(Packet)==36 && sizeof(PacketData)==8 && sizeof(UpdateData)==32,
              "32-bit PhysX ABI");

enum : uint32_t { SPH=1, NO_INTERACTION=2, COLLIDE_STATIC=1, COLLIDE_DYNAMIC=2 };
enum : uint32_t { FF_DISABLE_GRAVITY=1u<<1, FF_TWOWAY=1u<<2, FF_ENABLED=1u<<3, FF_HARDWARE=1u<<4, FF_PRIORITY=1u<<5, FF_PROJECT=1u<<6 };
enum : uint32_t { FP_STATIC=1u<<0, FP_DYNAMIC=1u<<1, FP_SEPARATED=1u<<2, FP_MOTION_LIMIT=1u<<3 };
enum : uint32_t { FP_DELETE=1u<<0 };
enum : uint32_t { FORCE=0, IMPULSE, VELOCITY_CHANGE, SMOOTH_IMPULSE, SMOOTH_VELOCITY_CHANGE, ACCELERATION };

// NxFluidDescBase byte offsets. The BL2 createFluid log reads maxParticles, the multipliers, both methods and flags at these offsets
// from live game descriptors, and they equal the 2.8.4.4 header's; the rest follow the header.
enum DescOffset : unsigned {
    d_initial=0x00, d_max=0x40, d_reserve=0x44, d_rest_ppm=0x48, d_rest_density=0x4C, d_kernel=0x50, d_motion=0x54, d_coll_dist=0x58,
    d_packet_mult=0x5C, d_stiffness=0x60, d_viscosity=0x64, d_surface=0x68, d_damping=0x6C, d_fade_in=0x70, d_ext_acc=0x74,
    d_projection=0x80, d_rest_static=0x90, d_dfric_static=0x94, d_sfric_static=0x98, d_attr_static=0x9C, d_rest_dyn=0xA0,
    d_dfric_dyn=0xA4, d_sfric_dyn=0xA8, d_attr_dyn=0xAC, d_response=0xB0, d_method=0xB4, d_coll_method=0xB8, d_group=0xBC,
    d_groups_mask=0xC0, d_ff_material=0xD0, d_write=0xD4, d_deletion=0x114, d_creation=0x124, d_packets=0x134, d_flags=0x13C
};

struct VisualConfig {
    bool enabled=false;                         // loader enables this for its own Mode 3 fluids only
    float hz=30,slow_hz=15,budget_ms=6,fresh_time=1.2f,sleep_delay=.35f;
    uint32_t sph_limit=4096,neighbours=24;
};
struct Config {
    uint32_t max_particles=32767,reserve=0,packet_mult=16,method=SPH,collision_method=COLLIDE_STATIC|COLLIDE_DYNAMIC,
             flags=FF_ENABLED;
    float rest_ppm=50,rest_density=1000,kernel_mult=2,motion_mult=3.6f,coll_dist_mult=0.1f,stiffness=20,viscosity=6,surface=0,
          damping=0,fade_in=0;
    V3 ext_acc{0,0,0}; Plane projection{{0,0,1},0};
    float rest_static=0.5f,dfric_static=0.05f,sfric_static=0,attr_static=0,rest_dyn=0.5f,dfric_dyn=0.5f,sfric_dyn=0,attr_dyn=0,
          response=0.2f;
    uint16_t group=0,ff_material=0; GroupsMask groups{};
    ParticleData initial{},write{}; IdData deletion{},creation{}; PacketData packets{};
    // Not in the descriptor: the scene's gravity, the SDK's NX_CONSTANT_FLUID_MAX_PACKETS and how many threads to use (0 = auto).
    V3 gravity{0,0,-9.81f}; uint32_t max_packets=924; unsigned threads=0;
    float max_step=2/60.f;      // simulated time per step at most: below 30 fps the fluid runs slower instead of costing more
    VisualConfig visual{};
};

template<class T> T at(const void* p,unsigned off) { T v; memcpy(&v,(const char*)p+off,sizeof(T)); return v; }
inline Config from_desc(const void* d,V3 gravity,uint32_t max_packets) {
    Config c; c.gravity=gravity; c.max_packets=max_packets;
    c.initial=at<ParticleData>(d,d_initial); c.max_particles=at<uint32_t>(d,d_max); c.reserve=at<uint32_t>(d,d_reserve);
    c.rest_ppm=at<float>(d,d_rest_ppm); c.rest_density=at<float>(d,d_rest_density); c.kernel_mult=at<float>(d,d_kernel);
    c.motion_mult=at<float>(d,d_motion); c.coll_dist_mult=at<float>(d,d_coll_dist); c.packet_mult=at<uint32_t>(d,d_packet_mult);
    c.stiffness=at<float>(d,d_stiffness); c.viscosity=at<float>(d,d_viscosity); c.surface=at<float>(d,d_surface);
    c.damping=at<float>(d,d_damping); c.fade_in=at<float>(d,d_fade_in); c.ext_acc=at<V3>(d,d_ext_acc);
    c.projection=at<Plane>(d,d_projection); c.rest_static=at<float>(d,d_rest_static); c.dfric_static=at<float>(d,d_dfric_static);
    c.sfric_static=at<float>(d,d_sfric_static); c.attr_static=at<float>(d,d_attr_static); c.rest_dyn=at<float>(d,d_rest_dyn);
    c.dfric_dyn=at<float>(d,d_dfric_dyn); c.sfric_dyn=at<float>(d,d_sfric_dyn); c.attr_dyn=at<float>(d,d_attr_dyn);
    c.response=at<float>(d,d_response); c.method=at<uint32_t>(d,d_method); c.collision_method=at<uint32_t>(d,d_coll_method);
    c.group=at<uint16_t>(d,d_group); c.groups=at<GroupsMask>(d,d_groups_mask); c.ff_material=at<uint16_t>(d,d_ff_material);
    c.write=at<ParticleData>(d,d_write); c.deletion=at<IdData>(d,d_deletion); c.creation=at<IdData>(d,d_creation);
    c.packets=at<PacketData>(d,d_packets); c.flags=at<uint32_t>(d,d_flags);
    return c;
}

// ---- collision world ---------------------------------------------------------------------------------------------------------
// Filled by the scene link (or a test). Read-only while a step runs; move dynamic shapes between steps.
struct Shape {
    enum Kind { plane,sphere,capsule,box } kind; bool dynamic=false,drain=false;   // drain: NX_SF_FLUID_DRAIN, deletes what it touches
    V3 a{0,0,0},b{0,0,0};        // plane: a = normal, radius = d (n.x = d); sphere: a = centre; capsule: segment a-b; box: a = centre
    V3 axis[3]{{1,0,0},{0,1,0},{0,0,1}},half{0,0,0}; float radius=0;
};
struct Contact { V3 n; float depth; bool dynamic,drain; };

// UX_FLUID_STATS (tests only): counts what collision queries do.
#ifdef UX_FLUID_STATS
struct QueryStats { std::atomic<uint64_t> queries,cells,hits,tests; };   // static: starts at zero
inline QueryStats& query_stats() { static QueryStats s; return s; }
#define UX_COUNT(field,n) (query_stats().field.fetch_add(n,std::memory_order_relaxed))
#else
#define UX_COUNT(field,n) ((void)0)
#endif

// Boxes in a grid per size class: cell sizes 0.25, 0.5, 1 ... 512. An item goes to the finest level whose cell is at least its
// largest extent, so it lands in at most 8 cells there, and a query meets only items near it whatever the size mix (BL2 maps
// put tiny props next to huge walls; one cell size cannot serve both). Items larger than the coarsest cell are always visited.
class LevelGrid {
public:
    void clear() { for (auto& g:grid_) g.clear(); big_.clear(); used_=0; }
    void insert(uint32_t id,V3 lo,V3 hi) {
        const float ext=std::max(hi.x-lo.x,std::max(hi.y-lo.y,hi.z-lo.z)); int level=0;
        while (level<kLevels && cell(level)<ext) ++level;
        if (level==kLevels) { big_.push_back(id); return; }
        used_|=1u<<level; cells(lo,hi,cell(level),[&](uint64_t k) { grid_[level][k].push_back(id); },64);
    }
    template<class F> void query(V3 lo,V3 hi,F f) const {        // f(id) for each item in a cell the box meets (ids may repeat)
        for (int level=0;level<kLevels;++level) if (used_>>level&1) {
            const auto& g=grid_[level];
            cells(lo,hi,cell(level),[&](uint64_t k) { auto it=g.find(k); if (it!=g.end()) for (uint32_t id:it->second) f(id); },4096);
        }
        for (uint32_t id:big_) f(id);
    }
    size_t cell_count() const { size_t n=0; for (auto& g:grid_) n+=g.size(); return n; }
    size_t big() const { return big_.size(); }
private:
    static const int kLevels=12;
    static float cell(int level) { return .25f*(float)(1<<level); }
    unsigned used_=0; std::unordered_map<uint64_t,std::vector<uint32_t>> grid_[kLevels]; std::vector<uint32_t> big_;
    static uint64_t key(int x,int y,int z) { return ((uint64_t)(uint32_t)(x+(1<<20))<<42)|((uint64_t)(uint32_t)(y+(1<<20))<<21)|(uint32_t)(z+(1<<20)); }
    // Visits the cells of a box; nothing if that is more than limit cells (a particle that moved very far).
    template<class F> static void cells(V3 lo,V3 hi,float cell,F f,int64_t limit) {
        int x0=(int)std::floor(lo.x/cell),y0=(int)std::floor(lo.y/cell),z0=(int)std::floor(lo.z/cell);
        int x1=(int)std::floor(hi.x/cell),y1=(int)std::floor(hi.y/cell),z1=(int)std::floor(hi.z/cell);
        if ((int64_t)(x1-x0+1)*(y1-y0+1)*(z1-z0+1)>limit) return;
        for (int x=x0;x<=x1;++x) for (int y=y0;y<=y1;++y) for (int z=z0;z<=z1;++z) f(key(x,y,z));
    }
};

// The static triangles' grid: the same size classes, built once into flat arrays (sorted cell keys, the ids of each cell, an
// open-addressing index over the keys). A fraction of the memory of a hash map of vectors, and faster lookups, which matters
// for a whole BL2 map (800k triangles, ~4M entries) inside a 32-bit game. Items go in one size class finer than their extent:
// up to 27 cells each, but a query meets about a fifth as many far-away triangles (Dam replay: collision 5.7 ms -> 3.3 ms).
class FlatGrid {
public:
    void clear() { keys_.clear(); starts_.clear(); ids_.clear(); index_.clear(); big_.clear(); pending_.clear(); used_=0; }
    void insert(uint32_t id,V3 lo,V3 hi) {                           // before finish()
        const float ext=std::max(hi.x-lo.x,std::max(hi.y-lo.y,hi.z-lo.z))/2; int level=0;
        while (level<kLevels && cell(level)<ext) ++level;
        if (level==kLevels) { big_.push_back(id); return; }
        used_|=1u<<level; cells(level,lo,hi,[&](uint64_t k) { pending_.push_back({k,id}); },27);
    }
    void finish() {
        std::sort(pending_.begin(),pending_.end(),[](const Entry& a,const Entry& b) { return a.key!=b.key?a.key<b.key:a.id<b.id; });
        keys_.clear(); starts_.clear(); ids_.resize(pending_.size());
        for (size_t i=0;i<pending_.size();++i) {
            if (keys_.empty() || keys_.back()!=pending_[i].key) { keys_.push_back(pending_[i].key); starts_.push_back((uint32_t)i); }
            ids_[i]=pending_[i].id;
        }
        starts_.push_back((uint32_t)ids_.size()); std::vector<Entry>().swap(pending_);
        size_t size=16; while (size<keys_.size()*2) size<<=1;
        index_.assign(size,~0u); mask_=(uint32_t)size-1;
        for (uint32_t k=0;k<(uint32_t)keys_.size();++k) { uint32_t h=hash(keys_[k]); while (index_[h]!=~0u) h=(h+1)&mask_; index_[h]=k; }
    }
    template<class F> void query(V3 lo,V3 hi,F f) const {
        for (int level=0;level<kLevels;++level) if (used_>>level&1)
            cells(level,lo,hi,[&](uint64_t key) {
                UX_COUNT(cells,1);
                for (uint32_t h=hash(key);;h=(h+1)&mask_) {
                    const uint32_t k=index_[h]; if (k==~0u) return;
                    if (keys_[k]==key) { UX_COUNT(hits,starts_[k+1]-starts_[k]); for (uint32_t i=starts_[k];i<starts_[k+1];++i) f(ids_[i]); return; }
                }
            },4096);
        for (uint32_t id:big_) f(id);
    }
    size_t cell_count() const { return keys_.size(); }
    size_t big() const { return big_.size(); }
    size_t entries() const { return ids_.size()+big_.size(); }
private:
    static const int kLevels=12;
    struct Entry { uint64_t key; uint32_t id; };
    static float cell(int level) { return .25f*(float)(1<<level); } // a larger base helps BL2's Dam a little and dense props a lot less
    // 20 bits per axis (a million cells either way of the origin) and the level in the top 4 bits.
    static uint64_t key(int level,int x,int y,int z) {
        return (uint64_t)level<<60|((uint64_t)(uint32_t)(x+(1<<19))&0xFFFFF)<<40|((uint64_t)(uint32_t)(y+(1<<19))&0xFFFFF)<<20|((uint32_t)(z+(1<<19))&0xFFFFF);
    }
    uint32_t hash(uint64_t k) const { k^=k>>29; k*=0xBF58476D1CE4E5B9ull; k^=k>>32; return (uint32_t)k&mask_; }
    template<class F> static void cells(int level,V3 lo,V3 hi,F f,int64_t limit) {
        const float c=cell(level);
        int x0=(int)std::floor(lo.x/c),y0=(int)std::floor(lo.y/c),z0=(int)std::floor(lo.z/c);
        int x1=(int)std::floor(hi.x/c),y1=(int)std::floor(hi.y/c),z1=(int)std::floor(hi.z/c);
        if ((int64_t)(x1-x0+1)*(y1-y0+1)*(z1-z0+1)>limit) return;
        for (int x=x0;x<=x1;++x) for (int y=y0;y<=y1;++y) for (int z=z0;z<=z1;++z) f(key(level,x,y,z));
    }
    std::vector<uint64_t> keys_; std::vector<uint32_t> starts_,ids_,index_,big_; std::vector<Entry> pending_; uint32_t mask_=0; unsigned used_=0;
};

class World {
public:
    std::vector<Shape> shapes;
    std::vector<V3> verts; std::vector<uint32_t> tris;   // static triangle soup, 3 indices per triangle
    void clear() { shapes.clear(); verts.clear(); tris.clear(); tri_boxes_.clear(); tri_grid_.clear(); ++geometry_epoch_; touch(); }
    void build() {                                       // after changing verts/tris
        tri_grid_.clear(); const uint32_t n=(uint32_t)(tris.size()/3); tri_boxes_.resize(n);
        for (uint32_t t=0;t<n;++t) {
            V3 a=verts[tris[t*3]],b=verts[tris[t*3+1]],c=verts[tris[t*3+2]]; tri_boxes_[t]={vmin(vmin(a,b),c),vmax(vmax(a,b),c)};
            tri_grid_.insert(t,tri_boxes_[t].lo,tri_boxes_[t].hi);
        }
        tri_grid_.finish();
        ++geometry_epoch_;
        touch();
    }
    uint64_t geometry_epoch() const { return geometry_epoch_; }
    uint64_t motion_epoch() const { return motion_epoch_; }
    void touch() { indexed_=~size_t(0); ++motion_epoch_; } // after moving, adding or removing shapes
    // Before a step (one thread): indexes the shapes by their bounds if they changed. Planes are unbounded and always tested.
    void sync() {
        if (indexed_==shapes.size()) return;
        shape_grid_.clear(); planes_.clear(); shape_boxes_.resize(shapes.size());
        for (uint32_t i=0;i<(uint32_t)shapes.size();++i) {
            const Shape& s=shapes[i]; Box b;
            switch (s.kind) {
            case Shape::plane: planes_.push_back(i); continue;
            case Shape::sphere: b={s.a-V3{s.radius,s.radius,s.radius},s.a+V3{s.radius,s.radius,s.radius}}; break;
            case Shape::capsule: b={vmin(s.a,s.b)-V3{s.radius,s.radius,s.radius},vmax(s.a,s.b)+V3{s.radius,s.radius,s.radius}}; break;
            case Shape::box: {
                V3 e{0,0,0};
                for (int k=0;k<3;++k) { const float h=k==0?s.half.x:k==1?s.half.y:s.half.z; e=e+V3{std::fabs(s.axis[k].x),std::fabs(s.axis[k].y),std::fabs(s.axis[k].z)}*h; }
                b={s.a-e,s.a+e}; break;
            }
            }
            shape_boxes_[i]=b; shape_grid_.insert(i,b.lo,b.hi);
        }
        indexed_=shapes.size();
    }
    size_t cells() const { return tri_grid_.cell_count(); }
    size_t huge_triangles() const { return tri_grid_.big(); }
    size_t tri_entries() const { return tri_grid_.entries(); }
    // Deepest contact for a particle that moves from p0 to p1 and keeps radius r from every surface; false if none.
    // A segment hit on a triangle reports the point it would have passed through, so thin level geometry is not tunnelled.
    bool deepest(V3 p0,V3& p1,float r,uint32_t methods,Contact& out,bool sweep=true,bool triangles=true) const {
        bool hit=false; out.depth=0;
        const V3 lo=vmin(p0,p1)-V3{r,r,r},hi=vmax(p0,p1)+V3{r,r,r};
        auto near_box=[&](const Box& q) { return q.lo.x<=hi.x && q.hi.x>=lo.x && q.lo.y<=hi.y && q.hi.y>=lo.y && q.lo.z<=hi.z && q.hi.z>=lo.z; };
        auto take=[&](V3 n,float s,const Shape* sh) {
            if (s<r && r-s>out.depth) { out={n,r-s,sh && sh->dynamic,sh && sh->drain}; hit=true; }
        };
        auto test_shape=[&](const Shape& s) {
            if (!(methods&(s.dynamic?COLLIDE_DYNAMIC:COLLIDE_STATIC))) return;
            switch (s.kind) {
            case Shape::plane: take(s.a,dot(s.a,p1)-s.radius,&s); break;
            case Shape::sphere: { V3 d=p1-s.a; float l=len(d); take(l>1e-6f?d*(1/l):V3{0,0,1},l-s.radius,&s); break; }
            case Shape::capsule: {
                V3 ab=s.b-s.a; float t=clampf(dot(p1-s.a,ab)/std::max(dot(ab,ab),1e-12f),0.f,1.f);
                V3 d=p1-(s.a+ab*t); float l=len(d); take(l>1e-6f?d*(1/l):V3{0,0,1},l-s.radius,&s); break;
            }
            case Shape::box: {
                V3 d=p1-s.a,lp{dot(d,s.axis[0]),dot(d,s.axis[1]),dot(d,s.axis[2])},q{clampf(lp.x,-s.half.x,s.half.x),
                    clampf(lp.y,-s.half.y,s.half.y),clampf(lp.z,-s.half.z,s.half.z)};
                V3 o=lp-q; float l=len(o);
                if (l>1e-6f) take((s.axis[0]*o.x+s.axis[1]*o.y+s.axis[2]*o.z)*(1/l),l,&s);
                else {                                               // inside: leave through the nearest face
                    float f[3]={s.half.x-std::fabs(lp.x),s.half.y-std::fabs(lp.y),s.half.z-std::fabs(lp.z)};
                    int k=f[0]<f[1]?(f[0]<f[2]?0:2):(f[1]<f[2]?1:2); float sign=(k==0?lp.x:k==1?lp.y:lp.z)<0?-1.f:1.f;
                    take(s.axis[k]*sign,-f[k],&s);
                }
                break;
            }
            }
        };
        for (uint32_t i:planes_) test_shape(shapes[i]);
        shape_grid_.query(lo,hi,[&](uint32_t i) { if (near_box(shape_boxes_[i])) test_shape(shapes[i]); });
        if (triangles && (methods&COLLIDE_STATIC) && !tris.empty()) {
            auto test_tri=[&](uint32_t t) {
                if (!near_box(tri_boxes_[t])) return;
                UX_COUNT(tests,1);
                V3 a=verts[tris[t*3]],b=verts[tris[t*3+1]],c=verts[tris[t*3+2]];
                float u; V3 fn=cross(b-a,c-a); float fl=len(fn); if (fl<1e-12f) return; fn=fn*(1/fl);
                if (dot(p0-a,fn)<0) fn=fn*-1.f;                      // two-sided: face the side the particle came from
                if (sweep && segment_hits(p0,p1,a,b,c,u)) p1=p0+(p1-p0)*u; // fast particles keep swept collision
                V3 cp=closest_on_triangle(p1,a,b,c),d=p1-cp; float l=len(d);
                take(l>1e-6f && dot(d,fn)>0?d*(1/l):fn,dot(d,fn)>0?l:-l,nullptr);
            };
            UX_COUNT(queries,1); tri_grid_.query(lo,hi,test_tri);
        }
        return hit;
    }
private:
    struct Box { V3 lo,hi; };
    FlatGrid tri_grid_; LevelGrid shape_grid_; std::vector<Box> tri_boxes_,shape_boxes_; std::vector<uint32_t> planes_; size_t indexed_=~size_t(0);
    uint64_t geometry_epoch_=1,motion_epoch_=1;
    static bool segment_hits(V3 p0,V3 p1,V3 a,V3 b,V3 c,float& t) {   // Moller-Trumbore on the segment
        V3 d=p1-p0,e1=b-a,e2=c-a,p=cross(d,e2); float det=dot(e1,p); if (std::fabs(det)<1e-12f) return false;
        float inv=1/det; V3 s=p0-a; float u=dot(s,p)*inv; if (u<0||u>1) return false;
        V3 q=cross(s,e1); float v=dot(d,q)*inv; if (v<0||u+v>1) return false;
        t=dot(e2,q)*inv; return t>=0 && t<=1;
    }
    static V3 closest_on_triangle(V3 p,V3 a,V3 b,V3 c) {             // Ericson, Real-Time Collision Detection 5.1.5
        V3 ab=b-a,ac=c-a,ap=p-a; float d1=dot(ab,ap),d2=dot(ac,ap); if (d1<=0&&d2<=0) return a;
        V3 bp=p-b; float d3=dot(ab,bp),d4=dot(ac,bp); if (d3>=0&&d4<=d3) return b;
        float vc=d1*d4-d3*d2; if (vc<=0&&d1>=0&&d3<=0) return a+ab*(d1/(d1-d3));
        V3 cp=p-c; float d5=dot(ab,cp),d6=dot(ac,cp); if (d6>=0&&d5<=d6) return c;
        float vb=d5*d2-d1*d6; if (vb<=0&&d2>=0&&d6<=0) return a+ac*(d2/(d2-d6));
        float va=d3*d6-d5*d4; if (va<=0&&(d4-d3)>=0&&(d5-d6)>=0) return b+(c-b)*((d4-d3)/((d4-d3)+(d5-d6)));
        float den=1/(va+vb+vc); return a+ab*(vb*den)+ac*(vc*den);
    }
};

// ---- worker pool ---------------------------------------------------------------------------------------------------------------
class Pool {
public:
    explicit Pool(unsigned threads) { for (unsigned i=1;i<threads;++i) workers_.emplace_back([this] { loop(); }); }
    ~Pool() { { std::lock_guard<std::mutex> l(m_); quit_=true; } cv_.notify_all(); for (auto& t:workers_) t.join(); }
    unsigned threads() const { return (unsigned)workers_.size()+1; }
    // fn(begin,end) over [0,count) in chunks of grain; the caller works too and returns when every chunk is done.
    void run(uint32_t count,uint32_t grain,const std::function<void(uint32_t,uint32_t)>& fn) {
        if (workers_.empty() || count<=grain) { if (count) fn(0,count); return; }
        { std::lock_guard<std::mutex> l(m_); fn_=&fn; count_=count; grain_=grain; next_=0; busy_=(unsigned)workers_.size(); ++gen_; }
        cv_.notify_all(); work();
        std::unique_lock<std::mutex> l(m_); done_.wait(l,[this] { return busy_==0; }); fn_=nullptr;
    }
private:
    void work() { for (uint32_t b; (b=next_.fetch_add(grain_))<count_;) (*fn_)(b,std::min(count_,b+grain_)); }
    void loop() {
        for (uint64_t seen=0;;) {
            { std::unique_lock<std::mutex> l(m_); cv_.wait(l,[&] { return quit_ || gen_!=seen; }); if (quit_) return; seen=gen_; }
            work();
            { std::lock_guard<std::mutex> l(m_); if (--busy_==0) done_.notify_one(); }
        }
    }
    std::vector<std::thread> workers_; std::mutex m_; std::condition_variable cv_,done_;
    const std::function<void(uint32_t,uint32_t)>* fn_=nullptr; uint32_t count_=0,grain_=1; std::atomic<uint32_t> next_{0};
    unsigned busy_=0; uint64_t gen_=0; bool quit_=false;
};

// ---- slot census: which NxFluid methods the game actually calls (first in-game run reads this) --------------------------------
const unsigned kSlots=81;
inline volatile long* slot_calls() { static volatile long calls[kSlots]; return calls; }
inline void tick(unsigned slot) { _InterlockedIncrement(&slot_calls()[slot]); }

// ---- the fluid -------------------------------------------------------------------------------------------------------------------
class Fluid {
public:
    void** vt;                                    // must stay the first member: the game calls through it
    void* user_data=nullptr;                      // NxFluid::userData, a public field at +4 that the game may use directly
    void* forward=nullptr;                        // +8: a native fluid that forwarding thunks hand every call to (see par_bl2_ownfluid.cpp)
    Config cfg; World* world; void* scene; const char* name=nullptr;
    uint32_t limit;                               // getCurrentParticleLimit
    // Experimental standalone solver only. Zero preserves the original, unbounded SPH path.
    // Counts other particles; a particle always contributes to its own density.
    uint32_t neighbour_limit=0;
    void set_render_ceiling(uint32_t ceiling) { render_ceiling_.store(std::min(ceiling,cfg.max_particles),std::memory_order_relaxed); }
    uint32_t render_ceiling() const { return render_ceiling_.load(std::memory_order_relaxed); }

    // pool: worker threads shared by several fluids (stepped one after another), or nullptr for a pool of the fluid's own.
    static Fluid* create(const Config& c,World* w,void* scene,Pool* pool=nullptr) { return new Fluid(c,w,scene,pool); }
    void destroy() { delete this; }
    // Every live particle leaves at once; the next publish reports all of them deleted and no rows (handing over to another fluid).
    void retire_all() {
        for (std::vector<P>* v:{&cur_,&born_}) for (const P& p:*v) { kill_[p.id]=0; deleted_.push_back(p.id); quarantine_.push_back(p.id); }
        cur_.clear(); born_.clear(); packets_.clear();
    }

    // Game-facing behaviour (the vtable slots call these; tests may call them directly). Matches the BL2 core as observed by
    // ux_fluid_test's contract probe: new particles are appended to the output rows at once, deletes wait for the next step.
    // While a step is in flight on other threads (begin_flight .. end_flight), new particles, deletes, forces and remove-all wait
    // in queues the step never touches; new particles still get their ids and output rows at once.
    uint32_t add(const ParticleData& in,bool append) {
        const uint32_t occupied=flying_?launch_count_+(uint32_t)flight_born_.size():(uint32_t)(cur_.size()+born_.size());
        uint32_t want=in.count?*in.count:0,room=capacity()-std::min(capacity(),occupied);
        uint32_t n=std::min(std::min(want,room),(uint32_t)free_ids_.size());   // ids still in quarantine are not free yet
        admissions.requested+=want; admissions.accepted+=n; admissions.zero_calls+=want && !n;
        if (cfg.creation.count && !append) *cfg.creation.count=0;
        for (uint32_t i=0;i<n;++i) {
            P p{}; p.x=read3(in.pos,in.pos_stride,i); p.v=in.vel?read3(in.vel,in.vel_stride,i):V3{0,0,0};
            p.life=in.life?read1(in.life,in.life_stride,i):0; p.death=p.life>0?add_clock_+p.life:0; p.density=cfg.rest_density; p.id=take_id();
            if (cfg.visual.enabled) { VisualState& q=visual_[p.id]; q=VisualState{}; q.previous=p.x; }
            (flying_?flight_born_:born_).push_back(p);
            const uint32_t row=rows_written_++; write_row(row,p); if (cfg.write.count) *cfg.write.count=rows_written_;
            if (engine_live_[p.id]) note(audit.created_twice,p.id); engine_live_[p.id]=1;
            if (cfg.creation.count && cfg.creation.ids) {
                uint32_t& k=*cfg.creation.count; *(uint32_t*)((char*)cfg.creation.ids+k*cfg.creation.stride)=p.id; ++k;
            }
        }
        return n;
    }
    void remove_all() {
        if (flying_) { flight_remove_all_=true; return; }
        for (const P& p:cur_) kill_[p.id]=1; for (const P& p:born_) kill_[p.id]=1;
    }
    void update(const UpdateData& u) {
        for (uint32_t i=0;i<u.count;++i) {
            uint32_t id=*(const uint32_t*)((const char*)u.ids+i*u.ids_stride); if (id>=cfg.max_particles) continue;
            const bool del=u.flags && (*(const uint32_t*)((const char*)u.flags+i*u.flags_stride)&FP_DELETE);
            const V3 f=u.force?read3(u.force,u.force_stride,i):V3{0,0,0};
            if (flying_) { flight_updates_.push_back({id,del,u.force!=nullptr,u.force_mode,f}); continue; }
            apply_update(id,del,u.force!=nullptr,u.force_mode,f);
        }
    }
    void step(float dt);                          // NxScene::simulate (synchronously, or on another thread inside a flight)
    void publish();                               // NxScene::fetchResults
    void begin_flight() { flying_=true; launch_count_=(uint32_t)(cur_.size()+born_.size()); }
    void end_flight() {
        flying_=false; born_.insert(born_.end(),flight_born_.begin(),flight_born_.end()); flight_born_.clear();
        if (flight_remove_all_) { flight_remove_all_=false; remove_all(); }
        for (const Update& u:flight_updates_) apply_update(u.id,u.del,u.push,u.mode,u.force);
        flight_updates_.clear();
    }
    // Engine view, checked on every report: an id created while the game still holds it, a deletion of an id the game does not
    // hold, a published row the game does not hold, more rows than capacity, a packet id past the packet limit. Any of these
    // would be our bug and could corrupt the game's per-particle tables.
    struct Audit { uint32_t created_twice,deleted_unknown,row_unknown,rows_over,packet_id_over,first_kind,first_id; } audit{};
    const std::vector<uint8_t>& engine_view() const { return engine_live_; }   // 1 = the game holds this id through us
    uint32_t live_count() const { return (uint32_t)cur_.size(); }
    // Every particle the game holds through us: id, position, velocity, life left (0 = forever), and whether the game already
    // asked to delete it (an update not yet stepped). For handing the particles to another fluid with the same ids.
    template<class F> void each_held(F f) const {
        for (const std::vector<P>* v:{&cur_,&born_}) for (const P& p:*v) f(p.id,display_position(p),p.v,p.death>0?std::max(p.death-clock_,1e-3f):0.f,kill_[p.id]!=0);
    }
    template<class F> void each_particle(F f) const { for (const P& p:cur_) f(display_position(p),p.v,p.death>0?p.death-clock_:0.f); }
    struct VisualStats { uint32_t sleeping=0,active=0,sph=0,neighbour_cap=0; float hz=30; uint64_t ticks=0,skipped=0,cached_contacts=0; } visual_stats;
    double last_step_ms=0;
    struct Admissions { uint64_t requested=0,accepted=0,zero_calls=0,recycled=0; } admissions;
    struct Times { double density,forces,collide,sort; } times{};  // cumulative ms per phase; readers reset it when they like

private:
    std::atomic<uint32_t> render_ceiling_{~0u}; // BL2's emitter ceiling can be lower than the fluid allocation
    struct P { V3 x,v; float life,density; uint32_t id,flags; V3 n; float age,death; };   // death: clock_ time, 0 = never
    struct VisualState {
        V3 previous{0,0,0},contact{0,0,0},normal{0,0,1};
        float pending=0,idle=0,contact_age=1,render_elapsed=1,render_duration=0;
        uint64_t geometry=0,motion=0; bool sleeping=false,grounded=false;
    };
    std::vector<VisualState> visual_; std::vector<uint32_t> visual_active_,visual_fill_;
    std::vector<uint8_t> visual_sph_,visual_update_; std::vector<float> visual_dt_;
    float visual_pending_=0,visual_cost_=0; uint32_t visual_tick_=0;
    V3 visual_acceleration_{0,0,0};
    V3 display_position(const P& p) const {
        if (!cfg.visual.enabled) return p.x;
        const VisualState& q=visual_[p.id];
        const float a=q.render_duration>0?clampf(q.render_elapsed/q.render_duration,0.f,1.f):1.f;
        return q.previous+(p.x-q.previous)*a;
    }
    uint32_t rows_written_=0; float clock_=0,add_clock_=0;
    bool flying_=false,flight_remove_all_=false; uint32_t launch_count_=0; std::vector<P> flight_born_;
    struct Update { uint32_t id; bool del,push; uint32_t mode; V3 force; }; std::vector<Update> flight_updates_;
    std::vector<uint8_t> engine_live_; V3 bounds_lo_{0,0,0},bounds_hi_{0,0,0};
    void apply_update(uint32_t id,bool del,bool push,uint32_t mode,V3 f) {
        if (del) kill_[id]=1;
        if (push) { push_[id]=1; push_mode_[id]=mode; push_force_[id]=f; }
    }
    void note(uint32_t& counter,uint32_t id) { if (!counter++ && !audit.first_kind) { audit.first_kind=(uint32_t)(&counter-&audit.created_twice)+1; audit.first_id=id; } } std::vector<P> cur_,next_,born_; std::vector<V3> target_; std::chrono::steady_clock::time_point lap_t_; std::vector<float> dens_; std::vector<uint32_t> free_ids_,quarantine_,deleted_;
    std::vector<uint8_t> kill_,push_; std::vector<uint32_t> push_mode_; std::vector<V3> push_force_;
    std::vector<uint32_t> bucket_start_,bucket_items_,order_; std::vector<uint64_t> keys_; std::vector<Packet> packets_;
    struct PacketSlot { uint32_t id; uint64_t epoch; };
    std::unordered_map<uint64_t,PacketSlot> packet_ids_; std::vector<uint32_t> free_packet_ids_; std::vector<uint64_t> packet_keys_; uint32_t next_packet_id_=0; uint64_t packet_epoch_=0;
    std::unique_ptr<Pool> own_pool_; Pool* pool_;
    enum : uint32_t { kDrained=1u<<31 };          // internal flag: touched a drain this step, leaves with the expired particles

    Fluid(const Config& c,World* w,void* s,Pool* pool);
    uint32_t capacity() const { return std::min(limit,cfg.max_particles); }
    uint32_t take_id() { uint32_t id=free_ids_.back(); free_ids_.pop_back(); kill_[id]=push_[id]=0; return id; }   // no stale marks
    float h() const { return cfg.kernel_mult/cfg.rest_ppm; }
    float spacing() const { return 1/cfg.rest_ppm; }
    float mass() const { return cfg.rest_density/(cfg.rest_ppm*cfg.rest_ppm*cfg.rest_ppm); }
    static V3 read3(const float* b,uint32_t stride,uint32_t i) { return *(const V3*)((const char*)b+i*stride); }
    static float read1(const float* b,uint32_t stride,uint32_t i) { return *(const float*)((const char*)b+i*stride); }
    uint32_t bucket(V3 x,float cell) const {
        uint32_t ix=(uint32_t)(int)std::floor(x.x/cell),iy=(uint32_t)(int)std::floor(x.y/cell),iz=(uint32_t)(int)std::floor(x.z/cell);
        return (ix*73856093u^iy*19349663u^iz*83492791u)&(uint32_t)(bucket_start_.size()-2);
    }
    void substep(float dt,bool first);
    void visual_step(float dt);
    double lap() { auto n=std::chrono::steady_clock::now(); double ms=std::chrono::duration<double,std::milli>(n-lap_t_).count(); lap_t_=n; return ms; }
    void write_row(uint32_t i,const P& p);
    void sort_into_packets();
    friend struct Slots;
};

// ---- vtable glue: one function per NxFluid slot ----------------------------------------------------------------------------------
struct Slots {
    typedef Fluid F;
    static void* __fastcall dtor(F* s,void*,unsigned flags) { tick(0); if (flags&1) s->destroy(); return s; }
    static void* __fastcall create_emitter(F*,void*,const void*) { tick(1); return nullptr; }   // BL2 emits with addParticles
    static void __fastcall release_emitter(F*,void*,void*) { tick(2); }
    static uint32_t __fastcall nb_emitters(F*,void*) { tick(3); return 0; }
    static void** __fastcall emitters(F*,void*) { tick(4); return nullptr; }
    static uint32_t __fastcall add_particles(F* s,void*,const ParticleData& d,bool append) { tick(5); return s->add(d,append); }
    static void __fastcall remove_all(F* s,void*) { tick(6); s->remove_all(); }
    template<unsigned Slot,class T,T Config::*M> static void __fastcall set(F* s,void*,T v) { tick(Slot); s->cfg.*M=v; }
    template<unsigned Slot,class T,T Config::*M> static void __fastcall set_ref(F* s,void*,const T& v) { tick(Slot); s->cfg.*M=v; }
    template<unsigned Slot,class T,T Config::*M> static T __fastcall get(F* s,void*) { tick(Slot); return s->cfg.*M; }
    template<unsigned Slot,class T,T Config::*M> static T* __fastcall get_struct(F* s,void*,T* ret) { tick(Slot); *ret=s->cfg.*M; return ret; }
    static uint32_t __fastcall current_limit(F* s,void*) { tick(15); return s->limit; }
    static void __fastcall set_current_limit(F* s,void*,uint32_t v) { tick(16); s->limit=std::min(v,s->cfg.max_particles); }
    static void __fastcall update_particles(F* s,void*,const UpdateData& u) { tick(17); s->update(u); }
    static void __fastcall set_collision_response(F* s,void*,float v) { tick(54); s->cfg.response=v; }
    static float __fastcall collision_response(F* s,void*) { tick(55); return s->cfg.response; }
    static void __fastcall set_flag(F* s,void*,uint32_t flag,bool v) { tick(56); s->cfg.flags=v?s->cfg.flags|flag:s->cfg.flags&~flag; }
    static int __fastcall get_flag(F* s,void*,uint32_t flag) { tick(57); return (s->cfg.flags&flag)?1:0; }
    static void* __fastcall get_scene(F* s,void*) { tick(58); return s->scene; }
    static float __fastcall rest_distance(F* s,void*) { tick(66); return s->spacing(); }
    static float __fastcall particle_mass(F* s,void*) { tick(67); return s->mass(); }
    static void __fastcall world_bounds(F* s,void*,float* dest) { tick(72); memcpy(dest,&s->bounds_lo_,12); memcpy(dest+3,&s->bounds_hi_,12); }
    static bool __fastcall load_from_desc(F*,void*,const void*) { tick(73); return false; }
    static bool __fastcall save_to_desc(F*,void*,void*) { tick(74); return false; }
    static uint32_t __fastcall ppu_time(F*,void*) { tick(75); return 0; }
    static void __fastcall set_name(F* s,void*,const char* n) { tick(76); s->name=n; }
    static const char* __fastcall get_name(F* s,void*) { tick(77); return s->name; }
    static void* __fastcall compartment(F*,void*) { tick(78); return nullptr; }

    static void** table() {
        typedef Config C;
        static void* vt[kSlots]={
            (void*)dtor,(void*)create_emitter,(void*)release_emitter,(void*)nb_emitters,(void*)emitters,(void*)add_particles,(void*)remove_all,
            (void*)set_ref<7,ParticleData,&C::write>,(void*)get_struct<8,ParticleData,&C::write>,
            (void*)set_ref<9,IdData,&C::deletion>,(void*)get_struct<10,IdData,&C::deletion>,
            (void*)set_ref<11,IdData,&C::creation>,(void*)get_struct<12,IdData,&C::creation>,
            (void*)get<13,uint32_t,&C::reserve>,(void*)set<14,uint32_t,&C::reserve>,(void*)current_limit,(void*)set_current_limit,
            (void*)update_particles,(void*)set_ref<18,PacketData,&C::packets>,(void*)get_struct<19,PacketData,&C::packets>,
            (void*)get<20,uint32_t,&C::method>,(void*)set<21,uint32_t,&C::method>,
            (void*)get<22,float,&C::stiffness>,(void*)set<23,float,&C::stiffness>,(void*)get<24,float,&C::viscosity>,(void*)set<25,float,&C::viscosity>,
            (void*)get<26,float,&C::surface>,(void*)set<27,float,&C::surface>,(void*)get<28,float,&C::damping>,(void*)set<29,float,&C::damping>,
            (void*)get<30,float,&C::fade_in>,(void*)set<31,float,&C::fade_in>,
            (void*)get_struct<32,V3,&C::ext_acc>,(void*)set_ref<33,V3,&C::ext_acc>,(void*)get_struct<34,Plane,&C::projection>,(void*)set_ref<35,Plane,&C::projection>,
            (void*)get<36,uint32_t,&C::collision_method>,(void*)set<37,uint32_t,&C::collision_method>,
            (void*)get<38,float,&C::rest_static>,(void*)set<39,float,&C::rest_static>,(void*)get<40,float,&C::dfric_static>,(void*)set<41,float,&C::dfric_static>,
            (void*)get<42,float,&C::sfric_static>,(void*)set<43,float,&C::sfric_static>,(void*)get<44,float,&C::attr_static>,(void*)set<45,float,&C::attr_static>,
            (void*)get<46,float,&C::rest_dyn>,(void*)set<47,float,&C::rest_dyn>,(void*)get<48,float,&C::dfric_dyn>,(void*)set<49,float,&C::dfric_dyn>,
            (void*)get<50,float,&C::sfric_dyn>,(void*)set<51,float,&C::sfric_dyn>,(void*)get<52,float,&C::attr_dyn>,(void*)set<53,float,&C::attr_dyn>,
            (void*)set_collision_response,(void*)collision_response,(void*)set_flag,(void*)get_flag,(void*)get_scene,
            (void*)get<59,uint32_t,&C::max_particles>,(void*)get<60,float,&C::kernel_mult>,(void*)get<61,float,&C::motion_mult>,
            (void*)get<62,float,&C::coll_dist_mult>,(void*)get<63,uint32_t,&C::packet_mult>,(void*)get<64,float,&C::rest_ppm>,
            (void*)get<65,float,&C::rest_density>,(void*)rest_distance,(void*)particle_mass,
            (void*)set<68,uint16_t,&C::group>,(void*)get<69,uint16_t,&C::group>,
            (void*)set_ref<70,GroupsMask,&C::groups>,(void*)get_struct<71,GroupsMask,&C::groups>,
            (void*)world_bounds,(void*)load_from_desc,(void*)save_to_desc,(void*)ppu_time,(void*)set_name,(void*)get_name,(void*)compartment,
            (void*)get<79,uint16_t,&C::ff_material>,(void*)set<80,uint16_t,&C::ff_material>};
        return vt;
    }
};

// ---- simulation ------------------------------------------------------------------------------------------------------------------
inline Fluid::Fluid(const Config& c,World* w,void* s,Pool* pool)
    : vt(Slots::table()),cfg(c),world(w),scene(s),limit(c.max_particles),
      own_pool_(pool?nullptr:new Pool(c.threads?c.threads:std::max(1u,std::min(8u,std::thread::hardware_concurrency()-1)))),
      pool_(pool?pool:own_pool_.get()) {
    free_ids_.resize(cfg.max_particles); for (uint32_t i=0;i<cfg.max_particles;++i) free_ids_[i]=cfg.max_particles-1-i;   // 0 first
    kill_.assign(cfg.max_particles,0); push_.assign(cfg.max_particles,0); engine_live_.assign(cfg.max_particles,0); push_mode_.assign(cfg.max_particles,0);
    push_force_.assign(cfg.max_particles,V3{0,0,0});
    if (cfg.visual.enabled) visual_.resize(cfg.max_particles);
    if (cfg.initial.count && *cfg.initial.count) { add(cfg.initial,false); cur_.swap(born_); }
}

inline void Fluid::step(float dt) {
    auto t0=std::chrono::steady_clock::now();
    if (world) world->sync();                                       // shapes moved or changed since the last step: index them
    dt=std::min(dt,cfg.visual.enabled?.1f:cfg.max_step);
    if (cfg.flags&FF_ENABLED && dt>0) {
        // Deletions requested since the last step leave first; their ids are reported at the next publish and reused after it,
        // so the engine never sees a deleted id come back before it has processed the deletion.
        auto drop=[&](std::vector<P>& v) {
            size_t o=0; for (const P& p:v) { if (kill_[p.id]) { kill_[p.id]=0; deleted_.push_back(p.id); quarantine_.push_back(p.id); } else v[o++]=p; }
            v.resize(o);
        };
        drop(cur_); drop(born_);
        cur_.insert(cur_.end(),born_.begin(),born_.end()); born_.clear();
        if (cfg.visual.enabled) visual_step(dt);
        else {
            const float fixed=1/60.f; int n=std::min(8,std::max(1,(int)std::ceil(dt/fixed-1e-4f)));
            for (int i=0;i<n;++i) substep(dt/n,i==0);
        }
        // Lifetimes, then the priority mode's oldest-first cull below the current limit, with room for new particles. BL2 can
        // lower that limit far below maxParticles; reserving against maxParticles alone starves births at the lowered limit.
        // Like the native core, a particle stores
        // its death time on a float clock that advances by each step's dt and leaves once the clock is past it; this reproduces
        // the native particle count at every step of ux_fluid_test's diff scenes, including where rounding moves an expiry.
        clock_+=dt; size_t o=0;
        for (P& p:cur_) {
            if ((p.flags&kDrained) || (p.death>0 && clock_>p.death)) { deleted_.push_back(p.id); quarantine_.push_back(p.id); continue; }
            if (p.death>0) p.life=p.death-clock_;
            cur_[o++]=p;
        }
        cur_.resize(o);
        const uint32_t cap=std::min(capacity(),render_ceiling()),keep=cap-std::min(cfg.reserve,cap);
        if ((cfg.flags&FF_PRIORITY) && cur_.size()>keep) {
            admissions.recycled+=cur_.size()-keep;
            std::nth_element(cur_.begin(),cur_.begin()+keep,cur_.end(),[](const P& a,const P& b) { return a.age!=b.age?a.age<b.age:a.id<b.id; });
            for (size_t i=keep;i<cur_.size();++i) { deleted_.push_back(cur_[i].id); quarantine_.push_back(cur_[i].id); }
            cur_.resize(keep);
        }
        lap(); sort_into_packets(); times.sort+=lap();
    }
    last_step_ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count();
}

inline void Fluid::substep(float dt,bool first) {
    lap();
    const uint32_t count=(uint32_t)cur_.size(); if (!count) return;
    const float H=h(),H2=H*H,m=mass(),pi=3.14159265f;
    const float poly6=315/(64*pi*std::pow(H,9.f)),spiky=-45/(pi*std::pow(H,6.f)),visc=45/(pi*std::pow(H,6.f));
    const bool sph=(cfg.method&SPH)!=0;
    dens_.resize(count);
    if (sph) {                                    // neighbour grid: counting sort of particle indices into hashed cells of size h
        uint32_t size=1; while (size<count*2) size<<=1;
        bucket_start_.assign(size+1,0); bucket_items_.resize(count); keys_.resize(count);
        for (uint32_t i=0;i<count;++i) { keys_[i]=bucket(cur_[i].x,H); ++bucket_start_[(uint32_t)keys_[i]+1]; }
        for (uint32_t b=0;b<size;++b) bucket_start_[b+1]+=bucket_start_[b];
        std::vector<uint32_t> fill(bucket_start_.begin(),bucket_start_.end()-1);
        for (uint32_t i=0;i<count;++i) bucket_items_[fill[(uint32_t)keys_[i]]++]=i;
    }
    auto neighbours=[&](uint32_t i,auto&& f) {
        V3 x=cur_[i].x; uint32_t seen[27],found=0; int ns=0;
        for (int dx=-1;dx<=1;++dx) for (int dy=-1;dy<=1;++dy) for (int dz=-1;dz<=1;++dz) {
            uint32_t b=bucket(V3{x.x+dx*H,x.y+dy*H,x.z+dz*H},H); bool dup=false;
            for (int k=0;k<ns;++k) dup|=seen[k]==b; if (dup) continue; seen[ns++]=b;   // hash collisions can repeat a bucket
            for (uint32_t k=bucket_start_[b];k<bucket_start_[b+1];++k) {
                uint32_t j=bucket_items_[k]; V3 d=x-cur_[j].x; float r2=dot(d,d);
                if (r2<H2) {
                    if (neighbour_limit && j==i) continue;
                    f(j,d,r2);
                    if (neighbour_limit && ++found>=neighbour_limit) return;
                }
            }
        }
    };
    pool_->run(count,256,[&](uint32_t b,uint32_t e) {
        for (uint32_t i=b;i<e;++i) {
            if (!sph) { dens_[i]=cfg.rest_density; continue; }
            float sum=neighbour_limit?H2*H2*H2:0; neighbours(i,[&](uint32_t,V3,float r2) { float w=H2-r2; sum+=w*w*w; }); dens_[i]=m*poly6*sum;
        }
    });
    times.density+=lap();
    next_.resize(count); target_.resize(count);
    const V3 g=(cfg.flags&FF_DISABLE_GRAVITY)?V3{0,0,0}:cfg.gravity; const float limit_d=cfg.motion_mult*spacing(),rc=cfg.coll_dist_mult*spacing();
    pool_->run(count,256,[&](uint32_t b,uint32_t e) {
        for (uint32_t i=b;i<e;++i) {
            P p=cur_[i]; V3 acc=g+cfg.ext_acc; p.flags=0; p.n={0,0,0}; p.density=dens_[i]; p.age+=dt;
            if (sph) {
                // Negative pressure is ignored, as in the native core. The native pressure and viscosity accelerations are these
                // Mueller-style terms times 100/restParticlesPerMeter^2 (ux_fluid_test's cluster probe: same ratio for every
                // spacing, kernel radius and rest density tried); density needs no correction.
                const float native_scale=100/(cfg.rest_ppm*cfg.rest_ppm);
                float pi_=std::max(0.f,cfg.stiffness*(dens_[i]-cfg.rest_density)); V3 f{0,0,0};
                neighbours(i,[&](uint32_t j,V3 d,float r2) {
                    if (j==i || r2<1e-12f) return; float r=std::sqrt(r2),pj=std::max(0.f,cfg.stiffness*(dens_[j]-cfg.rest_density));
                    float k=(H-r); f=f-d*(m*(pi_+pj)/(2*dens_[i]*dens_[j])*spiky*k*k/r);
                    f=f+(cur_[j].v-p.v)*(cfg.viscosity*m/(dens_[i]*dens_[j])*visc*k);
                });
                acc=acc+f*native_scale;
            }
            V3 dv=acc*dt;
            if (first && push_[p.id]) {               // updateParticles forces act on the next step
                V3 f=push_force_[p.id]; uint32_t mode=push_mode_[p.id];
                dv=dv+(mode==ACCELERATION?f*dt:mode==FORCE?f*(dt/mass()):mode==IMPULSE||mode==SMOOTH_IMPULSE?f*(1/mass()):f);
            }
            p.v=(p.v+dv)*std::max(0.f,1-cfg.damping*dt);
            V3 move=p.v*dt; float ml=len(move);
            if (ml>limit_d) { move=move*(limit_d/ml); p.v=move*(1/dt); p.flags|=FP_MOTION_LIMIT; }
            next_[i]=p; target_[i]=p.x+move;
        }
    });
    times.forces+=lap();
    pool_->run(count,256,[&](uint32_t b,uint32_t e) {               // collision: its own pass, so its cost shows separately
        for (uint32_t i=b;i<e;++i) {
            P p=next_[i]; V3 x1=target_[i]; Contact c;
            for (int it=0;it<3 && world && world->deepest(p.x,x1,rc,cfg.collision_method,c);++it) {
                x1=x1+c.n*c.depth; float vn=dot(p.v,c.n);
                float rest=c.dynamic?cfg.rest_dyn:cfg.rest_static,fric=c.dynamic?cfg.dfric_dyn:cfg.dfric_static;
                V3 vt=p.v-c.n*vn; if (vn<0) vn=-vn*rest; vt=vt*std::max(0.f,1-fric);
                p.v=vt+c.n*vn; p.n=c.n; p.flags|=c.dynamic?FP_DYNAMIC:FP_STATIC;
                if (c.drain) { p.flags|=kDrained; break; }
            }
            if (cfg.flags&FF_PROJECT) { V3 pn=cfg.projection.n; float s=dot(pn,x1)+cfg.projection.d; x1=x1-pn*s; p.v=p.v-pn*dot(p.v,pn); }
            p.x=x1; next_[i]=p;
        }
    });
    times.collide+=lap();
    cur_.swap(next_);
    if (first) for (const P& p:cur_) push_[p.id]=0;
}

// Output order is packet order: particles of one packet are contiguous, as the renderer's packet sync expects.
// Packet ids: a cell keeps its id while it holds particles, and a newly occupied cell takes the lowest free id, which gives the
// small reused ids the native core reports (0,1,2 for three packets; ids a little above the packet count once cells come and go).
#include "ux_fluid_visual.inl"

inline void Fluid::sort_into_packets() {
    const float cell=cfg.packet_mult*h(); const uint32_t count=(uint32_t)cur_.size();
    keys_.resize(count); order_.resize(count);
    for (uint32_t i=0;i<count;++i) {
        V3 x=display_position(cur_[i]); uint64_t k=((uint64_t)(uint32_t)((int)std::floor(x.x/cell)+(1<<20))<<42)|((uint64_t)(uint32_t)((int)std::floor(x.y/cell)+(1<<20))<<21)|
            (uint32_t)((int)std::floor(x.z/cell)+(1<<20));
        keys_[i]=k; order_[i]=i;
    }
    std::sort(order_.begin(),order_.end(),[&](uint32_t a,uint32_t b) { return keys_[a]!=keys_[b]?keys_[a]<keys_[b]:cur_[a].id<cur_[b].id; });
    next_.resize(count); for (uint32_t i=0;i<count;++i) next_[i]=cur_[order_[i]]; cur_.swap(next_);
    // Ids stay below max_packets, like the native core's: only published packets hold one (cells past the limit are merged into
    // the last packet), and the ids of cells no longer published are freed before new cells take the lowest free ones.
    packets_.clear(); packet_keys_.clear(); ++packet_epoch_;
    for (uint32_t i=0;i<count;) {
        uint64_t k=keys_[order_[i]]; const V3 x=display_position(cur_[i]); Packet pk{x,x,i,0,0};
        while (i<count && keys_[order_[i]]==k) { const V3 p=display_position(cur_[i]); pk.minimum=vmin(pk.minimum,p); pk.maximum=vmax(pk.maximum,p); ++pk.count; ++i; }
        if (packets_.size()<cfg.max_packets) { packets_.push_back(pk); packet_keys_.push_back(k); }
        else { Packet& l=packets_.back(); l.minimum=vmin(l.minimum,pk.minimum); l.maximum=vmax(l.maximum,pk.maximum); l.count+=pk.count; }
    }
    for (uint64_t k:packet_keys_) { auto it=packet_ids_.find(k); if (it!=packet_ids_.end()) it->second.epoch=packet_epoch_; }
    for (auto it=packet_ids_.begin();it!=packet_ids_.end();) {
        if (it->second.epoch==packet_epoch_) { ++it; continue; }
        free_packet_ids_.push_back(it->second.id); std::push_heap(free_packet_ids_.begin(),free_packet_ids_.end(),std::greater<uint32_t>());
        it=packet_ids_.erase(it);
    }
    for (size_t p=0;p<packets_.size();++p) {
        auto it=packet_ids_.find(packet_keys_[p]);
        if (it==packet_ids_.end()) {
            uint32_t id; if (!free_packet_ids_.empty()) { std::pop_heap(free_packet_ids_.begin(),free_packet_ids_.end(),std::greater<uint32_t>()); id=free_packet_ids_.back(); free_packet_ids_.pop_back(); }
            else id=next_packet_id_++;
            it=packet_ids_.emplace(packet_keys_[p],PacketSlot{id,packet_epoch_}).first;
        }
        packets_[p].id=it->second.id;
    }
}

inline void Fluid::write_row(uint32_t i,const P& p) {
    const ParticleData& w=cfg.write;
    if (w.pos) { const V3 x=display_position(p); memcpy((char*)w.pos+i*w.pos_stride,&x,12); }
    if (w.vel) memcpy((char*)w.vel+i*w.vel_stride,&p.v,12);
    if (w.life) memcpy((char*)w.life+i*w.life_stride,&p.life,4);
    if (w.density) memcpy((char*)w.density+i*w.density_stride,&p.density,4);   // the native core leaves this unwritten without SPH
    if (w.id) memcpy((char*)w.id+i*w.id_stride,&p.id,4);
    if (w.flags) memcpy((char*)w.flags+i*w.flags_stride,&p.flags,4);
    if (w.normal) memcpy((char*)w.normal+i*w.normal_stride,&p.n,12);
}

// fetchResults: rows in packet order, the deletions since the last fetch, packets. The creation-id count restarts at every fetch.
inline void Fluid::publish() {
    const uint32_t stepped=(uint32_t)cur_.size(),n=stepped+(uint32_t)born_.size();   // born_: added during the flight, not stepped yet
    for (uint32_t i=0;i<stepped;++i) write_row(i,cur_[i]);
    for (uint32_t i=stepped;i<n;++i) write_row(i,born_[i-stepped]);
    rows_written_=n; add_clock_=clock_; if (cfg.write.count) *cfg.write.count=n;
    bounds_lo_=bounds_hi_=V3{0,0,0};                                 // for getWorldBounds, which may come while a step is in flight
    if (stepped) { bounds_lo_=bounds_hi_=display_position(cur_[0]); for (const P& p:cur_) { const V3 x=display_position(p); bounds_lo_=vmin(bounds_lo_,x); bounds_hi_=vmax(bounds_hi_,x); } }
    if (cfg.creation.count) *cfg.creation.count=0;
    for (uint32_t id:deleted_) { if (!engine_live_[id]) note(audit.deleted_unknown,id); engine_live_[id]=0; }
    for (uint32_t i=0;i<stepped;++i) if (!engine_live_[cur_[i].id]) note(audit.row_unknown,cur_[i].id);
    if (n>cfg.max_particles) note(audit.rows_over,n);
    for (const Packet& pk:packets_) if (pk.id>=cfg.max_packets) note(audit.packet_id_over,pk.id);
    if (cfg.deletion.count) {
        if (cfg.deletion.ids) for (uint32_t i=0;i<deleted_.size();++i) *(uint32_t*)((char*)cfg.deletion.ids+i*cfg.deletion.stride)=deleted_[i];
        *cfg.deletion.count=(uint32_t)deleted_.size();
    }
    deleted_.clear();
    free_ids_.insert(free_ids_.end(),quarantine_.rbegin(),quarantine_.rend()); quarantine_.clear();
    if (cfg.packets.count) {
        if (cfg.packets.packets) memcpy(cfg.packets.packets,packets_.data(),packets_.size()*sizeof(Packet));
        *cfg.packets.count=(uint32_t)packets_.size();
    }
}

} // namespace ux_fluid
