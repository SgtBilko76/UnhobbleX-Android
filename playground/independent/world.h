#pragma once
#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/NarrowPhaseQuery.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <thread>
#include <chrono>
#include <algorithm>
#include "arena.h"
namespace ip {
using namespace JPH;
// The Blender-exported layout uses plain XYZ values; keep the generated
// source of truth shared with the reference without importing SDK types.
namespace layout {
struct LevelVec { float x,y,z; operator Vec3() const { return Vec3(x,y,z); } };
using NxVec3=LevelVec;
#include "edited_layout.inl"
#include "openfloor.h"
}
class Layers final : public BroadPhaseLayerInterface {
public:
    uint GetNumBroadPhaseLayers() const override { return 2; }
    BroadPhaseLayer GetBroadPhaseLayer(ObjectLayer l) const override { return BroadPhaseLayer(uint8(l)); }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(BroadPhaseLayer l) const override { return l==BroadPhaseLayer(0)?"static":"moving"; }
#endif
};
class PairFilter final : public ObjectLayerPairFilter { public: bool ShouldCollide(ObjectLayer a,ObjectLayer b) const override { return a==1 || b==1; } };
class BroadFilter final : public ObjectVsBroadPhaseLayerFilter { public: bool ShouldCollide(ObjectLayer a,BroadPhaseLayer b) const override { return a==1 || b==BroadPhaseLayer(1); } };
struct Rigid { BodyID id; Vec3 half; bool sphere; int projectileType=0; bool render=true; int arenaObject=-1; };
class World {
    Layers layers; PairFilter pairs; BroadFilter broad;
    TempAllocatorImpl temp{32*1024*1024}; JobSystemThreadPool jobs;
public:
    PhysicsSystem physics; std::vector<Rigid> bodies,staticBoxes; std::vector<BodyID> all;
    unsigned threads; double lastMS=0; uint64_t steps=0;
    explicit World(unsigned n):jobs(cMaxPhysicsJobs,cMaxPhysicsBarriers,int(n>1?n-1:0)),threads(n) {
        physics.Init(16384,0,65536,16384,layers,broad,pairs);physics.SetGravity(Vec3(0,-17.31f,0));
    }
    ~World() { auto& bi=physics.GetBodyInterface();for(auto id:all){bi.RemoveBody(id);bi.DestroyBody(id);} }
    BodyID add(const Shape* shape,Vec3 position,bool dynamic,Quat rotation=Quat::sIdentity()) {
        BodyCreationSettings settings(shape,position,rotation,dynamic?EMotionType::Dynamic:EMotionType::Static,dynamic?1:0);
        settings.mFriction=.65f;settings.mRestitution=.1f;
        BodyID id=physics.GetBodyInterface().CreateAndAddBody(settings,dynamic?EActivation::Activate:EActivation::DontActivate);
        if(id.IsInvalid())throw std::runtime_error("Could not create physics body");all.push_back(id);return id;
    }
    BodyID box(Vec3 p,Vec3 half,bool dynamic,Quat rotation=Quat::sIdentity(),bool render=true) { RefConst<Shape> shape=new BoxShape(half);auto id=add(shape,p,dynamic,rotation);(dynamic?bodies:staticBoxes).push_back({id,half,false,0,render});return id; }
    BodyID ball(Vec3 p,Vec3 velocity) { RefConst<Shape> shape=new SphereShape(.25f);auto id=add(shape,p,true);bodies.push_back({id,Vec3::sReplicate(.25f),true});physics.GetBodyInterface().SetLinearVelocity(id,velocity);return id; }
    void remove(BodyID id){auto& bi=physics.GetBodyInterface();bi.RemoveBody(id);bi.DestroyBody(id);
        bodies.erase(std::remove_if(bodies.begin(),bodies.end(),[&](const Rigid& r){return r.id==id;}),bodies.end());
        all.erase(std::remove(all.begin(),all.end(),id),all.end());}
    void loadArena(const Arena& arena) {
        TriangleList triangles;
        for(size_t index=0;index<arena.objects.size();++index){const auto& o=arena.objects[index];
            if(o.kind==1){for(const auto& t:o.triangles){Vec3 a=o.transform(o.vertices[t.i[0]]),b=o.transform(o.vertices[t.i[1]]),c=o.transform(o.vertices[t.i[2]]);
                if((b-a).Cross(c-a).LengthSq()>1e-10f)triangles.emplace_back(a,b,c);}}
            else if(o.kind==2 || o.kind==3){Vec3 half(std::max(.04f,o.half[0]),std::max(.04f,o.half[1]),std::max(.04f,o.half[2]));
                Mat44 basis(Vec4(o.matrix[0],o.matrix[3],o.matrix[6],0),Vec4(o.matrix[1],o.matrix[4],o.matrix[7],0),Vec4(o.matrix[2],o.matrix[5],o.matrix[8],0),Vec4(0,0,0,1));
                auto id=box(Vec3(o.pos[0],o.pos[1],o.pos[2]),half,true,basis.GetQuaternion().Normalized());bodies.back().arenaObject=int(index);
                // Original props begin at rest and wake on actual interactions.
                physics.GetBodyInterface().DeactivateBody(id);}
        }
        MeshShapeSettings settings(triangles);auto result=settings.Create();if(result.HasError())throw std::runtime_error(result.GetError().c_str());
        add(result.Get(),Vec3::sZero(),false);
        // Extension decks use the same coordinates as the reference's authored layout.
        for(const auto& b:layout::zeroBridge)box(b.center,b.half,false);
        box(Vec3(36,-.25f,5),Vec3(14,.25f,14),false);
        // Rails and walls are physics-only: the independent landmarks renderer
        // draws their authored shapes separately, avoiding green grass boxes.
        auto solid=[&](Vec3 p,Vec3 half){box(p,half,false,Quat::sIdentity(),false);};
        for(float side:{-1.f,1.f})solid(Vec3(16.45f,.75f,5+side*1.92f),Vec3(6.05f,.75f,.08f));
        solid(Vec3(36,7.5f,-8.75f),Vec3(14,7.5f,.25f));
        solid(Vec3(49.75f,7.5f,5),Vec3(.25f,7.5f,14));
        box(Vec3(36,-.25f,24),Vec3(3,.25f,5),false);
        box(Vec3(36,-.4f,51),Vec3(22,.4f,22),false);
        for(const auto& b:layout::extraRails){if(layout::openfloor::opensRail(b)){layout::EditedBox split[2];int count=layout::openfloor::splitRail(b,split);for(int i=0;i<count;++i)solid(split[i].center,split[i].half);}
            else solid(b.center,b.half);}
        for(int i=0;i<9;++i)solid(Vec3(17.f+float(i%3)*3.1f,1.5f,35.f+float(i/3)*3.1f),Vec3(1.35f,1.5f,1.35f));
        for(const auto& b:layout::extraRuins)solid(b.center,b.half);
        for(const auto& b:layout::houseBridge)box(b.center,b.half,false);
        for(const auto& b:layout::houseRails)solid(b.center,b.half);
        box(Vec3(6.4f,-.15f,113.87f),Vec3(14,.12f,11.5f),false);
        box(Vec3(9.4f,.65f,113.87358f),Vec3(2.15f,.1f,2.15f),false,Quat::sIdentity(),false);
        // The open-floor deck and bridge connect through matching rail gaps.
        constexpr float midX=92.f,midZ=layout::openfloor::bridgeZ,h=layout::openfloor::half;
        const float west=layout::openfloor::west(),bridgeX0=layout::openfloor::bridgeX0,bh=layout::openfloor::bridgeHalf;
        box(Vec3(midX,-.4f,midZ),Vec3(h,.4f,h),false,Quat::sIdentity(),false);
        float bx=(bridgeX0+west+.2f)*.5f,dx=(west+.2f-bridgeX0)*.5f;
        box(Vec3(bx,-.25f,midZ),Vec3(dx,.25f,bh),false,Quat::sIdentity(),false);
        for(float side:{-1.f,1.f})solid(Vec3(bx,.75f,midZ+side*bh),Vec3(dx,.75f,.1f));
        float z0=midZ-h,z1=midZ+h,g0=midZ-bh,g1=midZ+bh;
        solid(Vec3(west+.1f,.75f,(z0+g0)*.5f),Vec3(.1f,.75f,(g0-z0)*.5f));
        solid(Vec3(west+.1f,.75f,(g1+z1)*.5f),Vec3(.1f,.75f,(z1-g1)*.5f));
        solid(Vec3(midX+h-.1f,.75f,midZ),Vec3(.1f,.75f,h));
        for(float side:{-1.f,1.f})solid(Vec3(midX,.75f,midZ+side*(h-.1f)),Vec3(h,.75f,.1f));
        physics.OptimizeBroadPhase();
    }
    bool ray(Vec3 from,Vec3 delta,float& fraction) const { RayCastResult hit;bool found=physics.GetNarrowPhaseQuery().CastRay(RRayCast(from,delta),hit);if(found)fraction=hit.mFraction;return found; }
    void step(float dt) { auto begin=std::chrono::steady_clock::now();physics.Update(dt,1,&temp,&jobs);lastMS=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();++steps; }
};
}
