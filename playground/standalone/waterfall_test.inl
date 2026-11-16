void waterfallTest(){
    Settings saved=settings;physics.mode(false,settings.threads);physics.reset(12000,SceneKind::Legacy,true,true);
    unsigned solids=0;for(const auto& b:physics.boxes)if(b.kind==shooter::BodyKind::Valley)++solids;
    require(solids==waterfall::solids().size()+2+waterfall::boulders().size()+waterfall::trees().size(),"Waterfall valley is missing solids.");
    require(!physics.stations[demos::Waterfall].running && physics.count==0,"The waterfall did not start idle.");
    // Walk from the Hurricane island, over the bridge, up the ramp, across the planks.
    renderState.capture(true);player.reset(physics.rabbit);legacyFly=false;
    auto walk=[&](PhVec3 from,float yaw,int steps){player.position=from;player.vertical=0;player.yaw=yaw;player.forward=true;for(int i=0;i<steps;++i)advanceLegacyPlayer(dt);player.forward=false;};
    walk(PhVec3(waterfall::bridgeX,watergun::eyeHeight,68),3.1415927f,300);
    require(player.position.z>waterfall::z0+3 && fabsf(player.position.y-watergun::eyeHeight)<.05f,"Player could not walk from the island into the valley.");
    walk(PhVec3(28,watergun::eyeHeight,84),3.1415927f,420);
    require(player.position.z>113 && fabsf(player.position.y-waterfall::bankY-watergun::eyeHeight)<.06f,"Player could not walk up the ramp to the top of the falls.");
    walk(PhVec3(44,waterfall::bankY+watergun::eyeHeight,waterfall::plankZ),1.5707963f,120);
    require(player.position.x>51 && fabsf(player.position.y-waterfall::bankY-watergun::eyeHeight)<.06f,"Player could not cross the plank bridge.");
    // The switch works like every other station, and only its own stream starts.
    auto press=[&](){for(int i=0;i<15;++i)physics.step(false);physics.step(false,demoSwitchShot(demos::Waterfall));};
    press();require(physics.stations[demos::Waterfall].running && !physics.stations[demos::Tank].running && !physics.stations[demos::Rabbit].running,"E did not start only the waterfall.");
    for(int i=0;i<240;++i)physics.step(false);
    unsigned river=0;for(PhU32 i=0;i<physics.count;++i)if(waterfall::inRiver(physics.particles[i].position))++river;
    require(river>100,"The spring did not fill the river.");
    // Run long enough for water to reach the drain: it must then settle under budget,
    // with a real pool, and none of it may leave the valley's channels.
    const unsigned retiredBefore=physics.waterRetired;for(int i=0;i<3000;++i)physics.step(false);
    unsigned pool=0,lost=0,peak=0;for(int i=0;i<1200;++i){physics.step(false);peak=std::max(peak,physics.waterRecords());}
    for(PhU32 i=0;i<physics.count;++i){PhVec3 p=physics.particles[i].position;if(waterfall::inPool(p))++pool;if(p.y<waterfall::poolY-.3f || p.x<waterfall::x0 || p.x>waterfall::x1 || p.z>waterfall::z1)++lost;}
    require(physics.waterfallDrained>500,"Water never reached the stream's drain.");
    require(pool>500,"The waterfall did not form a pool.");
    require(peak<=physics.waterLimit() && physics.waterRetired==retiredBefore,"The running waterfall ate into the water budget.");
    require(lost==0,"Waterfall water escaped its channels.");
    if(logFile){fprintf(logFile,"Waterfall test passed: walk route, switch, %u river / %u pool / %u peak particles, %u drained.\n",river,pool,peak,physics.waterfallDrained);fflush(logFile);}
    press();unsigned stopped=physics.stations[demos::Waterfall].emitted;for(int i=0;i<30;++i)physics.step(false);
    require(physics.stations[demos::Waterfall].emitted==stopped,"Stop did not stop the waterfall.");
    physics.reset(12000,SceneKind::Legacy,true,true);require(!physics.stations[demos::Waterfall].running && physics.count==0 && physics.waterfallDrained==0,"Arena reset did not clear the waterfall.");
    physics.mode(saved.exact,saved.threads);physics.reset(saved.capacity,saved.scene);renderState.capture(true);
}
