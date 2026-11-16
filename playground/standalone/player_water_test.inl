void playerWaterTest(){
    if(!physics.rabbitAvailable)return;Settings saved=settings;
    auto simulate=[&](bool withPlayer){
        physics.mode(false,1);physics.reset(12000,SceneKind::Legacy,true,true);
        std::array<Particle,48> drops{};for(unsigned i=0;i<drops.size();++i)drops[i].position=PhVec3(75.f+float(i%4)*.14f,20.f+float((i/4)%4)*.14f,float(i/16)*.14f);
        require(physics.addWater(drops.data(),unsigned(drops.size()))==drops.size(),"Cannot seed player-water collision test.");
        for(int i=0;i<30;++i){watergun::Shot s;s.playerPresent=withPlayer;s.eye=PhVec3(73.f+float(i)*.12f,21.5f,0.14f);physics.step(false,s);}
        PhVec3 centroid(0,0,0);for(PhU32 i=0;i<physics.count;++i)centroid+=physics.particles[i].position;return centroid/float(physics.count);
    };
    PhVec3 untouched=simulate(false),pushed=simulate(true);require((pushed-untouched).magnitude()>.1f,"Moving player capsule did not disturb active water.");
    physics.mode(true,saved.threads);physics.executionLevel=2;physics.reset(12000,SceneKind::Legacy,true,true);
    std::array<Particle,32> drops{};for(unsigned i=0;i<drops.size();++i)drops[i].position=PhVec3(float(i%8)*.14f,.18f,float(i/8)*.14f);
    require(physics.addWater(drops.data(),unsigned(drops.size()))==drops.size(),"Cannot seed sleeping-water test.");
    for(int i=0;i<240;++i)physics.step(false);require(physics.sleepingWater()>0,"Player-water fixture did not settle.");
    unsigned before=physics.waterWoken;for(int i=0;i<24;++i){watergun::Shot s;s.playerPresent=true;s.eye=PhVec3(-1.f+float(i)*.08f,watergun::eyeHeight,.2f);physics.step(false,s);}
    require(physics.waterWoken>before && physics.water.size()==drops.size(),"Walking did not wake nearby settled water.");
    physics.mode(saved.exact,saved.threads);physics.executionLevel=saved.level;physics.reset(saved.capacity,saved.scene);renderState.capture(true);
    if(logFile){fprintf(logFile,"Player water passed: moving capsule displaced active water and woke nearby sleeping droplets.\n");fflush(logFile);}
}
