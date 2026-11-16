// Scene link for UnhobbleX's own Mode 3 fluid: reads the collision shapes of a PhysX 2.8 scene into a ux_fluid::World.
//
// Raw vtable calls, no SDK headers (normal loader builds have none). Slot numbers come from minisim/ux_slots.cpp (the 2.8.4.4
// headers as MSVC lays them out) and are checked against Borderlands 2's 2.8.4.6 core by minisim/ux_scene_link_test.cpp.
// What the fluid collides with, as in PhysX: shapes and actors without collision or fluid collision disabled, triggers and shape
// groups the scene does not let collide with the fluid's group are left out; NX_SF_FLUID_DRAIN shapes delete what they touch.
// Static triangle meshes and convexes become triangles. Dynamic spheres, boxes and capsules follow their actor via refresh();
// a dynamic convex is approximated by its world bounds; a kinematic triangle mesh is not read.
// Heightfields and wheels are not read. Call everything from the thread that steps the scene, never while it simulates.
#pragma once
#include "ux_fluid.h"

namespace scene_link {
using ux_fluid::V3;

struct Slots {
    unsigned scene_gravity=6,scene_group_flag=48,scene_nb_actors=63,scene_actors=64;
    unsigned actor_nb_shapes=19,actor_shapes=20,actor_flag=27,actor_dynamic=29;
    unsigned shape_group=3,shape_bounds=4,shape_flag=6,shape_pose=16,shape_type=23;
    unsigned plane=41,sphere_radius=40,box_dims=40,capsule_radius=41,capsule_height=43,mesh=41,convex=41;
    unsigned mesh_count=2,mesh_format=3,mesh_base=4,mesh_stride=5;
};

struct Stats {
    unsigned actors,shapes,planes,spheres,boxes,capsules,meshes,convexes,triangles,dynamic,drains;
    unsigned skipped_flags,skipped_group,skipped_type,dynamic_meshes;
};
struct Pose { float m[9]; V3 t; };                // NxMat34: row-major NxMat33, then the translation
static_assert(sizeof(Pose)==48,"NxMat34");
inline V3 apply(const Pose& p,V3 v) {
    return {p.m[0]*v.x+p.m[1]*v.y+p.m[2]*v.z+p.t.x,p.m[3]*v.x+p.m[4]*v.y+p.m[5]*v.z+p.t.y,p.m[6]*v.x+p.m[7]*v.y+p.m[8]*v.z+p.t.z};
}
inline V3 column(const Pose& p,int c) { return {p.m[c],p.m[3+c],p.m[6+c]}; }

enum : unsigned { SHAPE_PLANE,SHAPE_SPHERE,SHAPE_BOX,SHAPE_CAPSULE,SHAPE_WHEEL,SHAPE_CONVEX,SHAPE_MESH,SHAPE_HEIGHTFIELD };
enum : unsigned { SF_TRIGGER_ON_ENTER=1,SF_TRIGGER_ON_LEAVE=2,SF_TRIGGER_ON_STAY=4,SF_DISABLE_COLLISION=1u<<4,SF_FLUID_DRAIN=1u<<8,
                  SF_FLUID_DISABLE_COLLISION=1u<<10,AF_DISABLE_COLLISION=1,AF_FLUID_DISABLE_COLLISION=1u<<3 };
enum : unsigned { ARRAY_TRIANGLES=0,ARRAY_VERTICES=1,FORMAT_FLOAT=1,FORMAT_BYTE=2,FORMAT_SHORT=3,FORMAT_INT=4 };

template<class R,class... A> R call(void* o,unsigned slot,A... a) { return ((R(__thiscall*)(void*,A...))(*(void***)o)[slot])(o,a...); }

class Link {
public:
    ux_fluid::World world; Stats stats{};
    Link(void* scene,const Slots& slots,uint16_t fluid_group) : scene_(scene),s_(slots),group_(fluid_group) {}
    void* scene() const { return scene_; }
    uint16_t group() const { return group_; }
    V3 gravity() const { V3 g{0,0,0}; call<void>(scene_,s_.scene_gravity,&g); return g; }
    unsigned nb_actors() const { return call<unsigned>(scene_,s_.scene_nb_actors); }

    // Once per step. Moves the dynamic shapes; when actors were added or released, reads the dynamic ones again, and the static
    // level (above all its triangles, 100 ms for a large BL2 map) only if the set of static actors changed: in combat BL2 adds and
    // removes dynamic actors all the time. A static actor counts as unchanged while its address and shape count are.
    enum Change { refreshed,dynamic_reread,static_reread };
    Change update() {
        if (nb_actors()==actors_seen_) { refresh(); return refreshed; }
        Scan scan=read_actors();
        if (scan.signature!=static_signature_) { read_static(scan); return static_reread; }
        read_dynamic(scan); return dynamic_reread;
    }
    void rebuild() { read_static(read_actors()); }
    void refresh() {                                                // dynamic shapes to their current poses
        for (const Dyn& d:dyn_) {
            ux_fluid::Shape& s=world.shapes[d.index];
            if (d.type==SHAPE_CONVEX) { float b[6]; call<void>(d.shape,s_.shape_bounds,b); box_from_bounds(s,b); continue; }
            Pose p=pose(d.shape); s.a=p.t;
            if (d.type==SHAPE_BOX) for (int c=0;c<3;++c) s.axis[c]=column(p,c);
            if (d.type==SHAPE_CAPSULE) { s.a=apply(p,V3{0,-d.half_height,0}); s.b=apply(p,V3{0,d.half_height,0}); }
        }
        if (!dyn_.empty()) world.touch();
    }

private:
    struct Dyn { void* shape; size_t index; unsigned type; float half_height; };
    struct Scan { std::vector<void*> statics,dynamics; std::vector<uint64_t> signature; unsigned actors=0,skipped=0; };
    void* scene_; Slots s_; uint16_t group_; unsigned actors_seen_=~0u; std::vector<Dyn> dyn_;
    std::vector<uint64_t> static_signature_; size_t static_shapes_=0; Stats static_stats_{};

    Scan read_actors() {                                           // a few calls per actor: cheap next to reading geometry
        Scan s; const unsigned n=nb_actors(); void** actors=call<void**>(scene_,s_.scene_actors); actors_seen_=n; s.actors=n;
        for (unsigned a=0;a<n;++a) {
            void* actor=actors[a];
            if (call<bool>(actor,s_.actor_flag,AF_DISABLE_COLLISION) || call<bool>(actor,s_.actor_flag,AF_FLUID_DISABLE_COLLISION)) { ++s.skipped; continue; }
            if (call<bool>(actor,s_.actor_dynamic)) { s.dynamics.push_back(actor); continue; }
            s.statics.push_back(actor);
            s.signature.push_back((uint64_t)(uintptr_t)actor<<32|call<unsigned>(actor,s_.actor_nb_shapes));
        }
        std::sort(s.signature.begin(),s.signature.end());
        return s;
    }
    void add_actor(void* actor,bool dynamic) {
        const unsigned ns=call<unsigned>(actor,s_.actor_nb_shapes); void* const* shapes=call<void* const*>(actor,s_.actor_shapes);
        for (unsigned k=0;k<ns;++k) add(shapes[k],dynamic);
    }
    void read_static(const Scan& scan) {
        world.clear(); dyn_.clear(); stats=Stats{}; stats.actors=scan.actors; stats.skipped_flags=scan.skipped;
        for (void* a:scan.statics) add_actor(a,false);
        static_shapes_=world.shapes.size(); static_signature_=scan.signature;
        world.build(); const size_t nt=world.tris.size()/3;
        stats.triangles=(unsigned)nt; static_stats_=stats;
        read_dynamic(scan);
    }
    void read_dynamic(const Scan& scan) {                          // the static shapes come first in world.shapes and stay
        world.shapes.resize(static_shapes_); dyn_.clear(); stats=static_stats_; stats.actors=scan.actors;
        for (void* a:scan.dynamics) add_actor(a,true);
        world.touch();
    }

    Pose pose(void* shape) const { Pose p; call<Pose*>(shape,s_.shape_pose,&p); return p; }
    bool flag(void* shape,unsigned f) const { return call<int>(shape,s_.shape_flag,f)!=0; }
    static void box_from_bounds(ux_fluid::Shape& s,const float* b) {
        s.a={(b[0]+b[3])/2,(b[1]+b[4])/2,(b[2]+b[5])/2}; s.half={(b[3]-b[0])/2,(b[4]-b[1])/2,(b[5]-b[2])/2};
    }
    void add(void* shape,bool dynamic) {
        ++stats.shapes;
        if (flag(shape,SF_TRIGGER_ON_ENTER) || flag(shape,SF_TRIGGER_ON_LEAVE) || flag(shape,SF_TRIGGER_ON_STAY) ||
            flag(shape,SF_DISABLE_COLLISION) || flag(shape,SF_FLUID_DISABLE_COLLISION)) { ++stats.skipped_flags; return; }
        if (!call<bool>(scene_,s_.scene_group_flag,group_,call<uint16_t>(shape,s_.shape_group))) { ++stats.skipped_group; return; }
        const unsigned type=call<unsigned>(shape,s_.shape_type); const bool drain=flag(shape,SF_FLUID_DRAIN);
        ux_fluid::Shape s{}; s.dynamic=dynamic; s.drain=drain; const Pose p=pose(shape); float half_height=0;
        switch (type) {
        case SHAPE_PLANE: {                                          // getPlane: n.x = d, like NxPlaneShapeDesc (checked by the test)
            float pl[4]; call<float*>(shape,s_.plane,pl); s.kind=ux_fluid::Shape::plane; s.a={pl[0],pl[1],pl[2]}; s.radius=pl[3]; ++stats.planes; break;
        }
        case SHAPE_SPHERE: s.kind=ux_fluid::Shape::sphere; s.a=p.t; s.radius=call<float>(shape,s_.sphere_radius); ++stats.spheres; break;
        case SHAPE_BOX: {
            V3 h; call<V3*>(shape,s_.box_dims,&h); s.kind=ux_fluid::Shape::box; s.a=p.t; s.half=h;
            for (int c=0;c<3;++c) s.axis[c]=column(p,c);
            ++stats.boxes; break;
        }
        case SHAPE_CAPSULE:
            s.kind=ux_fluid::Shape::capsule; s.radius=call<float>(shape,s_.capsule_radius); half_height=call<float>(shape,s_.capsule_height)/2;
            s.a=apply(p,V3{0,-half_height,0}); s.b=apply(p,V3{0,half_height,0}); ++stats.capsules; break;
        case SHAPE_CONVEX:
            ++stats.convexes;
            if (dynamic) { float b[6]; call<void>(shape,s_.shape_bounds,b); s.kind=ux_fluid::Shape::box; box_from_bounds(s,b); break; }
            triangles(call<void*>(shape,s_.convex),p); return;
        case SHAPE_MESH:
            if (dynamic) { ++stats.dynamic_meshes; return; }            // kinematic: not read (its triangles would never move)
            ++stats.meshes; triangles(call<void*>(shape,s_.mesh),p); return;
        default: ++stats.skipped_type; return;
        }
        if (drain) ++stats.drains;
        if (dynamic) { ++stats.dynamic; dyn_.push_back({shape,world.shapes.size(),type,half_height}); }
        world.shapes.push_back(s);
    }
    void triangles(void* mesh,const Pose& p) {                     // submesh 0, in world space
        const unsigned nv=call<unsigned>(mesh,s_.mesh_count,0u,(unsigned)ARRAY_VERTICES),nt=call<unsigned>(mesh,s_.mesh_count,0u,(unsigned)ARRAY_TRIANGLES);
        if (!nv || !nt || call<unsigned>(mesh,s_.mesh_format,0u,(unsigned)ARRAY_VERTICES)!=FORMAT_FLOAT) return;
        const char* vb=(const char*)call<const void*>(mesh,s_.mesh_base,0u,(unsigned)ARRAY_VERTICES); const unsigned vs=call<unsigned>(mesh,s_.mesh_stride,0u,(unsigned)ARRAY_VERTICES);
        const char* tb=(const char*)call<const void*>(mesh,s_.mesh_base,0u,(unsigned)ARRAY_TRIANGLES); const unsigned ts=call<unsigned>(mesh,s_.mesh_stride,0u,(unsigned)ARRAY_TRIANGLES);
        const unsigned tf=call<unsigned>(mesh,s_.mesh_format,0u,(unsigned)ARRAY_TRIANGLES);
        if (!vb || !tb || (tf!=FORMAT_BYTE && tf!=FORMAT_SHORT && tf!=FORMAT_INT)) return;
        const uint32_t base=(uint32_t)world.verts.size(); const unsigned isz=tf==FORMAT_INT?4:tf==FORMAT_SHORT?2:1;
        for (unsigned v=0;v<nv;++v) world.verts.push_back(apply(p,*(const V3*)(vb+(size_t)v*vs)));
        for (unsigned t=0;t<nt;++t) for (unsigned k=0;k<3;++k) {
            const char* e=tb+(size_t)t*ts+k*isz; uint32_t i=isz==4?*(const uint32_t*)e:isz==2?*(const uint16_t*)e:*(const uint8_t*)e;
            world.tris.push_back(base+std::min(i,nv-1));
        }
    }
};

} // namespace scene_link
