#include "world.h"
#include <iostream>
#include <stdexcept>

static void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
int main(){
    using namespace JPH;using namespace ip;
    try{RegisterDefaultAllocator();Factory::sInstance=new Factory();RegisterTypes();
        {
            Arena arena;arena.load("assets/minigame/arena/arena.uxb");World world(2);world.loadArena(arena);
            size_t dynamic=0;unsigned rotated=0;auto& bi=world.physics.GetBodyInterface();
            for(const auto& object:arena.objects)if(object.kind==2 || object.kind==3){
                check(dynamic<world.bodies.size(),"missing original dynamic prop");
                Vec3 x=bi.GetRotation(world.bodies[dynamic++].id)*Vec3::sAxisX();
                Vec3 expected(object.matrix[0],object.matrix[3],object.matrix[6]);
                check((x-expected).Length()<.01f,"original prop rotation was lost");
                if((expected-Vec3::sAxisX()).Length()>.1f)++rotated;
            }
            check(rotated>0,"fixture contains no rotated prop");
            auto floor=[&](Vec3 from){float t=1;return world.ray(from,Vec3(0,-6,0),t);};
            check(floor(Vec3(16,2,5)) && floor(Vec3(36,2,24)) && floor(Vec3(36,2,51)),"bridge or island floor missing");
            check(floor(Vec3(9.4f,2,80)) && floor(Vec3(92,2,51)),"house bridge or open-floor platform missing");
            check(!floor(Vec3(65,2,20)),"map gap has an invisible floor");
            bool checkerHidden=false,bridgeHidden=false,islandVisible=false;
            for(const auto& b:world.staticBoxes){Vec3 p=bi.GetPosition(b.id);
                if((p-Vec3(92,-.4f,51)).Length()<.01f)checkerHidden=!b.render;
                if((p-Vec3(63.1f,-.25f,51)).Length()<.01f)bridgeHidden=!b.render;
                if((p-Vec3(36,-.4f,51)).Length()<.01f)islandVisible=b.render;}
            check(checkerHidden && bridgeHidden && islandVisible,"extension collision and visual ownership overlap");
            auto blocked=[&](Vec3 from,Vec3 direction){float t=1;return world.ray(from,direction,t);};
            check(!blocked(Vec3(57,1,51),Vec3(2,0,0)),"hurricane bridge opening is blocked");
            check(blocked(Vec3(57,1,40),Vec3(2,0,0)),"hurricane rail is missing");
            check(!blocked(Vec3(67,1,51),Vec3(2,0,0)),"open-floor bridge opening is blocked");
            check(blocked(Vec3(67,1,38),Vec3(2,0,0)),"open-floor rail is missing");
            std::cout<<"World test passed: "<<dynamic<<" authored dynamic poses ("<<rotated<<" rotated), deck surfaces, map gap and both bridge openings.\n";
        }
        UnregisterTypes();delete Factory::sInstance;Factory::sInstance=nullptr;return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
