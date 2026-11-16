watergun::Shot demoSwitchShot(unsigned station,watergun::Ammo ammo=watergun::Ammo::Explosive){
    // The player stands in front of the sign and presses E.
    watergun::Shot s;s.use=true;s.ammo=ammo;s.viewRay=true;s.eye=demos::control(station)+PhVec3(4,0,0);s.origin=s.eye;s.look=PhVec3(-1,0,0);s.direction=s.look;return s;
}
void demoStationTest(){
    Settings saved=settings;physics.mode(false,saved.threads);physics.reset(12000,SceneKind::Legacy,true,true);
    auto click=[&](unsigned station){for(int i=0;i<15;++i)physics.step(false);physics.step(false,demoSwitchShot(station));};
    require(!physics.stations[0].running && !physics.stations[1].running && physics.count==0,"Demo stations did not start idle.");
    // Switches are used with E next to their sign; no ammo, projectile or water operates them.
    for(auto ammo:{watergun::Ammo::Explosive,watergun::Ammo::Ball,watergun::Ammo::Water,watergun::Ammo::Implosion,watergun::Ammo::Ice}){
        physics.reset(12000,SceneKind::Legacy,true,true);auto fire=demoSwitchShot(demos::Tank,ammo);fire.use=false;fire.firing=true;
        for(int i=0;i<40;++i)physics.step(false,fire);
        require(!physics.stations[0].running && physics.stations[0].toggles==0,"Ammo fire operated a switch.");}
    physics.reset(12000,SceneKind::Legacy,true,true);
    auto distant=demoSwitchShot(demos::Tank);distant.eye=demos::control(demos::Tank)+PhVec3(9,0,0);physics.step(false,distant);
    auto behind=demoSwitchShot(demos::Tank);behind.eye=demos::control(demos::Tank)+PhVec3(-3,0,0);physics.step(false,behind);
    require(!physics.stations[0].running,"E worked from too far away or from behind the sign.");
    physics.step(false,demoSwitchShot(demos::Rabbit));require(physics.stations[1].running && !physics.stations[0].running && physics.stations[1].toggles==1,"E did not operate only the nearest switch.");
    physics.step(false,demoSwitchShot(demos::Rabbit));require(!physics.stations[1].running,"A second E press did not stop the switch.");
    physics.reset(12000,SceneKind::Legacy,true,true);click(demos::Tank);
    require(physics.stations[0].running && !physics.stations[1].running && physics.stations[0].emitted>0,"Tank control did not independently start its stream.");
    for(int i=0;i<50;++i)physics.step(false);
    require(physics.stations[0].running && physics.stations[0].toggles==1,"A running station toggled without E.");
    click(demos::Rabbit);require(physics.stations[0].running && physics.stations[1].running,"Starting rabbit stopped the container.");
    for(int i=0;i<240;++i)physics.step(false);
    unsigned tankParticles=0,rabbitParticles=0;for(PhU32 i=0;i<physics.count;++i){const auto& p=physics.particles[i];
        if((p.position-demos::center(demos::Tank)).magnitudeSquared()<130)++tankParticles;
        if((p.position-demos::center(demos::Rabbit)).magnitudeSquared()<100)++rabbitParticles;}
    require(tankParticles>100 && rabbitParticles>100,"Both demo streams did not produce actual CPU fluid in their local sections.");
    for(const auto& b:physics.boxes)if(b.demo==int(demos::Tank) && b.paddle)require((b.actor->getGlobalPosition()-demos::center(demos::Tank)).magnitude()<5,"Tank paddle escaped into the original arena.");
    click(demos::Tank);unsigned stopped=physics.stations[0].emitted,other=physics.stations[1].emitted;
    for(int i=0;i<30;++i)physics.step(false);require(physics.stations[0].emitted==stopped && physics.stations[1].emitted>other,"Stop did not independently stop emission.");
    click(demos::Rabbit);unsigned retained=physics.count;for(int i=0;i<630;++i)physics.step(false);/* Droplets that splash off an open edge reach the deep floor; only that small loss is allowed. */require(physics.count>=retained-retained/100 && retained>1000,"Stopped demo water expired instead of remaining indefinitely.");
    // Toggle both stations through real hit-testing, spray rifle water, stop /
    // restart one section and compare the full result across worker modes.
    auto input=[&](int i){if(i==0 || i==90)return demoSwitchShot(demos::Tank);if(i==20)return demoSwitchShot(demos::Rabbit);
        if(i>40 && i<80){auto spray=demoSwitchShot(demos::Rabbit,watergun::Ammo::Water);spray.use=false;spray.firing=true;return spray;}return watergun::Shot{};};
    std::vector<uint64_t> reference;physics.reset(12000,SceneKind::Legacy,true,true);
    for(int i=0;i<180;++i){physics.step(false,input(i));reference.push_back(physics.hash());}
    physics.mode(true,saved.threads);physics.reset(12000,SceneKind::Legacy,true,true);simulationWorker.start();
    for(int i=0;i<180;++i){simulationWorker.request(false,input(i));simulationWorker.wait();require(physics.hash()==reference[i],"In-world demo switches/fluid changed Off/background Exact state.");}simulationWorker.stop();
    physics.reset(12000,SceneKind::Legacy,true,true);require(!physics.stations[0].running && !physics.stations[1].running && physics.count==0 && physics.stations[0].emitted==0,"Arena reset did not clear demo state.");
    physics.mode(saved.exact,saved.threads);physics.reset(saved.capacity,saved.scene);renderState.capture(true);
    if(logFile){fprintf(logFile,"Demo station test passed: E-key switches (range / side / ammo-immune), independent start/stop, %u tank + %u rabbit CPU particles, translated paddle, persistent stopped water, reset, 180-step control/cloth/SPH Off/background Exact parity.\n",tankParticles,rabbitParticles);fflush(logFile);}
}
