#pragma once
#include <Jolt/Jolt.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/NarrowPhaseQuery.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <unordered_map>
#include <vector>
#include "parallel.h"
namespace ip {
using namespace JPH;
// CPU position-based fluid prototype. A bounded neighborhood and Jacobi
// density constraints approximate incompressibility; this is not NVIDIA's
// implementation. Fluid-rigid impulses are an explicitly bounded approximation.
// Every stage writes per particle and reads the previous stage, so results do
// not depend on the thread count.
struct Cell { int x,y,z; bool operator==(const Cell& b)const{return x==b.x && y==b.y && z==b.z;} };
struct CellHash { size_t operator()(const Cell& p)const { return size_t(uint32_t(p.x)*73856093u ^ uint32_t(p.y)*19349663u ^ uint32_t(p.z)*83492791u); } };
struct Drop { Vec3 position,velocity,predicted; unsigned contact=0; }; // contact: 1 static, 2 dynamic
class Fluid {
    static constexpr float restDensity=5.0f,contactSkin=.015f;
    static constexpr unsigned grain=256;
    WorkerPool pool;
    std::vector<Cell> cells,sortedCells;
    std::vector<unsigned> buckets,starts,order;
    std::vector<unsigned> links,linkCount;
    std::vector<float> lambda,density;std::vector<unsigned char> moved;
    std::vector<Vec3> correction,velocities,hitImpulse,sorted,sortedVelocity;
    std::vector<BodyID> hitBody;
    Cell cell(Vec3 p) const { return {int(floorf(p.GetX()/kernelRadius)),int(floorf(p.GetY()/kernelRadius)),int(floorf(p.GetZ()/kernelRadius))}; }
    float weight(float ds) const { float q=std::max(0.f,1.f-ds/(kernelRadius*kernelRadius));return q*q*q; }
    Vec3 gradient(Vec3 difference,float ds) const { float q=std::max(0.f,1.f-ds/(kernelRadius*kernelRadius));return difference*(-6.f*q*q/(kernelRadius*kernelRadius)); }
    static Vec3 separation(Vec3 d,unsigned i,unsigned j){
        if(d.LengthSq()>=1e-10f)return d;unsigned lo=std::min(i,j),hi=std::max(i,j);unsigned axis=(lo*73856093u ^ hi*19349663u)%3;
        float sign=i<j?1e-4f:-1e-4f;return axis==0?Vec3(sign,0,0):axis==1?Vec3(0,sign,0):Vec3(0,0,sign);
    }
    // A counting sort keeps each bucket in particle order, so the capped
    // neighbor list picks the same particles on every run. The solver works on
    // a bucket-ordered copy so a cell's particles sit together in memory; links
    // and per-particle solver arrays use that order, and `order` maps back.
    void buildNeighbors(unsigned cap) {
        const unsigned n=unsigned(drops.size());unsigned size=64;while(size<n*2)size*=2;const unsigned mask=size-1;
        cells.resize(n);buckets.resize(n);order.resize(n);starts.assign(size+1,0);sorted.resize(n);sortedCells.resize(n);
        pool.run(n,grain,[&](unsigned begin,unsigned end){for(unsigned i=begin;i<end;++i){cells[i]=cell(drops[i].predicted);buckets[i]=unsigned(CellHash{}(cells[i]))&mask;}});
        for(unsigned i=0;i<n;++i)++starts[buckets[i]];
        for(unsigned b=1;b<size;++b)starts[b]+=starts[b-1];
        starts[size]=n;for(unsigned i=n;i-->0;)order[--starts[buckets[i]]]=i;
        pool.run(n,grain,[&](unsigned begin,unsigned end){for(unsigned k=begin;k<end;++k){sorted[k]=drops[order[k]].predicted;sortedCells[k]=cells[order[k]];}});
        links.resize(size_t(n)*cap);linkCount.resize(n);
        pool.run(n,grain,[&](unsigned begin,unsigned end){for(unsigned i=begin;i<end;++i){const Cell c=sortedCells[i];const Vec3 own=sorted[i];unsigned found=0;
            for(int z=-1;z<=1 && found<cap;++z)for(int y=-1;y<=1 && found<cap;++y)for(int x=-1;x<=1 && found<cap;++x){
                const Cell target{c.x+x,c.y+y,c.z+z};unsigned b=unsigned(CellHash{}(target))&mask;
                for(unsigned j=starts[b],last=starts[b+1];j<last;++j){if(j==i || !(sortedCells[j]==target))continue;float ds=(own-sorted[j]).LengthSq();
                    if(ds>=kernelRadius*kernelRadius)continue;links[size_t(i)*cap+found++]=j;if(found==cap)break;}}
            linkCount[i]=found;}});
    }
public:
    std::vector<Drop> drops; unsigned limit=12000,neighbors=32; double lastMS=0;
    // Milliseconds of the last step: grid and neighbors, density solve, collision, impulses, smoothing and integration.
    double stageMS[5]={};
    float particleMass=.02f,maxBodyImpulsePerSecond=150.f,gravity=-17.31f;
    // Twice the particle spacing keeps the rest density of 5 meaningful.
    float kernelRadius=.48f;
    const BodyFilter* bodyFilter=nullptr;
    void setThreads(unsigned threads){pool.resize(threads);}
    // Mean constraint density from the last solve, in rest-density units.
    float meanDensity()const{if(density.empty())return 0;double sum=0;for(float d:density)sum+=d;return float(sum/density.size()/restDensity);}
    unsigned threads()const{return pool.count();}
    // Fresh shots take priority over older droplets at the configured limit.
    void emit(Vec3 p,Vec3 direction,unsigned count=12) {
        count=std::min(count,limit);if(!count)return;
        if(drops.size()+count>limit)drops.erase(drops.begin(),drops.begin()+std::min(drops.size(),drops.size()+count-limit));
        for(unsigned i=0;i<count;++i){float x=(float(i%3)-1)*.11f,y=(float((i/3)%3)-1)*.11f;
            Vec3 position=p+Vec3(x,y,float(i/9)*.10f);drops.push_back({position,direction*22.f,position});}
    }
    // Owner is anything exposing a Jolt PhysicsSystem as `physics`.
    template<class Owner> void step(Owner& world,float dt) {
        auto start=std::chrono::steady_clock::now(),mark=start;if(drops.empty() || !std::isfinite(dt) || dt<=0){lastMS=0;return;}
        // The constants below were tuned per 60 Hz step; other rates scale them to match over time.
        const float rate=std::abs(dt-1.f/60)<1e-6f?1.f:dt*60;const float reachLimit=.02f*rate,slide=1-std::pow(.88f,rate),smooth=1-std::pow(.92f,rate);
        auto lap=[&](int stage){auto now=std::chrono::steady_clock::now();stageMS[stage]+=std::chrono::duration<double,std::milli>(now-mark).count();mark=now;};for(double& s:stageMS)s=0;
        const unsigned cap=std::min(64u,std::max(1u,neighbors)),n=unsigned(drops.size());
        pool.run(n,grain,[&](unsigned begin,unsigned end){for(unsigned i=begin;i<end;++i){auto& p=drops[i];p.velocity+=Vec3(0,gravity,0)*dt;p.predicted=p.position+p.velocity*dt;}});
        lambda.resize(n);density.resize(n);correction.resize(n);moved.resize(n);
        // One search per step, as in position-based fluids: the kernels fade to
        // zero, so pairs that drift apart during the solve simply stop contributing.
        buildNeighbors(cap);lap(0);
        // Two exact shortcuts: a particle whose neighbourhood did not move in the last pass
        // would recompute the same lambda, and one whose neighbourhood is all below rest
        // density (lambda zero) would sum only zeros into its correction.
        for(int iteration=0;iteration<3;++iteration){
            pool.run(n,grain,[&](unsigned begin,unsigned end){for(unsigned i=begin;i<end;++i){
                if(iteration && !moved[i]){bool still=true;for(unsigned k=0;k<linkCount[i] && still;++k)still=!moved[links[size_t(i)*cap+k]];if(still)continue;}
                float rho=1.f,gradSq=0;Vec3 sum=Vec3::sZero();
                for(unsigned k=0;k<linkCount[i];++k){unsigned j=links[size_t(i)*cap+k];Vec3 d=separation(sorted[i]-sorted[j],order[i],order[j]);float ds=d.LengthSq();
                    rho+=weight(ds);Vec3 g=gradient(d,ds)/restDensity;sum+=g;gradSq+=g.LengthSq();}
                density[i]=rho;float constraint=std::max(0.f,rho/restDensity-1.f);
                lambda[i]=-constraint/(gradSq+sum.LengthSq()+.02f);
            }});
            // Jacobi update: every particle reads the same iteration's positions.
            pool.run(n,grain,[&](unsigned begin,unsigned end){for(unsigned i=begin;i<end;++i){
                if(lambda[i]==0.f){bool zero=true;for(unsigned k=0;k<linkCount[i] && zero;++k)zero=lambda[links[size_t(i)*cap+k]]==0.f;if(zero){correction[i]=Vec3::sZero();continue;}}
                Vec3 delta=Vec3::sZero();
                for(unsigned k=0;k<linkCount[i];++k){unsigned j=links[size_t(i)*cap+k];Vec3 d=separation(sorted[i]-sorted[j],order[i],order[j]);
                    delta+=gradient(d,d.LengthSq())*((lambda[i]+lambda[j])/restDensity);}
                float length=delta.Length();if(length>reachLimit)delta*=reachLimit/length;correction[i]=delta;
            }});
            pool.run(n,grain,[&](unsigned begin,unsigned end){for(unsigned i=begin;i<end;++i){sorted[i]+=correction[i];moved[i]=correction[i]!=Vec3::sZero();}});lap(1);
        }
        pool.run(n,grain,[&](unsigned begin,unsigned end){for(unsigned k=begin;k<end;++k)drops[order[k]].predicted=sorted[k];});
        velocities.resize(n);hitImpulse.resize(n);hitBody.assign(n,BodyID());
        // Nothing else touches bodies during this step, so these queries skip
        // Jolt's locks. Summing per body avoids an unbounded number
        // of rigid-body writes when thousands of particles strike the same body.
        pool.run(n,grain,[&](unsigned begin,unsigned end){for(unsigned i=begin;i<end;++i){auto& p=drops[i];Vec3 delta=p.predicted-p.position;RayCastResult hit;p.contact=0;
            // The ray reaches one skin further, so a resting drop holds its height
            // instead of falling back through the skin and bouncing every few steps.
            float travel=delta.Length();Vec3 reach=travel>1e-5f?delta*((travel+contactSkin)/travel):delta;
            if(delta.LengthSq()>1e-10f && (bodyFilter?world.physics.GetNarrowPhaseQueryNoLock().CastRay(RRayCast(p.position,reach),hit,{},{},*bodyFilter):world.physics.GetNarrowPhaseQueryNoLock().CastRay(RRayCast(p.position,reach),hit))){
                Vec3 position=p.position+reach*hit.mFraction,normal=Vec3::sZero(),surfaceVelocity=Vec3::sZero();bool dynamic=false;
                {BodyLockRead lock(world.physics.GetBodyLockInterfaceNoLock(),hit.mBodyID);
                    if(lock.Succeeded()){const Body& body=lock.GetBody();normal=body.GetWorldSpaceSurfaceNormal(hit.mSubShapeID2,position);
                        surfaceVelocity=body.GetPointVelocity(position);dynamic=body.IsDynamic();p.contact=body.IsStatic()?1:2;}}
                if(!std::isfinite(normal.GetX()) || !std::isfinite(normal.GetY()) || !std::isfinite(normal.GetZ()) || normal.LengthSq()<.25f)normal=-delta.Normalized();else normal=normal.Normalized();
                if(normal.Dot(delta)>0)normal=-normal;
                p.predicted=position+normal*contactSkin;Vec3 incoming=delta/dt,relative=incoming-surfaceVelocity;float inward=relative.Dot(normal);
                if(inward<0){relative-=normal*(inward*1.05f);Vec3 tangent=relative-normal*relative.Dot(normal);relative-=tangent*slide;}
                velocities[i]=surfaceVelocity+relative;
                if(dynamic && inward<0 && particleMass>0){Vec3 impulse=(incoming-velocities[i])*particleMass;float length=impulse.Length();if(length>.35f)impulse*=.35f/length;
                    hitBody[i]=hit.mBodyID;hitImpulse[i]=impulse;}
            }else velocities[i]=(p.predicted-p.position)/dt;
        }});
        lap(2);
        struct Impact { BodyID id; Vec3 impulse; };
        std::unordered_map<uint32_t,Impact> impacts;
        for(unsigned i=0;i<n;++i){if(hitBody[i].IsInvalid())continue;auto key=hitBody[i].GetIndexAndSequenceNumber();auto it=impacts.find(key);
            if(it==impacts.end())impacts.emplace(key,Impact{hitBody[i],hitImpulse[i]});else it->second.impulse+=hitImpulse[i];}
        for(const auto& entry:impacts){Vec3 impulse=entry.second.impulse;float length=impulse.Length(),impulseCap=std::max(0.f,maxBodyImpulsePerSecond)*dt;
            if(length>impulseCap && length>0)impulse*=impulseCap/length;if(impulse.LengthSq()>1e-12f)world.physics.GetBodyInterface().AddImpulse(entry.second.id,impulse);}
        lap(3);
        // XSPH-like velocity smoothing damps relative jitter without damping
        // the translational velocity shared by a moving jet.
        sortedVelocity.resize(n);pool.run(n,grain,[&](unsigned begin,unsigned end){for(unsigned k=begin;k<end;++k){sorted[k]=drops[order[k]].predicted;sortedVelocity[k]=velocities[order[k]];}});
        pool.run(n,grain,[&](unsigned begin,unsigned end){for(unsigned i=begin;i<end;++i){Vec3 blend=Vec3::sZero();float total=0;
            for(unsigned k=0;k<linkCount[i];++k){unsigned j=links[size_t(i)*cap+k];float w=weight((sorted[i]-sorted[j]).LengthSq());blend+=(sortedVelocity[j]-sortedVelocity[i])*w;total+=w;}
            correction[i]=total>1e-6f?blend*(smooth/total):Vec3::sZero();
        }});
        pool.run(n,grain,[&](unsigned begin,unsigned end){for(unsigned k=begin;k<end;++k){unsigned i=order[k];auto& p=drops[i];p.velocity=velocities[i]+correction[k];float speed=p.velocity.Length();if(speed>80.f)p.velocity*=80.f/speed;p.position=p.predicted;}});lap(4);
        lastMS=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    }
};
}
