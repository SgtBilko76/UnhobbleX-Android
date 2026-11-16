#include "fluid.h"
#include <iostream>
#include <stdexcept>

static void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
static bool finite(JPH::Vec3 p){return std::isfinite(p.GetX()) && std::isfinite(p.GetY()) && std::isfinite(p.GetZ());}
int main(){
    JPH::RegisterDefaultAllocator();JPH::Factory::sInstance=new JPH::Factory();JPH::RegisterTypes();
    try{
        {
            ip::World world(2);world.box(JPH::Vec3(0,-.5f,0),JPH::Vec3(12,.5f,12),false);
            world.box(JPH::Vec3(2,2,0),JPH::Vec3(.1f,2,4),false);world.physics.OptimizeBroadPhase();
            ip::Fluid water;water.limit=10;water.emit(JPH::Vec3(0,3,0),JPH::Vec3(1,0,0),10);
            water.emit(JPH::Vec3(5,3,0),JPH::Vec3(1,0,0),3);
            check(water.drops.size()==10 && water.drops.back().position.GetX()>4,"New emission did not replace old particles at the limit");
            water.drops.clear();
            for(int z=0;z<4;++z)for(int y=0;y<4;++y)for(int x=0;x<4;++x){JPH::Vec3 p(-2+x*.10f,4+y*.10f,-2+z*.10f);water.drops.push_back({p,JPH::Vec3::sZero(),p});}
            float initial=(water.drops[0].position-water.drops[63].position).Length();
            for(int i=0;i<120;++i){world.step(1.f/60);water.step(world,1.f/60);}
            check(water.drops.size()==64,"Simulation lost particles");
            check((water.drops[0].position-water.drops[63].position).Length()>initial,"Dense fluid did not expand");
            for(const auto& p:water.drops){if(!finite(p.position) || !finite(p.velocity) || p.position.GetY()<=-.08f)std::cerr<<"bad particle "<<p.position.GetX()<<" "<<p.position.GetY()<<" "<<p.position.GetZ()<<"\n";
                check(finite(p.position) && finite(p.velocity) && p.position.GetY()>-.08f,"Fluid became non-finite or passed through floor");}
            water.drops.clear();JPH::Vec3 start(0,1,0);water.drops.push_back({start,JPH::Vec3(100,0,0),start});
            water.step(world,1.f/30);const auto& hit=water.drops[0];
            check(hit.position.GetX()<1.95f && hit.velocity.GetX()<=.1f,"High-speed particle did not collide with wall");
            water.drops.clear();water.neighbors=32;
            for(int i=0;i<8;++i){JPH::Vec3 p(0,3,0);water.drops.push_back({p,JPH::Vec3::sZero(),p});}
            for(int i=0;i<5;++i)water.step(world,1.f/60);
            check((water.drops[0].position-water.drops[1].position).Length()>1e-7f,"Coincident particles remained locked together");
            water.drops.clear();for(int y=0;y<10;++y)for(int z=0;z<10;++z)for(int x=0;x<12;++x){JPH::Vec3 p(-5+x*.19f,4+y*.19f,-1+z*.19f);water.drops.push_back({p,JPH::Vec3::sZero(),p});}
            double sum=0;for(int i=0;i<20;++i){water.step(world,1.f/60);sum+=water.lastMS;}
            check(water.drops.size()==1200 && std::all_of(water.drops.begin(),water.drops.end(),[](const ip::Drop& p){return finite(p.position) && finite(p.velocity);}),"Dense fluid stress lost particles or became non-finite");
            std::cout<<"Dense 1200-particle CPU step average: "<<sum/20<<" ms (single-threaded, observational).\n";
            {
                // Fixed-step state must match bit for bit at every thread count.
                auto run=[&](unsigned threads){ip::World solo(2);solo.box(JPH::Vec3(0,-.5f,0),JPH::Vec3(12,.5f,12),false);solo.box(JPH::Vec3(0,1,0),JPH::Vec3(.4f,.4f,.4f),true);solo.physics.OptimizeBroadPhase();
                    ip::Fluid block;block.setThreads(threads);for(int y=0;y<10;++y)for(int z=0;z<10;++z)for(int x=0;x<12;++x){JPH::Vec3 p(-1+x*.19f,1.5f+y*.19f,-1+z*.19f);block.drops.push_back({p,JPH::Vec3::sZero(),p});}
                    for(int i=0;i<40;++i){solo.step(1.f/60);block.step(solo,1.f/60);}check(block.threads()==threads,"Fluid thread count was not applied");
                    std::vector<float> state;for(const auto& d:block.drops)for(JPH::Vec3 v:{d.position,d.velocity}){state.push_back(v.GetX());state.push_back(v.GetY());state.push_back(v.GetZ());}return state;};
                auto reference=run(1);for(unsigned threads:{2u,4u,12u})check(reference==run(threads),"Water state changed with the thread count");
            }
            {
                ip::World coupling(2);auto dynamic=coupling.box(JPH::Vec3(2,2,0),JPH::Vec3(.35f,.5f,.5f),true);
                auto kinematic=coupling.box(JPH::Vec3(2,2,4),JPH::Vec3(.35f,.5f,.5f),true);
                auto& bodies=coupling.physics.GetBodyInterface();bodies.SetMotionType(kinematic,JPH::EMotionType::Kinematic,JPH::EActivation::DontActivate);
                bodies.DeactivateBody(dynamic);coupling.physics.SetGravity(JPH::Vec3::sZero());coupling.physics.OptimizeBroadPhase();
                ip::Fluid jet;jet.emit(JPH::Vec3(0,2,0),JPH::Vec3(1,0,0),12);jet.emit(JPH::Vec3(0,2,4),JPH::Vec3(1,0,0),12);
                for(int i=0;i<12;++i){jet.step(coupling,1.f/60);coupling.step(1.f/60);}
                float dynamicV=bodies.GetLinearVelocity(dynamic).GetX();auto kinematicV=bodies.GetLinearVelocity(kinematic);
                check(dynamicV>.001f && std::isfinite(dynamicV) && bodies.IsActive(dynamic),"Water jet did not wake and push dynamic body");
                check(kinematicV.LengthSq()<1e-10f,"Water jet changed kinematic body velocity");
                std::cout<<"Two-way jet: dynamic body velocity "<<dynamicV<<"; kinematic velocity unchanged.\n";
            }
            {
                ip::World coupling(2);auto target=coupling.box(JPH::Vec3(2,2,0),JPH::Vec3(.35f,.5f,.5f),true);coupling.physics.OptimizeBroadPhase();
                float inverseMass=0;{JPH::BodyLockRead lock(coupling.physics.GetBodyLockInterface(),target);check(lock.Succeeded(),"Cannot inspect test body");inverseMass=lock.GetBody().GetMotionProperties()->GetInverseMass();}
                ip::Fluid jet;jet.maxBodyImpulsePerSecond=3.f;
                for(unsigned i=0;i<200;++i){JPH::Vec3 p(1.3f,1.6f+.08f*float(i%10),-.4f+.08f*float((i/10)%10));jet.drops.push_back({p,JPH::Vec3(40,0,0),p});}
                jet.step(coupling,1.f/60);float actual=coupling.physics.GetBodyInterface().GetLinearVelocity(target).Length();
                float maximum=jet.maxBodyImpulsePerSecond/60*inverseMass;
                check(actual>1e-8f && actual<=maximum*1.01f+1e-7f,"Many-particle impulse exceeded configured per-body cap");
            }
            std::cout<<"Independent fluid checks passed: bounded replacement, density, finite floor contact, swept wall and coincident particles.\n";
        }
        JPH::UnregisterTypes();delete JPH::Factory::sInstance;JPH::Factory::sInstance=nullptr;return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";JPH::UnregisterTypes();delete JPH::Factory::sInstance;JPH::Factory::sInstance=nullptr;return 1;}
}
