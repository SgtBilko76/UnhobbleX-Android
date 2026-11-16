// Jolt implementation of phys.h, with our own CPU water and cloth. This is the
// only game file that names a backend type.
#include "phys.h"
#include "cloth_solver.h"
#include "../independent/fluid_solver.h"
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Geometry/ConvexHullBuilder.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseQuery.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/Constraints/ContactConstraintManager.h>
#include <algorithm>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <set>
#include <unordered_set>
using namespace JPH;

namespace {
enum Layer:ObjectLayer {StaticLayer,MovingLayer,GhostLayer,LayerCount};
enum UserBit:uint64 {NoFluidBit=1,MaxFrictionBit=2};
class BroadLayers final:public BroadPhaseLayerInterface {
public:
    uint GetNumBroadPhaseLayers()const override{return 2;}
    BroadPhaseLayer GetBroadPhaseLayer(ObjectLayer l)const override{return BroadPhaseLayer(l==StaticLayer?0:1);}
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(BroadPhaseLayer l)const override{return l==BroadPhaseLayer(0)?"static":"moving";}
#endif
};
class PairFilter final:public ObjectLayerPairFilter {
public:
    bool ShouldCollide(ObjectLayer a,ObjectLayer b)const override{return a!=GhostLayer && b!=GhostLayer && (a==MovingLayer || b==MovingLayer);}
};
class BroadFilter final:public ObjectVsBroadPhaseLayerFilter {
public:
    bool ShouldCollide(ObjectLayer a,BroadPhaseLayer b)const override{return a==MovingLayer || (a==StaticLayer && b==BroadPhaseLayer(1));}
};
class WaterFilter final:public BodyFilter {
public:
    bool ShouldCollideLocked(const Body& body)const override{return !(body.GetUserData()&NoFluidBit);}
};
float combineFriction(const Body& a,const SubShapeID&,const Body& b,const SubShapeID&){
    if((a.GetUserData()|b.GetUserData())&MaxFrictionBit)return std::max(a.GetFriction(),b.GetFriction());
    return (a.GetFriction()+b.GetFriction())*.5f;
}
float combineRestitution(const Body& a,const SubShapeID&,const Body& b,const SubShapeID&){return (a.GetRestitution()+b.GetRestitution())*.5f;}
Vec3 toJolt(const PhVec3& v){return Vec3(v.x,v.y,v.z);}
PhVec3 toPh(Vec3Arg v){return PhVec3(v.GetX(),v.GetY(),v.GetZ());}
Quat toQuat(const PhMat33& m){
    Mat44 basis(Vec4(m.c[0].x,m.c[0].y,m.c[0].z,0),Vec4(m.c[1].x,m.c[1].y,m.c[1].z,0),Vec4(m.c[2].x,m.c[2].y,m.c[2].z,0),Vec4(0,0,0,1));
    return basis.GetQuaternion().Normalized();
}
PhMat33 toMat(QuatArg q){Mat44 m=Mat44::sRotation(q);PhMat33 r;for(int i=0;i<3;++i)r.c[i]=toPh(m.GetColumn3(i));return r;}
bool isIdentity(const PhMat34& p){return p.t.magnitudeSquared()==0 && p.M.c[0]==PhVec3(1,0,0) && p.M.c[1]==PhVec3(0,1,0) && p.M.c[2]==PhVec3(0,0,1);}
void startJolt(){static std::once_flag once;std::call_once(once,[]{RegisterDefaultAllocator();Factory::sInstance=new Factory();RegisterTypes();});}
std::vector<PhVec3> readPoints(const void* data,PhU32 count,PhU32 stride){std::vector<PhVec3> points(count);for(PhU32 i=0;i<count;++i)memcpy(&points[i],(const unsigned char*)data+size_t(i)*stride,12);return points;}
std::vector<PhU32> readIndices(const PhTriangleMeshDesc& d){std::vector<PhU32> indices(size_t(d.numTriangles)*3);
    for(PhU32 t=0;t<d.numTriangles;++t)for(unsigned k=0;k<3;++k){const unsigned char* p=(const unsigned char*)d.triangles+size_t(t)*d.triangleStrideBytes;
        if(d.flags&PH_CF_16_BIT_INDICES){PhU16 v;memcpy(&v,p+k*2,2);indices[size_t(t)*3+k]=v;}else memcpy(&indices[size_t(t)*3+k],p+k*4,4);}return indices;}
template<class T> void write(T* base,PhU32 stride,PhU32 i,const T& value){if(base)memcpy((unsigned char*)base+size_t(i)*stride,&value,sizeof(T));}
template<class T> T readOr(const T* base,PhU32 stride,PhU32 i,T fallback){if(!base)return fallback;memcpy(&fallback,(const unsigned char*)base+size_t(i)*stride,sizeof(T));return fallback;}
}

struct PhFluid::Impl {
    ip::Fluid solver;WaterFilter filter;PhFluidDesc desc;std::vector<PhU32> ids,freeIds,where;std::unordered_set<PhU32> deleting;PhU32 nextId=0;float stepSeconds=1.f/60;
    void compact(){if(deleting.empty())return;size_t kept=0;for(size_t i=0;i<ids.size();++i){if(deleting.count(ids[i])){freeIds.push_back(ids[i]);continue;}if(kept!=i){solver.drops[kept]=solver.drops[i];ids[kept]=ids[i];}++kept;}
        solver.drops.resize(kept);ids.resize(kept);deleting.clear();}
    void publish(){const auto& out=desc.particlesWriteData;PhU32 n=PhU32(solver.drops.size());for(PhU32 i=0;i<n;++i){const auto& d=solver.drops[i];float p[3]={d.position.GetX(),d.position.GetY(),d.position.GetZ()},v[3]={d.velocity.GetX(),d.velocity.GetY(),d.velocity.GetZ()};
            if(out.bufferPos)memcpy((unsigned char*)out.bufferPos+size_t(i)*out.bufferPosByteStride,p,12);if(out.bufferVel)memcpy((unsigned char*)out.bufferVel+size_t(i)*out.bufferVelByteStride,v,12);
            write<float>(out.bufferDensity,out.bufferDensityByteStride,i,1000.f);write<PhU32>(out.bufferId,out.bufferIdByteStride,i,ids[i]);
            write<PhU32>(out.bufferFlag,out.bufferFlagByteStride,i,d.contact==2?PH_FP_COLLISION_WITH_DYNAMIC:d.contact==1?PH_FP_COLLISION_WITH_STATIC:0u);}
        if(out.numParticlesPtr)*out.numParticlesPtr=n;}
};
struct PhCloth::Impl {
    // Collision runs after the constraint solve: swept rays stop vertices at any
    // surface, and sphere probes at vertices and triangle centres catch moving
    // bodies, since a body can land between vertices.
    ClothSolver solver;PhClothDesc desc;PhVec3 wind,gravity;float damping=0,bending=0,cellSize=.3f,stepSeconds=1.f/60;PhVec3 boundsLow,boundsHigh;bool asleep=true;unsigned quiet=0;
    std::unordered_map<uint64_t,std::vector<PhU32>> cells;
    uint64_t key(int x,int y,int z)const{return (uint64_t(uint32_t(x+(1<<20)))<<42)^(uint64_t(uint32_t(y+(1<<20)))<<21)^uint64_t(uint32_t(z+(1<<20)));}
    int cellOf(float v)const{return int(floorf(v/cellSize));}
    void refreshBounds(){boundsLow=PhVec3(1e9f,1e9f,1e9f);boundsHigh=-boundsLow;for(const auto& p:solver.positions){boundsLow.min(p);boundsHigh.max(p);}PhVec3 margin(.3f,.3f,.3f);boundsLow-=margin;boundsHigh+=margin;}
    void refreshGrid(){cells.clear();for(PhU32 i=0;i<solver.positions.size();++i){const auto& p=solver.positions[i];cells[key(cellOf(p.x),cellOf(p.y),cellOf(p.z))].push_back(i);}}
    void wake(){asleep=false;quiet=0;}
    void publish(){const auto& m=desc.meshData;PhU32 n=PhU32(solver.positions.size());for(PhU32 i=0;i<n;++i){if(m.verticesPosBegin)memcpy((unsigned char*)m.verticesPosBegin+size_t(i)*m.verticesPosByteStride,&solver.positions[i],12);if(m.verticesNormalBegin)memcpy((unsigned char*)m.verticesNormalBegin+size_t(i)*m.verticesNormalByteStride,&solver.normals[i],12);}
        if(m.numVerticesPtr)*m.numVerticesPtr=n;if(m.numIndicesPtr)*m.numIndicesPtr=PhU32(solver.indices.size());}
};
struct PhScene::Impl {
    BroadLayers layers;PairFilter pairs;BroadFilter broad;TempAllocatorImpl temp{64*1024*1024};std::unique_ptr<JobSystemThreadPool> jobs;PhysicsSystem physics;
    std::deque<PhMaterial> materials;std::set<PhActor*> actors;std::unique_ptr<PhFluid::Impl> water;PhFluid fluid;std::vector<std::unique_ptr<PhCloth::Impl>> cloths;std::deque<PhCloth> clothHandles;PhVec3 gravity;float stepSeconds=1.f/60;double timings[8]={};
    BodyInterface& bodies(){return physics.GetBodyInterfaceNoLock();}
};
static PhScene::Impl& sceneOf(PhScene* s){return *s->impl;}
namespace {
class MovingOnly final:public ObjectLayerFilter {public:bool ShouldCollide(ObjectLayer layer)const override{return layer==MovingLayer;}};
struct NearbyBody {BodyID id;AABox bounds;};
// Moving bodies overlapping the cloth; a sleeping cloth wakes only for active ones.
std::vector<NearbyBody> bodiesNear(PhScene::Impl& s,PhCloth::Impl& c){
    std::vector<NearbyBody> nearby;AllHitCollisionCollector<CollideShapeBodyCollector> found;MovingOnly moving;
    s.physics.GetBroadPhaseQuery().CollideAABox(AABox(toJolt(c.boundsLow),toJolt(c.boundsHigh)),found,{},moving);
    for(BodyID id:found.mHits)if(!c.asleep || s.bodies().IsActive(id)){AABox box=s.bodies().GetTransformedShape(id).GetWorldSpaceBounds();box.ExpandBy(Vec3::sReplicate(.1f));nearby.push_back({id,box});}
    return nearby;
}
void collideCloth(PhScene::Impl& s,PhCloth::Impl& c,const std::vector<NearbyBody>& nearby,float dt){
    auto& q=s.physics.GetNarrowPhaseQueryNoLock();auto& solver=c.solver;const float skin=std::max(.02f,c.desc.thickness);
    // Scenery and bodies: sweep each vertex along its motion this step.
    for(PhU32 i=0;i<solver.positions.size();++i){if(solver.inverseMass[i]==0)continue;Vec3 from=toJolt(solver.previous[i]),delta=toJolt(solver.positions[i])-from;float travel=delta.Length();if(travel<1e-5f)continue;
        Vec3 reach=delta*((travel+skin)/travel);RayCastResult hit;if(!q.CastRay(RRayCast(from,reach),hit))continue;Vec3 point=from+reach*hit.mFraction,normal=Vec3::sZero();
        {BodyLockRead lock(s.physics.GetBodyLockInterfaceNoLock(),hit.mBodyID);if(lock.Succeeded())normal=lock.GetBody().GetWorldSpaceSurfaceNormal(hit.mSubShapeID2,point);}
        if(normal.LengthSq()<.25f)normal=-delta/travel;if(normal.Dot(delta)>0)normal=-normal;Vec3 corrected=point+normal*skin;float into=delta.Dot(normal);Vec3 slide=(delta-normal*into)*(1.f-std::clamp(c.desc.friction,0.f,1.f)*.5f);
        solver.positions[i]=toPh(corrected+slide*(1.f-hit.mFraction));}
    if(nearby.empty())return;
    // Moving bodies: probe vertices and triangle centres inside any nearby body's bounds.
    static const RefConst<Shape> probe=new SphereShape(.06f);std::unordered_map<uint32_t,std::pair<BodyID,Vec3>> impulses;MovingOnly moving;CollideShapeSettings settings;settings.mActiveEdgeMode=EActiveEdgeMode::CollideWithAll;
    auto touch=[&](Vec3 at,float mass,const PhU32* verts,unsigned count){bool close=false;for(const auto& n:nearby)if(n.bounds.Contains(at)){close=true;break;}if(!close)return;
        ClosestHitCollisionCollector<CollideShapeCollector> closest;q.CollideShape(probe,Vec3::sReplicate(1),RMat44::sTranslation(RVec3(at)),settings,RVec3::sZero(),closest,{},moving);if(!closest.HadHit())return;
        const auto& hit=closest.mHit;Vec3 axis=hit.mPenetrationAxis;if(axis.LengthSq()<1e-10f)return;Vec3 push=-axis.Normalized()*hit.mPenetrationDepth;for(unsigned k=0;k<count;++k)if(solver.inverseMass[verts[k]]>0)solver.positions[verts[k]]+=toPh(push);
        Vec3 impulse=-push*(mass/dt);auto& entry=impulses[hit.mBodyID2.GetIndexAndSequenceNumber()];entry.first=hit.mBodyID2;entry.second+=impulse;};
    for(PhU32 i=0;i<solver.positions.size();++i)touch(toJolt(solver.positions[i]),solver.mass[i],&i,1);
    for(size_t t=0;t+2<solver.indices.size();t+=3){const PhU32 v[3]={solver.indices[t],solver.indices[t+1],solver.indices[t+2]};touch(toJolt((solver.positions[v[0]]+solver.positions[v[1]]+solver.positions[v[2]])/3.f),(solver.mass[v[0]]+solver.mass[v[1]]+solver.mass[v[2]])/3,v,3);}
    for(auto& entry:impulses){BodyID id=entry.second.first;if(s.bodies().GetMotionType(id)!=EMotionType::Dynamic)continue;Vec3 impulse=entry.second.second;float length=impulse.Length(),cap=4.f*s.bodies().GetShape(id)->GetMassProperties().mMass/1000.f+.5f;if(length>cap)impulse*=cap/length;s.bodies().AddImpulse(id,impulse);}
}
void stepCloth(PhScene::Impl& s,PhCloth::Impl& c,float dt){
    auto nearby=bodiesNear(s,c);if(c.asleep){if(nearby.empty())return;c.wake();nearby=bodiesNear(s,c);}
    auto& solver=c.solver;solver.integrate(dt,c.gravity+c.wind,c.damping);solver.solve(c.desc.solverIterations,c.desc.stretchingStiffness,(c.desc.flags&PH_CLF_BENDING)?c.bending:0.f);collideCloth(s,c,nearby,dt);
    solver.updateNormals();c.refreshBounds();c.quiet=solver.largestMoveSquared()<4e-6f?c.quiet+1:0;if(c.quiet>=45){c.asleep=true;c.quiet=0;solver.previous=solver.positions;}c.publish();
}
// Water meets the sheet at its nearest vertex plane: crossing particles stay on
// their own side, and their lost momentum moves the cloth.
void waterOnCloth(PhCloth::Impl& c,ip::Fluid& water,float dt){
    auto& solver=c.solver;if(water.drops.empty())return;bool gridReady=false;const float thick=std::max(.05f,c.desc.thickness*1.5f),reach=c.cellSize*c.cellSize,particleMass=.004f;bool disturbed=false;
    for(auto& d:water.drops){PhVec3 p=toPh(d.position);if(p.x<c.boundsLow.x || p.y<c.boundsLow.y || p.z<c.boundsLow.z || p.x>c.boundsHigh.x || p.y>c.boundsHigh.y || p.z>c.boundsHigh.z)continue;
        if(!gridReady){c.refreshGrid();gridReady=true;}
        int cx=c.cellOf(p.x),cy=c.cellOf(p.y),cz=c.cellOf(p.z);PhU32 best=~0u;float bestDistance=reach;
        for(int z=-1;z<=1;++z)for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){auto found=c.cells.find(c.key(cx+x,cy+y,cz+z));if(found==c.cells.end())continue;for(PhU32 v:found->second){float ds=(solver.positions[v]-p).magnitudeSquared();if(ds<bestDistance){bestDistance=ds;best=v;}}}
        if(best==~0u)continue;PhVec3 velocity=toPh(d.velocity),n=solver.normals[best],clothVelocity=(solver.positions[best]-solver.previous[best])/dt,before=p-velocity*dt;float now=(p-solver.positions[best]).dot(n),was=(before-solver.positions[best]).dot(n);
        if(now*was>0 && fabsf(now)>=thick)continue;float side=was>=0?1.f:-1.f;float approach=(velocity-clothVelocity).dot(n);if(approach*side>=0 && now*was>0)continue;
        d.position=toJolt(p+n*(side*thick-now));d.predicted=d.position;d.velocity=toJolt(velocity-n*(approach*(1.f+c.desc.toFluidResponseCoefficient*.1f)));
        if(solver.inverseMass[best]>0){float share=std::min(.15f,particleMass*c.desc.fromFluidResponseCoefficient*solver.inverseMass[best]);solver.previous[best]-=n*(approach*share*dt);}
        if(fabsf(approach)>1.f)disturbed=true;}
    if(disturbed)c.wake();
}
}
#define BODIES (sceneOf(scene).bodies())
#define ID BodyID(body)

bool PhConvexMesh::saveToDesc(PhConvexMeshDesc& d)const{if(indices.empty())return false;d.numVertices=PhU32(points.size());d.numTriangles=PhU32(indices.size()/3);d.points=points.data();d.triangles=indices.data();d.pointStrideBytes=sizeof(PhVec3);d.triangleStrideBytes=12;d.flags=0;return true;}
PhVec3 PhActor::getGlobalPosition()const{return toPh(Vec3(BODIES.GetPosition(ID)));}
PhMat33 PhActor::getGlobalOrientation()const{return toMat(BODIES.GetRotation(ID));}
PhMat34 PhActor::getGlobalPose()const{PhMat34 p;p.M=getGlobalOrientation();p.t=getGlobalPosition();return p;}
void PhActor::setGlobalPosition(const PhVec3& p){BODIES.SetPosition(ID,RVec3(toJolt(p)),EActivation::Activate);}
void PhActor::moveGlobalPosition(const PhVec3& p){BODIES.MoveKinematic(ID,RVec3(toJolt(p)),BODIES.GetRotation(ID),sceneOf(scene).stepSeconds);}
PhVec3 PhActor::getLinearVelocity()const{return toPh(BODIES.GetLinearVelocity(ID));}
void PhActor::setLinearVelocity(const PhVec3& v){if(bodyFlags&PH_BF_KINEMATIC)return;BODIES.SetLinearVelocity(ID,toJolt(v));if(v.magnitudeSquared()>0)BODIES.ActivateBody(ID);}
PhVec3 PhActor::getAngularVelocity()const{return toPh(BODIES.GetAngularVelocity(ID));}
void PhActor::setAngularVelocity(const PhVec3& v){if(bodyFlags&PH_BF_KINEMATIC)return;BODIES.SetAngularVelocity(ID,toJolt(v));if(v.magnitudeSquared()>0)BODIES.ActivateBody(ID);}
void PhActor::setLinearDamping(float v){auto& system=sceneOf(scene).physics;BodyLockWrite lock(system.GetBodyLockInterfaceNoLock(),ID);if(lock.Succeeded() && lock.GetBody().GetMotionPropertiesUnchecked())lock.GetBody().GetMotionPropertiesUnchecked()->SetLinearDamping(v);}
void PhActor::setAngularDamping(float v){auto& system=sceneOf(scene).physics;BodyLockWrite lock(system.GetBodyLockInterfaceNoLock(),ID);if(lock.Succeeded() && lock.GetBody().GetMotionPropertiesUnchecked())lock.GetBody().GetMotionPropertiesUnchecked()->SetAngularDamping(v);}
void PhActor::addForce(const PhVec3& f,PhForceMode mode,bool wake){if(BODIES.GetMotionType(ID)!=EMotionType::Dynamic)return;auto activate=wake?EActivation::Activate:EActivation::DontActivate;
    if(mode==PH_FORCE)BODIES.AddForce(ID,toJolt(f),activate);else if(mode==PH_ACCELERATION)BODIES.AddForce(ID,toJolt(f)*mass,activate);
    else{Vec3 impulse=mode==PH_VELOCITY_CHANGE || mode==PH_SMOOTH_VELOCITY_CHANGE?toJolt(f)*mass:toJolt(f);BODIES.AddImpulse(ID,impulse);}}
void PhActor::addForceAtPos(const PhVec3& f,const PhVec3& p,PhForceMode mode,bool wake){if(BODIES.GetMotionType(ID)!=EMotionType::Dynamic)return;
    if(mode==PH_FORCE)BODIES.AddForce(ID,toJolt(f),RVec3(toJolt(p)),wake?EActivation::Activate:EActivation::DontActivate);
    else{Vec3 impulse=mode==PH_VELOCITY_CHANGE || mode==PH_SMOOTH_VELOCITY_CHANGE?toJolt(f)*mass:toJolt(f);BODIES.AddImpulse(ID,impulse,RVec3(toJolt(p)));}}
bool PhActor::isSleeping()const{return !BODIES.IsActive(ID);}
// A zero wake time leaves a sleeping body parked until something disturbs it.
void PhActor::wakeUp(float seconds){if(seconds>0 && BODIES.GetMotionType(ID)!=EMotionType::Static)BODIES.ActivateBody(ID);}
void PhActor::putToSleep(){if(BODIES.GetMotionType(ID)!=EMotionType::Static)BODIES.DeactivateBody(ID);}
void PhActor::raiseBodyFlag(PhU32 f){bodyFlags|=f;if(f&PH_BF_KINEMATIC)BODIES.SetMotionType(ID,EMotionType::Kinematic,EActivation::DontActivate);if(f&PH_BF_DISABLE_GRAVITY)BODIES.SetGravityFactor(ID,0);}
void PhActor::clearBodyFlag(PhU32 f){bodyFlags&=~f;if(f&PH_BF_KINEMATIC)BODIES.SetMotionType(ID,EMotionType::Dynamic,EActivation::DontActivate);if(f&PH_BF_DISABLE_GRAVITY)BODIES.SetGravityFactor(ID,1);}
void PhActor::raiseActorFlag(PhU32 f){actorFlags|=f;if(f&PH_AF_DISABLE_COLLISION)BODIES.SetObjectLayer(ID,GhostLayer);if(f&PH_AF_FLUID_DISABLE_COLLISION)BODIES.SetUserData(ID,BODIES.GetUserData(ID)|NoFluidBit);}
void PhActor::clearActorFlag(PhU32 f){actorFlags&=~f;if(f&PH_AF_DISABLE_COLLISION)BODIES.SetObjectLayer(ID,MovingLayer);if(f&PH_AF_FLUID_DISABLE_COLLISION)BODIES.SetUserData(ID,BODIES.GetUserData(ID)&~uint64(NoFluidBit));}

static RefConst<Shape> makeShape(const PhShapeDesc& d){
    Shape::ShapeResult result;
    if(d.type==PH_SHAPE_BOX){Vec3 half=Vec3::sMax(toJolt(static_cast<const PhBoxShapeDesc&>(d).dimensions),Vec3::sReplicate(.002f));result=BoxShapeSettings(half,std::min(.02f,half.ReduceMin()*.5f)).Create();}
    else if(d.type==PH_SHAPE_SPHERE)result=SphereShapeSettings(static_cast<const PhSphereShapeDesc&>(d).radius).Create();
    else if(d.type==PH_SHAPE_CAPSULE){const auto& c=static_cast<const PhCapsuleShapeDesc&>(d);result=CapsuleShapeSettings(c.height*.5f,c.radius).Create();}
    else if(d.type==PH_SHAPE_PLANE)result=RotatedTranslatedShapeSettings(Vec3(0,-1,0),Quat::sIdentity(),new BoxShape(Vec3(4000,1,4000))).Create();
    else if(d.type==PH_SHAPE_CONVEX){Array<Vec3> points;for(const auto& p:static_cast<const PhConvexShapeDesc&>(d).meshData->points)points.push_back(toJolt(p));result=ConvexHullShapeSettings(points,.01f).Create();
        if(result.HasError()){Vec3 lo=Vec3::sReplicate(1e9f),hi=-lo;for(const auto& p:points){lo=Vec3::sMin(lo,p);hi=Vec3::sMax(hi,p);}Vec3 half=Vec3::sMax((hi-lo)*.5f,Vec3::sReplicate(.01f));result=RotatedTranslatedShapeSettings((hi+lo)*.5f,Quat::sIdentity(),new BoxShape(half,.005f)).Create();}}
    else{const auto* mesh=static_cast<const PhTriangleMeshShapeDesc&>(d).meshData;TriangleList triangles;for(size_t i=0;i+2<mesh->indices.size();i+=3){Vec3 a=toJolt(mesh->points[mesh->indices[i]]),b=toJolt(mesh->points[mesh->indices[i+1]]),c=toJolt(mesh->points[mesh->indices[i+2]]);if((b-a).Cross(c-a).LengthSq()>1e-12f)triangles.emplace_back(Float3(a.GetX(),a.GetY(),a.GetZ()),Float3(b.GetX(),b.GetY(),b.GetZ()),Float3(c.GetX(),c.GetY(),c.GetZ()));}result=MeshShapeSettings(triangles).Create();}
    if(result.HasError())return nullptr;RefConst<Shape> shape=result.Get();
    if(!isIdentity(d.localPose)){auto placed=RotatedTranslatedShapeSettings(toJolt(d.localPose.t),toQuat(d.localPose.M),shape).Create();if(placed.HasError())return nullptr;shape=placed.Get();}
    return shape;
}
PhActor* PhScene::createActor(const PhActorDesc& d){
    if(d.shapes.empty())return nullptr;auto& s=*impl;RefConst<Shape> shape;
    if(d.shapes.size()==1)shape=makeShape(*d.shapes[0]);
    else{StaticCompoundShapeSettings compound;for(const auto* one:d.shapes){auto part=makeShape(*one);if(!part)return nullptr;compound.AddShape(Vec3::sZero(),Quat::sIdentity(),part);}auto made=compound.Create();if(made.HasError())return nullptr;shape=made.Get();}
    if(!shape)return nullptr;
    bool moving=d.body!=nullptr,kinematic=moving && (d.body->flags&PH_BF_KINEMATIC);const PhMaterial& material=s.materials[d.shapes[0]->materialIndex<s.materials.size()?d.shapes[0]->materialIndex:0];
    BodyCreationSettings settings(shape,RVec3(toJolt(d.globalPose.t)),toQuat(d.globalPose.M),!moving?EMotionType::Static:kinematic?EMotionType::Kinematic:EMotionType::Dynamic,moving?MovingLayer:StaticLayer);
    settings.mFriction=material.desc.dynamicFriction;settings.mRestitution=material.desc.restitution;settings.mUserData=(material.desc.frictionCombineMode==PH_CM_MAX?uint64(MaxFrictionBit):0)|((d.flags&PH_AF_FLUID_DISABLE_COLLISION)?uint64(NoFluidBit):0);
    float mass=0;
    if(moving){settings.mAllowDynamicOrKinematic=true;settings.mLinearDamping=d.body->linearDamping;settings.mAngularDamping=d.body->angularDamping;settings.mLinearVelocity=toJolt(d.body->linearVelocity);settings.mAngularVelocity=toJolt(d.body->angularVelocity);
        if(d.body->flags&PH_BF_DISABLE_GRAVITY)settings.mGravityFactor=0;if(d.body->maxAngularVelocity>0)settings.mMaxAngularVelocity=d.body->maxAngularVelocity;
        if(d.shapes[0]->type==PH_SHAPE_SPHERE)settings.mMotionQuality=EMotionQuality::LinearCast;
        if(d.shapes[0]->type!=PH_SHAPE_MESH){MassProperties measured=shape->GetMassProperties();float volume=measured.mMass/1000.f;mass=d.body->mass>0?d.body->mass:std::max(1e-3f,(d.density>0?d.density:1.f)*volume);
            settings.mOverrideMassProperties=EOverrideMassProperties::CalculateInertia;settings.mMassPropertiesOverride.mMass=mass;
            // Glass slivers (.04 half thickness) have so little inertia that contact corrections
            // spin them forever. Authored planks and dominoes are thicker and keep real inertia.
            if(shape->GetLocalBounds().GetExtent().ReduceMin()<.045f)settings.mInertiaMultiplier=6.f;}}
    BodyID id=s.bodies().CreateAndAddBody(settings,moving && !kinematic?EActivation::Activate:EActivation::DontActivate);if(id.IsInvalid())return nullptr;
    auto* actor=new PhActor;actor->scene=this;actor->body=id.GetIndexAndSequenceNumber();actor->bodyFlags=moving?d.body->flags:0;actor->actorFlags=d.flags;actor->mass=mass;
    actor->shapeData.reserve(d.shapes.size());for(const auto* one:d.shapes){PhShape data;data.type=one->type;data.material=one->materialIndex;actor->shapeData.push_back(data);}
    for(auto& data:actor->shapeData)actor->shapePointers.push_back(&data);
    if(d.flags&PH_AF_DISABLE_COLLISION)s.bodies().SetObjectLayer(id,GhostLayer);
    s.actors.insert(actor);return actor;
}
void PhScene::releaseActor(PhActor& a){BodyID id(a.body);impl->bodies().RemoveBody(id);impl->bodies().DestroyBody(id);impl->actors.erase(&a);delete &a;}
PhMaterial* PhScene::createMaterial(const PhMaterialDesc& d){impl->materials.emplace_back();auto& m=impl->materials.back();m.desc=d;m.index=PhMaterialIndex(impl->materials.size()-1);return &m;}
PhMaterial* PhScene::getMaterialFromIndex(PhMaterialIndex i){return i<impl->materials.size()?&impl->materials[i]:nullptr;}
PhU32 PhScene::getNbActors()const{return PhU32(impl->actors.size());}
void PhScene::setThreads(unsigned threads){threads=std::max(1u,threads);impl->jobs=std::make_unique<JobSystemThreadPool>(cMaxPhysicsJobs,cMaxPhysicsBarriers,int(threads)-1);if(impl->water)impl->water->solver.setThreads(threads);}
PhFluid* PhScene::createFluid(const PhFluidDesc& d){
    impl->water=std::make_unique<PhFluid::Impl>();auto& w=*impl->water;w.desc=d;w.solver.limit=d.maxParticles;w.solver.gravity=impl->gravity.y;w.solver.kernelRadius=.28f;w.solver.bodyFilter=&w.filter;w.solver.setThreads(impl->jobs?unsigned(impl->jobs->GetMaxConcurrency()):1u);
    impl->fluid.impl=&w;if(d.initialParticleData.numParticlesPtr)impl->fluid.addParticles(d.initialParticleData);w.publish();return &impl->fluid;
}
PhU32 PhFluid::addParticles(const PhParticleData& data){
    auto& w=*impl;PhU32 count=data.numParticlesPtr?*data.numParticlesPtr:0,added=0;auto& created=w.desc.particleCreationIdWriteData;
    for(PhU32 i=0;i<count && w.solver.drops.size()-w.deleting.size()<w.desc.maxParticles;++i){float p[3],v[3]={0,0,0};memcpy(p,(const unsigned char*)data.bufferPos+size_t(i)*data.bufferPosByteStride,12);if(data.bufferVel)memcpy(v,(const unsigned char*)data.bufferVel+size_t(i)*data.bufferVelByteStride,12);
        PhU32 id;if(!w.freeIds.empty()){id=w.freeIds.back();w.freeIds.pop_back();}else if(w.nextId<w.desc.maxParticles)id=w.nextId++;else{w.compact();if(w.freeIds.empty())break;id=w.freeIds.back();w.freeIds.pop_back();}
        Vec3 position(p[0],p[1],p[2]);w.solver.drops.push_back({position,Vec3(v[0],v[1],v[2]),position});w.ids.push_back(id);write<PhU32>(created.bufferId,created.bufferIdByteStride,added,id);++added;}
    if(created.numIdsPtr)*created.numIdsPtr=added;return added;
}
void PhFluid::updateParticles(const PhParticleUpdateData& u){
    auto& w=*impl;bool anyForce=u.bufferForce!=nullptr;auto& where=w.where;if(anyForce){if(where.size()!=w.desc.maxParticles)where.assign(w.desc.maxParticles,~0u);for(PhU32 i=0;i<w.ids.size();++i)where[w.ids[i]]=i;}
    for(PhU32 i=0;i<u.numUpdates;++i){PhU32 id=readOr<PhU32>(u.bufferId,u.bufferIdByteStride,i,~0u);if(id==~0u)continue;
        if(readOr<PhU32>(u.bufferFlag,u.bufferFlagByteStride,i,0)&PH_FP_DELETE)w.deleting.insert(id);
        if(anyForce && id<where.size() && where[id]!=~0u){float f[3];memcpy(f,(const unsigned char*)u.bufferForce+size_t(i)*u.bufferForceByteStride,12);float scale=u.forceMode==PH_VELOCITY_CHANGE || u.forceMode==PH_SMOOTH_VELOCITY_CHANGE?1.f:w.stepSeconds;w.solver.drops[where[id]].velocity+=Vec3(f[0],f[1],f[2])*scale;}}
    if(anyForce)for(PhU32 id:w.ids)where[id]=~0u;
}
PhCloth* PhScene::createCloth(const PhClothDesc& d){
    auto cloth=std::make_unique<PhCloth::Impl>();auto& c=*cloth;c.desc=d;c.gravity=(d.flags&PH_CLF_GRAVITY)?impl->gravity:PhVec3();c.bending=d.bendingStiffness;c.damping=(d.flags&PH_CLF_DAMPING)?d.dampingCoefficient*4:0;
    std::vector<PhVec3> start;for(const auto& p:d.clothMesh->points)start.push_back(d.globalPose*p);c.solver.build(start,d.clothMesh->indices,d.density);
    float edges=0;for(const auto& l:c.solver.stretch)edges+=l.rest;if(!c.solver.stretch.empty())c.cellSize=std::max(.1f,edges/c.solver.stretch.size()*1.25f);c.refreshBounds();
    if(d.meshData.indicesBegin)memcpy(d.meshData.indicesBegin,c.solver.indices.data(),std::min<size_t>(c.solver.indices.size(),d.meshData.maxIndices)*4);c.publish();
    impl->cloths.push_back(std::move(cloth));impl->clothHandles.emplace_back();auto& handle=impl->clothHandles.back();handle.impl=impl->cloths.back().get();return &handle;
}
bool PhCloth::isSleeping()const{return impl->asleep;}
void PhCloth::putToSleep(){impl->asleep=true;impl->quiet=0;impl->solver.previous=impl->solver.positions;}
void PhCloth::setWindAcceleration(const PhVec3& v){impl->wind=v;}
void PhCloth::addForceAtVertex(const PhVec3& f,PhU32 v,PhForceMode mode){auto& s=impl->solver;if(v>=s.positions.size() || s.inverseMass[v]==0)return;const float dt=impl->stepSeconds;s.previous[v]-=(mode==PH_VELOCITY_CHANGE?f:f*dt)*dt;impl->wake();}
void PhCloth::attachVertexToGlobalPosition(PhU32 v,const PhVec3& p){if(v<impl->solver.positions.size())impl->solver.pin(v,p);}
class SolidOnly final:public ObjectLayerFilter {public:bool ShouldCollide(ObjectLayer layer)const override{return layer!=GhostLayer;}};
bool PhScene::raycast(const PhVec3& origin,const PhVec3& direction,float length,PhVec3& hit,PhVec3& normal,const PhActor* ignore)const{
    auto& s=*impl;RRayCast ray(RVec3(toJolt(origin)),toJolt(direction)*length);RayCastResult result;SolidOnly solid;IgnoreSingleBodyFilter one(ignore?BodyID(ignore->body):BodyID());
    if(!s.physics.GetNarrowPhaseQueryNoLock().CastRay(ray,result,{},solid,one))return false;
    Vec3 point=Vec3(ray.GetPointOnRay(result.mFraction));hit=toPh(point);
    BodyLockRead lock(s.physics.GetBodyLockInterfaceNoLock(),result.mBodyID);normal=lock.Succeeded()?toPh(lock.GetBody().GetWorldSpaceSurfaceNormal(result.mSubShapeID2,RVec3(point))):-direction;
    return true;
}
void PhScene::setStepSeconds(float seconds){auto& s=*impl;s.stepSeconds=seconds;if(s.water)s.water->stepSeconds=seconds;for(auto& c:s.cloths)c->stepSeconds=seconds;}
void PhScene::step(float dt){auto& s=*impl;setStepSeconds(dt);for(double& t:s.timings)t=0;
    auto mark=std::chrono::steady_clock::now();auto lap=[&](int slot){auto now=std::chrono::steady_clock::now();s.timings[slot]+=std::chrono::duration<double,std::milli>(now-mark).count();mark=now;};
    for(auto& c:s.cloths)stepCloth(s,*c,dt);lap(0);s.physics.Update(dt,1,&s.temp,s.jobs.get());lap(1);
    if(s.water){s.water->compact();s.water->solver.step(s,dt);for(int i=0;i<5;++i)s.timings[2+i]=s.water->solver.stageMS[i];mark=std::chrono::steady_clock::now();
        for(auto& c:s.cloths)if(c->desc.flags&PH_CLF_FLUID_COLLISION)waterOnCloth(*c,s.water->solver,dt);s.water->publish();lap(7);}}
void PhScene::stepTimings(double out[8])const{for(int i=0;i<8;++i)out[i]=impl->timings[i];}
PhScene* PhPhysicsSDK::createScene(const PhSceneDesc& d){
    startJolt();auto* scene=new PhScene;auto& s=*(scene->impl=new PhScene::Impl);s.gravity=d.gravity;
    s.physics.Init(16384,0,65536,16384,s.layers,s.broad,s.pairs);s.physics.SetGravity(toJolt(d.gravity));s.physics.SetCombineFriction(combineFriction);s.physics.SetCombineRestitution(combineRestitution);
    s.materials.emplace_back();s.jobs=std::make_unique<JobSystemThreadPool>(cMaxPhysicsJobs,cMaxPhysicsBarriers,0);return scene;
}
void PhPhysicsSDK::releaseScene(PhScene& scene){auto& s=*scene.impl;for(auto* a:s.actors){BodyID id(a->body);s.bodies().RemoveBody(id);s.bodies().DestroyBody(id);delete a;}delete scene.impl;delete &scene;}
PhTriangleMesh* PhPhysicsSDK::createTriangleMesh(const PhTriangleMeshDesc& d){auto* m=new PhTriangleMesh;m->points=readPoints(d.points,d.numVertices,d.pointStrideBytes);m->indices=readIndices(d);return m;}
PhClothMesh* PhPhysicsSDK::createClothMesh(const PhClothMeshDesc& d){auto* m=new PhClothMesh;m->points=readPoints(d.points,d.numVertices,d.pointStrideBytes);m->indices=readIndices(d);return m;}
PhConvexMesh* PhPhysicsSDK::createConvexMesh(const PhConvexMeshDesc& d){
    startJolt();auto points=readPoints(d.points,d.numVertices,d.pointStrideBytes);ConvexHullBuilder::Positions positions;for(const auto& p:points)positions.push_back(toJolt(p));
    auto* mesh=new PhConvexMesh;mesh->points=points;ConvexHullBuilder builder(positions);const char* error=nullptr;
    if(builder.Initialize(256,1e-3f,error)==ConvexHullBuilder::EResult::Success)for(const auto* face:builder.GetFaces()){const auto* first=face->mFirstEdge;const auto* e=first->mNextEdge;while(e->mNextEdge!=first){mesh->indices.push_back(PhU32(first->mStartIdx));mesh->indices.push_back(PhU32(e->mStartIdx));mesh->indices.push_back(PhU32(e->mNextEdge->mStartIdx));e=e->mNextEdge;}}
    return mesh;
}
