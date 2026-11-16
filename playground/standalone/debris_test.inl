void debrisRockTest(){
    Settings saved=settings;physics.mode(false,settings.threads);physics.executionLevel=1;physics.reset(12000,SceneKind::Legacy,true,true);
    PhVec3 point(48,2,92);const size_t bodies=physics.boxes.size();
    physics.debris(point,{0,1,0},60);require(physics.rockCount()==60 && physics.boxes.size()==bodies,"Rocks created rigid bodies.");
    for(int i=0;i<300;++i)physics.step(false);
    unsigned resting=0;for(const auto& r:physics.debrisRocks){if(r.resting)++resting;require(r.position.isFinite() && r.position.y>-.05f && r.position.y<3.5f,"A rock left the ground it landed on.");}
    require(resting==60,"Rocks did not come to rest.");
    // Resting rocks stay put at no cost until something disturbs them.
    auto before=physics.debrisRocks;for(int i=0;i<30;++i)physics.step(false);
    for(size_t i=0;i<before.size();++i)require((before[i].position-physics.debrisRocks[i].position).magnitude()<1e-6f && before[i].stamp==physics.debrisRocks[i].stamp,"A resting rock kept moving.");
    PhVec3 middle(0,0,0);for(const auto& r:physics.debrisRocks)middle+=r.position;middle=middle*(1.f/60.f);
    physics.field(middle,40,15,false);unsigned kicked=0;for(const auto& r:physics.debrisRocks)if(!r.resting && r.velocity.y>0)++kicked;require(kicked>30,"A blast did not throw resting rocks back into the air.");
    // Ground that disappears from under a rock lets it fall.
    physics.reset(12000,SceneKind::Legacy,true,true);physics.box({48,4,92},{1.5f,.1f,1.5f},true);PhActor* plank=physics.boxes.back().actor;plank->raiseBodyFlag(PH_BF_KINEMATIC);
    uint32_t seed=7;physics.spawnRock({48,4.6f,92},{0,-1,0},.1f,15,seed);for(int i=0;i<60;++i)physics.step(false);
    require(physics.debrisRocks[0].resting && physics.debrisRocks[0].position.y>4,"A rock did not land on a raised plank.");
    physics.removeBody(physics.boxes.size()-1);for(int i=0;i<120;++i)physics.step(false);
    require(physics.debrisRocks[0].position.y<1,"A rock stayed floating after its ground was removed.");
    // Fast rocks cannot skip a thin wall, the case fixed-step bodies could miss.
    physics.reset(12000,SceneKind::Legacy,true,true);physics.box({48,3,92},{2,3,.03f});physics.spawnRock({48,3,88},{0,0,60},.1f,15,seed);for(int i=0;i<30;++i)physics.step(false);
    require(physics.debrisRocks[0].position.z<92,"A fast rock passed through a thin wall.");
    // Weightless inside the zero-G chamber.
    physics.reset(12000,SceneKind::Legacy,true,true);PhVec3 chamber=zerog::center();physics.spawnRock(chamber,{0,0,0},.1f,15,seed);physics.debrisRocks[0].velocity=PhVec3(.5f,0,0);for(int i=0;i<30;++i)physics.step(false);
    require(fabsf(physics.debrisRocks[0].position.y-chamber.y)<.01f,"A rock fell inside the zero-G chamber.");
    // Rocks expire; the slot is reused and the ring never exceeds its budget.
    physics.reset(12000,SceneKind::Legacy,true,true);physics.spawnRock(point,{0,0,0},.1f,.2f,seed);for(int i=0;i<20;++i)physics.step(false);require(physics.rockCount()==0,"A rock outlived its life.");
    physics.executionLevel=2;for(unsigned i=0;i<physics.rockLimit()+500;++i)physics.spawnRock(point,{0,0,0},.1f,15,seed);require(physics.rockCount()==physics.rockLimit(),"The rock ring exceeded its budget.");
    physics.executionLevel=1;physics.reset(12000,SceneKind::Legacy,true,true);
    // Rocks in the state hash stay identical between serial and background stepping.
    std::vector<uint64_t> reference;auto burst=[&](int i){if(i%20==0)physics.debris(point,{0,1,0},40);};
    for(int i=0;i<160;++i){burst(i);physics.step(false);reference.push_back(physics.hash());}
    physics.mode(true,saved.threads);physics.reset(12000,SceneKind::Legacy,true,true);simulationWorker.start();
    for(int i=0;i<160;++i){burst(i);simulationWorker.request(false);simulationWorker.wait();require(physics.hash()==reference[size_t(i)],"Rocks changed between serial and background stepping.");}simulationWorker.stop();
    physics.mode(saved.exact,saved.threads);physics.executionLevel=saved.level;physics.reset(saved.capacity,saved.scene);settings=saved;renderState.capture(true);
    if(logFile){fprintf(logFile,"Debris rock test passed: landing, rest, blast, lost ground, thin wall, zero-G, expiry, ring budget, serial/background parity.%c",10);fflush(logFile);}
}
