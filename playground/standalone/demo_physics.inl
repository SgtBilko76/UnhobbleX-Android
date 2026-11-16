// Included inside Physics. Stations share the world's CPU fluid, allowing rifle
// water, demo streams and weapon fields to interact under one particle budget.
void demoBox(PhVec3 position,PhVec3 half,shooter::BodyKind kind,unsigned station,bool dynamic=false,bool paddle=false,float angle=0,PhMaterialIndex material=0){
    box(position,half,dynamic,paddle,angle,material);boxes.back().kind=kind;boxes.back().demo=int(station);
}
void buildDemoStations(){
    using Kind=shooter::BodyKind;PhVec3 tank=demos::center(demos::Tank),bunny=demos::center(demos::Rabbit);
    demoBox(tank+PhVec3(0,-.16f,0),{6.4f,.16f,5.2f},Kind::DemoBase,demos::Tank);
    demoBox(tank+PhVec3(0,.06f,0),{6,.06f,4.8f},Kind::DemoBase,demos::Tank);
    for(unsigned panel=0;panel<4;++panel)addGlassPanel(panel);
    demoBox(tank+PhVec3(-1.2f,1.7f,0),{1.8f,.18f,1.6f},Kind::DemoFrame,demos::Tank,false,false,-.30f);
    demoBox(tank+PhVec3(2.7f,.8f,-1.6f),{.7f,.8f,.7f},Kind::DemoFrame,demos::Tank);
    demoBox(tank+PhVec3(0,1.1f,1.4f),{.20f,1.0f,1.2f},Kind::DemoFrame,demos::Tank,false,true);
    demoBox(tank+PhVec3(2,5,1.5f),{.48f,.48f,.48f},Kind::Block,demos::Tank,true);
    PhTriangleMeshShapeDesc shape;shape.meshData=rabbitCollision;PhActorDesc model;model.globalPose.t=bunny+PhVec3(0,-.1f,0);model.shapes.pushBack(&shape);
    Box rabbitBody{actor(model),{2.9f,2.8f,2.5f},false,false,model.globalPose};rabbitBody.kind=Kind::DemoRabbit;rabbitBody.demo=demos::Rabbit;boxes.push_back(rabbitBody);
    PhTriangleMeshShapeDesc glassShape;glassShape.meshData=glassRabbitCollision;PhActorDesc glassModel;glassModel.globalPose.t=PhVec3(-59.75f,-.17f,11.4f);glassModel.globalPose.M.rotY(1.85990667f);glassModel.shapes.pushBack(&glassShape);
    Box glassBody{actor(glassModel),{5.f,4.55f,5.f},false,false,glassModel.globalPose};glassBody.kind=Kind::GlassRabbit;glassBody.demo=int(demos::Rabbit);boxes.push_back(glassBody);
    // The rabbit's origin is at its feet; its ray broad phase needs a centred
    // proxy. Exact hits below use the actual translated bunny triangles.
    for(unsigned station=0;station<demos::Count;++station){PhVec3 p=demos::control(station);
        demoBox(p+PhVec3(-.24f,.25f,0),{.18f,1.35f,2.6f},Kind::DemoFrame,station);
        demoBox(p+PhVec3(-.24f,-1.25f,0),{.35f,.75f,.35f},Kind::DemoFrame,station);
        demoBox(p+PhVec3(.02f,-.12f,0),{.16f,.43f,.92f},Kind::DemoControl,station);
    }
}
bool useDemoControl(PhVec3 eye){
    int station=demos::nearest(eye);if(station<0)return false;
    auto& state=stations[size_t(station)];state.running=!state.running;++state.toggles;
    if(logFile){fprintf(logFile,"World control: %s %s (E pressed).\n",demos::name(unsigned(station)),state.running?"START":"STOP");fflush(logFile);}
    return true;
}
void emitDemoStations(const watergun::Shot& shot){
    // At 3 m/s, three 60-Hz steps separate layers by about the .14m rest
    // spacing. Injecting a whole layer every step over-compresses the fluid
    // near the spout and produces a pressure-driven upward fountain.
    if(gameplayStep%3!=0)return;
    unsigned active=0;for(const auto& s:stations)if(s.running)++active;if(!active)return;
    unsigned capacity=unsigned(baseCapacity),budget=capacity/(shot.firing && shot.ammo==watergun::Ammo::Water?3:1)*2/3;
    unsigned batch=std::clamp(budget/(active*600),1u,27u),available=unsigned(particles.size())-count;
    for(unsigned j=0;j<demos::Count;++j){unsigned station=(j+gameplayStep)%demos::Count;if(!stations[station].running || available<=128)continue;
        std::array<Particle,81> injection{};PhU32 n=std::min((station==demos::Waterfall?std::min(batch,10u):batch)*3,available-128);PhVec3 base=demos::center(station);unsigned side=unsigned(ceilf(sqrtf(float(n))));float offset=float(side-1)*.07f;
        for(PhU32 i=0;i<n;++i){auto& p=injection[i];float x=float(i%side)*.14f-offset,z=float(i/side)*.14f-offset;
            // The spring pushes a wide sheet north along the river, not down a spout.
            if(station==demos::Waterfall){p.position=waterfall::spring()+PhVec3(float(i%13)*.14f-.84f,float(i/13)*.14f,0);p.velocity=PhVec3(0,0,-waterfall::springSpeed);p.life=10;continue;}
            p.position=base+PhVec3(station==demos::Rabbit?.65f:-2.7f,station==demos::Rabbit?rabbit.height+.8f:7.0f,0)+PhVec3(x,0,z);
            p.velocity=PhVec3(0,-3,0);p.life=10;}
        unsigned added=addWater(injection.data(),n);stations[station].emitted+=added;available-=std::min(available,added);
    }
}
bool demoRabbitRay(PhVec3 base,PhVec3 origin,PhVec3 direction,float& nearest){
    PhVec3 hit;bool found=watergun::raycast(rabbit,origin-base,direction,hit,false);
    float d=(hit-(origin-base)).magnitude();if(found && d<nearest){nearest=d;return true;}return false;
}
