void stepClockTest(){
    // Two seconds of 50 ms steps, then cheap steps: the clock must return to 60 Hz, not race.
    double clock=0,next=0;for(int i=0;i<40;++i){clock=std::max(clock,next)+50;next=scheduleNextStep(next,clock);}
    const double recovery=clock;unsigned after=0;while(clock<recovery+1000){clock=std::max(clock,next)+1;next=scheduleNextStep(next,clock);++after;}
    require(after>=59 && after<=62,"Simulation raced to repay a slowdown.");
    // Small timing jitter still averages to 60 Hz.
    clock=next=0;unsigned steps=0;while(clock<3000){clock=std::max(clock,next)+(steps%2?26.f:2.f);next=scheduleNextStep(next,clock);++steps;}
    require(steps>=175 && steps<=181,"Jitter changed the 60 Hz step rate.");
}
void stepRateTest(){
    StepRate rate;require(rate.hertz()==60,"Physics rate must start at 60 Hz.");
    rate.finished(40);require(rate.hertz()==30,"A long step must drop straight to 30 Hz.");
    for(int i=0;i<29;++i)rate.finished(5);require(rate.hertz()==30,"Physics rate climbed too early.");
    rate.finished(5);require(rate.hertz()==60,"Physics rate did not climb back.");
    for(int i=0;i<30;++i){rate.finished(5);rate.finished(i%2?5:9);}require(rate.hertz()==60,"Near-budget steps must hold the rate.");
    for(int i=0;i<60;++i)rate.finished(3);require(rate.hertz()==120,"Cheap steps must reach 120 Hz.");
    rate.finished(8);require(rate.hertz()==60,"A step over budget must leave 120 Hz.");
    for(int i=0;i<3;++i)rate.finished(1,1,10);require(rate.hertz()==30,"Late steps must drop the rate.");
    for(int i=0;i<60;++i)rate.finished(1,20);require(rate.hertz()==30,"Slow frames must hold the rate.");
    // One simulated second of gun water is the same amount at every rate.
    watergun::Shot shot;shot.firing=true;shot.origin=PhVec3(0,6,0);shot.direction=PhVec3(0,0,-1);unsigned made[3]={};const float seconds[3]={1.f/120,1.f/60,1.f/30};const int steps[3]={120,60,30};
    for(int i=0;i<3;++i){physics.reset(12000,SceneKind::Rabbit,true);for(int s=0;s<steps[i];++s){physics.step(false,shot,seconds[i]);require(physics.gameplayTicks<=2,"Too many gameplay ticks in a step.");}
        require(fabs(physics.simulatedSeconds-1.0)<.001,"Simulated time drifted from the step rate.");made[i]=physics.count;}
    require(made[1]>0 && made[0]+27>=made[1] && made[0]<=made[1]+27 && made[2]+27>=made[1] && made[2]<=made[1]+27,"Water gun flow changed with the physics rate.");
}
void featureTest(){
    stepClockTest();
    if(!physics.rabbitAvailable)return;Settings saved=settings;bool savedFlight=legacyFly;stepRateTest();
    auto empty=[&](int level){selectExecutionLevel(level);physics.reset(12000,SceneKind::Rabbit,true,false);};
    auto inject=[&](unsigned n,unsigned start,float y=2.f){std::vector<Particle> batch(n);
        for(unsigned i=0;i<n;++i){unsigned k=start+i;batch[i].position=PhVec3(50+float(k%100)*.18f,y+float(k/10000)*.18f,float((k/100)%100)*.18f);}
        require(physics.addWater(batch.data(),n)==n,"Persistent-water injection was truncated.");};
    empty(1);inject(32,0);for(int i=0;i<780;++i)physics.step(false);
    require(physics.count==32 && physics.water.size()==32 && !physics.waterRetired,"Water expired below its retention cap.");
    for(unsigned n=32;n<10000;){unsigned batch=std::min(1024u,10000-n);inject(batch,n);physics.step(false);n+=batch;}
    require(physics.count==10000 && physics.water.size()==10000 && !physics.waterRetired,"Normal water cap failed before replacement.");
    inject(32,10000);physics.step(false);bool oldSurvivor=false;for(uint64_t token=1;token<=32;++token)oldSurvivor|=physics.water.count(token)!=0;
    require(physics.count==10000 && physics.water.size()==10000 && physics.waterRetired==32 && oldSurvivor && physics.water.count(257),"Old-water retirement was not bounded, age-biased and staggered.");
    empty(2);inject(32,0,.04f);for(int i=0;i<150;++i)physics.step(false);
    unsigned slept=physics.sleepingWater();require(slept>0 && physics.water.size()==32,"Settled Plus water did not sleep without disappearing.");
    physics.wakeWaterNear({54,0,0},20,{0,2,0});physics.step(false);
    require(physics.waterWoken>0 && physics.water.size()==32,"Weapon wake lost persistent water.");
    selectExecutionLevel(1);for(int i=0;i<4;++i)physics.step(false);require(!physics.sleepingWater() && physics.count==32,"Leaving Plus did not restore sleeping water to the SDK.");
    empty(3);require(physics.waterLimit()==60000 && !legacyFly,"Max did not enable its budget while retaining hold-to-start flight.");
    for(unsigned n=0;n<60000;){unsigned batch=std::min(4000u,60000-n);inject(batch,n);physics.step(false);n+=batch;}
    if(logFile){fprintf(logFile,"Max pool probe: retained %u, active %u, sleeping %u, births %llu, retired %u.\n",unsigned(physics.water.size()),physics.count,physics.sleepingWater(),physics.waterSequence,physics.waterRetired);fflush(logFile);}
    require(physics.water.size()==60000 && physics.count+physics.sleepingWater()==60000,"Actual SDK / sleeping Max pool did not retain 60000 particles.");
    selectExecutionLevel(1);physics.step(false);require(physics.water.size()==59936,"Leaving Max removed the entire excess pool in one burst.");
    {uint64_t previousBirth=physics.waterSequence;unsigned beforeRetired=physics.waterRetired;
        watergun::Shot jet;jet.firing=true;jet.ammo=watergun::Ammo::Water;jet.origin=PhVec3(30,4,0);
        physics.step(false,jet);
        require(physics.waterSequence>previousBirth && physics.water.count(previousBirth+1) && physics.waterRetired>beforeRetired,
            "Water gun stalled while the previous mode's excess water was being retired.");
        require(physics.water.size()>physics.waterLimit() && physics.water.size()<59936,"Mode switch did not retire excess water gradually while firing.");}
    watergun::Shot shot;shot.firing=true;shot.ammo=watergun::Ammo::Water;shot.origin=PhVec3(30,4,0);
    empty(1);physics.step(false,shot);unsigned normalFlow=physics.count;physics.debris({30,2,0},{0,1,0},8);unsigned normalDebris=physics.rockCount();
    empty(3);physics.step(false,shot);require(physics.count==normalFlow*2,"Max rifle did not emit exactly twice the normal flow.");
    physics.debris({30,2,0},{0,1,0},8);require(physics.rockCount()==normalDebris*10,"Max explosive debris was not tenfold.");
    empty(1);physics.combatEnabled=true;Particle probe{};probe.position=PhVec3(41,2,0);require(physics.addWater(&probe,1)==1,"Cannot add implosion probe.");
    physics.effects.push_back({shooter::EffectKind::Implosion,{40,2,0},{40,2,0},0,.3f,9});
    for(int i=0;i<6;++i)physics.step(false);require(physics.particles[0].velocity.x<0 && !physics.implosionBlasts,"Implosion did not pull before detonation.");
    for(int i=0;i<20 && !physics.implosionBlasts;++i)physics.step(false);
    require(physics.implosionBlasts==1 && physics.particles[0].velocity.dot(physics.particles[0].position-PhVec3(40,2,0))>0,"Completed implosion did not push the gathered water outward.");
    for(int i=0;i<60;++i)physics.step(false);require(physics.implosionBlasts==1,"Implosion detonated more than once.");
    selectExecutionLevel(1);physics.reset(12000,SceneKind::Legacy,true,true);
    for(const auto& b:physics.boxes)if(b.kind==shooter::BodyKind::DemoBase)require(b.actor->getGlobalPosition().y-b.half.y>=.07f,"Tank base still intersects ground level.");
    require(glass::total==600 && fabsf(glass::pose(0).t.y-3.4f)<.001f,"Raised tank / fivefold fracture templates are inconsistent.");
    auto savedPlayer=player;selectExecutionLevel(3);require(!legacyFly,"Selecting Max immediately started flight.");
    flyUp=true;updateMaxFlight(100,true);updateMaxFlight(1099,true);require(!legacyFly,"A short Space hold started noclip.");
    updateMaxFlight(1100,true);require(legacyFly,"A one-second Space hold did not start noclip.");
    flyUp=false;updateMaxFlight(1110,true);flightCancel=true;updateMaxFlight(1200,true);require(legacyFly,"Ctrl bypassed the two-second flight guard.");
    updateMaxFlight(3200,true);require(legacyFly,"Holding early Ctrl generated a second cancel edge.");
    flightCancel=false;updateMaxFlight(3201,true);flightCancel=true;updateMaxFlight(3202,true);require(!legacyFly,"Ctrl did not land after the flight guard.");
    flightCancel=false;flyUp=true;updateMaxFlight(3300,true);updateMaxFlight(4500,true);require(!legacyFly,"Landing reactivated flight without a Space release.");
    flyUp=false;updateMaxFlight(4501,true);flyUp=true;updateMaxFlight(4502,true);updateMaxFlight(5502,true);require(legacyFly,"Space release/rehold did not rearm flight.");
    flyUp=false;player.position=PhVec3(-38,20,11);player.pitch=.5f;player.forward=player.sprint=true;
    PhVec3 start=player.position;advanceLegacyPlayer(.05f);
    require(player.position.y>start.y+.1f && (player.position-start).magnitude()>1,"Max flight did not follow view pitch / boosted travel.");
    player.forward=false;flyDown=true;float high=player.position.y;advanceLegacyPlayer(.05f);require(player.position.y<high,"Max flight did not descend.");
    player.position=demos::center(demos::Tank)+PhVec3(0,3,0);for(int i=0;i<20;++i)advanceLegacyPlayer(.05f);
    require(player.position.y<-20 && fabsf(player.position.x-demos::center(demos::Tank).x)<.01f,"Max noclip collided with the tank/floor or respawned below ground.");
    watergun::Shot capsule;capsule.playerPresent=true;capsule.eye=PhVec3(-38,10,21);physics.step(false,capsule);require(physics.playerCollider!=nullptr,"Walking player capsule was not created.");
    bool wasGun=gunMode,wasShooter=shooterApp;gunMode=shooterApp=true;auto noclipShot=currentShot();require(!noclipShot.playerPresent,"Noclip still advertised a solid player.");
    physics.step(false,noclipShot);require(!physics.playerCollider,"Noclip left a blocking SDK capsule behind.");gunMode=wasGun;shooterApp=wasShooter;
    updateMaxFlight(6000,false);require(!legacyFly,"Disabled flight controls left noclip active.");
    {int savedCap=renderCap;renderCap=0;applyGraphics();require(renderCap==0 && renderCapIndex()==5,"Unlimited render limit was not preserved by graphics settings.");
        renderCap=60;applyGraphics();require(renderCap==60 && renderCapIndex()==1,"Render limit was not preserved by graphics settings.");renderCap=savedCap;}
    player=savedPlayer;flyUp=flyDown=flightCancel=false;maxFlightGesture.reset();
    settings=saved;selectExecutionLevel(saved.level);physics.reset(saved.capacity,saved.scene);legacyFly=savedFlight;renderState.capture(true);
    if(logFile){fprintf(logFile,"New features passed: indefinite water, sleeping/waking droplets, Max water pool, flight controls, noclip and persistent render limit selection.\n");fflush(logFile);}
}
