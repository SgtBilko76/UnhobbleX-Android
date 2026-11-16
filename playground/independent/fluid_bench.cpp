// Water stress gate: a dense block falls onto the real arena collision, then
// settles. Prints mean and p95 water milliseconds against the 16.67 ms budget.
#include "fluid.h"
#include <iostream>
#include <stdexcept>
#include <vector>
#include <cstdio>
#include <cstring>
int main(int argc,char** argv){
    using namespace JPH;using namespace ip;
    try{RegisterDefaultAllocator();Factory::sInstance=new Factory();RegisterTypes();
        Arena arena;arena.load("assets/minigame/arena/arena.uxb");
        if(argc<3)throw std::runtime_error("Usage: IndependentFluidBench <threads> <particles>...");unsigned threads=unsigned(std::stoul(argv[1]));printf("%u water threads\n",threads);
        for(int a=2;a<argc;++a){unsigned target=unsigned(std::stoul(argv[a]));
            World world(12);world.loadArena(arena);Fluid fluid;fluid.setThreads(threads);fluid.limit=target;fluid.drops.reserve(target);
            constexpr float spacing=.2f;unsigned side=unsigned(std::ceil(std::cbrt(float(target))));
            for(unsigned i=0;i<target;++i){Vec3 p(-1.48f+(float(i%side)-side*.5f)*spacing,1.f+float(i/(side*side))*spacing,5.5f+(float((i/side)%side)-side*.5f)*spacing);fluid.drops.push_back({p,Vec3::sZero(),p});}
            std::vector<double> samples;double stages[5]={};for(int step=0;step<300;++step){world.step(1.f/60);fluid.step(world,1.f/60);if(step%60==59){unsigned below=0,above=0;float maxSpeed=0;for(const auto& d:fluid.drops){float y=d.position.GetY();if(y<-.5f)++below;else if(y>9.f)++above;maxSpeed=std::max(maxSpeed,d.velocity.Length());}printf("  step %d: %u below floor level, %u above 9, top speed %.1f\n",step+1,below,above,maxSpeed);}if(step>=60){samples.push_back(fluid.lastMS);for(int s=0;s<5;++s)stages[s]+=fluid.stageMS[s];}}
            std::sort(samples.begin(),samples.end());double sum=0;for(double s:samples)sum+=s;
            unsigned finite=0;uint64_t print=1469598103934665603ull;
            for(const auto& d:fluid.drops){if(std::isfinite(d.position.GetY()))++finite;float v[6]={d.position.GetX(),d.position.GetY(),d.position.GetZ(),d.velocity.GetX(),d.velocity.GetY(),d.velocity.GetZ()};
                for(float f:v){uint32_t bits;std::memcpy(&bits,&f,4);print=(print^bits)*1099511628211ull;}}
            printf("%u particles: water mean %.2f ms, p95 %.2f ms, worst %.2f ms, %.0f%% of 60 Hz budget, %u finite, state %016llx\n",target,sum/samples.size(),samples[samples.size()*95/100],samples.back(),100*(sum/samples.size())/16.667,finite,(unsigned long long)print);for(double& s:stages)s/=samples.size();double height=0,top=-1e9;for(const auto& d:fluid.drops){height+=d.position.GetY();top=std::max(top,double(d.position.GetY()));}
            printf("  stages ms: grid %.2f, density %.2f, collision %.2f, impulses %.2f, smooth+integrate %.2f | quality: mean density %.3f, mean height %.3f, top %.3f\n",stages[0],stages[1],stages[2],stages[3],stages[4],fluid.meanDensity(),height/fluid.drops.size(),top);fflush(stdout);
        }
        UnregisterTypes();delete Factory::sInstance;Factory::sInstance=nullptr;return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
