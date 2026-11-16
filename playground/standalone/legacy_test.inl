void legacyTest(){
    Settings saved=settings;physics.mode(false,settings.threads);physics.reset(12000,SceneKind::Legacy,true,true);
    unsigned groups[4]={};for(const auto& b:physics.boxes)if(b.dynamic && b.legacyObject>=0)++groups[physics.legacy.objects[size_t(b.legacyObject)].group];
    require(groups[1]==111 && groups[2]==61 && groups[3]==37,"Original arena prop counts changed.");
    require(physics.curtains.size()==3 && std::all_of(physics.curtains.begin(),physics.curtains.end(),[](const auto& c){return c->count==529;}),"Edited curtain cages changed.");
    require(physics.count==0 && physics.legacy.textureFiles.size()==6,"Legacy initial fluid/textures changed.");
    std::vector<std::vector<PhVec3>> original;for(const auto& c:physics.curtains)original.push_back(c->positions);
    // Cold scenery stays asleep until an interaction; applying a real cloth
    // impulse then starts deformation while retaining the authored anchors.
    for(int i=0;i<120;++i)physics.step(false);
    for(const auto& c:physics.curtains){require(c->cloth->isSleeping(),"Idle cloth woke without interaction.");c->cloth->addForceAtVertex(PhVec3(0,0,2),c->count/2,PH_VELOCITY_CHANGE);}
    for(int i=0;i<60;++i)physics.step(false);
    float motion=0;for(size_t i=0;i<physics.curtains.size();++i){const auto& c=physics.curtains[i];const auto& o=physics.legacy.objects[c->object];
        for(auto pin:o.pins)require((c->positions[pin]-original[i][pin]).magnitude()<.015f,"Curtain world joint moved.");
        for(unsigned v=0;v<c->count;++v){require(c->positions[v].isFinite(),"Invalid cloth vertex.");motion=std::max(motion,(c->positions[v]-original[i][v]).magnitude());}}
    require(motion>.08f,"CPU curtains did not deform under gravity and wind.");
    require(physics.combat.destroyed==0,"Suspended goblet broke without an impact.");
    // The first domino pushes its neighbouring row through real SDK contacts.
    auto first=std::find_if(physics.boxes.begin(),physics.boxes.end(),[&](const Box& b){return b.legacyObject>=0 && physics.legacy.objects[size_t(b.legacyObject)].group==1;});
    require(first!=physics.boxes.end(),"No domino probe.");PhVec3 direction(0,0,0);float closest=100;
    for(auto it=physics.boxes.begin();it!=physics.boxes.end();++it)if(it!=first && it->legacyObject>=0 && physics.legacy.objects[size_t(it->legacyObject)].group==1){
        PhVec3 delta=it->home-first->home;float separation=delta.magnitudeSquared();if(separation<closest){closest=separation;direction=delta;}}
    direction.y=0;direction.normalize();first->actor->addForceAtPos(direction*(3*first->actor->getMass()),first->actor->getGlobalPosition()+PhVec3(0,first->half.y*.8f,0),PH_IMPULSE,true);
    for(int i=0;i<150;++i)physics.step(false);
    unsigned moved=0;for(const auto& b:physics.boxes)if(b.legacyObject>=0 && physics.legacy.objects[size_t(b.legacyObject)].group==1 && (b.actor->getGlobalPosition()-b.home).magnitude()>.15f)++moved;
    require(moved>=2,"Domino contact chain did not propagate.");
    watergun::Shot hit;hit.firing=true;hit.ammo=watergun::Ammo::Explosive;hit.viewRay=true;
    hit.eye=PhVec3(-5,2,23.2f);hit.origin=hit.eye;hit.look=PhVec3(-1,0,0);hit.direction=hit.look;
    physics.step(false,hit);require(physics.combat.destroyed>=20 && physics.combat.score>=200,"Explosive hit did not release original convex goblet fragments.");
    watergun::Shot ball=hit;ball.firing=false;ball.throwBall=true;physics.step(false,ball);
    require(std::any_of(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Ball;}),"Classic green sphere did not spawn.");
    // Include the original rigid props, CPU cloth, real SPH and mixed weapon
    // forces in a synchronous Off versus background Exact state comparison.
    auto input=[&](int step){watergun::Shot s=hit;
        if(step<90){s.ammo=watergun::Ammo::Water;s.origin=PhVec3(7,4,3);s.direction=PhVec3(1,0,0);}
        else if(step<150)s.ammo=watergun::Ammo::Explosive;
        else if(step<210)s.ammo=watergun::Ammo::Implosion;
        else s.firing=false;return s;};
    std::vector<uint64_t> states;physics.mode(false,saved.threads);physics.reset(12000,SceneKind::Legacy,true,true);
    for(int i=0;i<300;++i){physics.step(false,input(i));states.push_back(physics.hash());}
    physics.mode(true,saved.threads);physics.reset(12000,SceneKind::Legacy,true,true);simulationWorker.start();
    for(int i=0;i<300;++i){simulationWorker.request(false,input(i));simulationWorker.wait();require(physics.hash()==states[i],"Original arena Off/background Exact state mismatch.");}
    simulationWorker.stop();renderState.capture(true);
    player.reset(physics.rabbit);legacyFly=false;
    require(fabsf(legacyFloor(PhVec3(-1.4841f,watergun::eyeHeight,5.5152f)))<.1f,"Player cannot find the main platform floor.");
    require(fabsf(legacyFloor(PhVec3(36,watergun::eyeHeight,51)))<.1f,"Player cannot find the hurricane platform floor.");
    require(fabsf(legacyFloor(PhVec3(65,watergun::eyeHeight,25))-physics.deepFloorMax.y)<.5f,"Empty map space has an invisible floor above the catch floor.");
    player.position=PhVec3(-1.4841f,watergun::eyeHeight,5.5152f);player.vertical=legacyJumpSpeed();float jumpApex=player.position.y;
    for(int i=0;i<180;++i){advanceLegacyPlayer(dt);jumpApex=std::max(jumpApex,player.position.y);}
    float oldHeight=36.f/(2.f*worldGravity);
    require(fabsf((jumpApex-watergun::eyeHeight)/oldHeight-3.f)<.15f,"Normal jump height was not tripled.");
    player.reset(physics.rabbit);player.position=PhVec3(65,watergun::eyeHeight,25);
    for(int i=0;i<600 && player.deepFloorTimer<0;++i)advanceLegacyPlayer(dt);
    require(player.deepFloorTimer>=0 && fabsf(player.position.y-(physics.deepFloorMax.y+watergun::eyeHeight))<.5f,"Player did not fall to the bottom floor.");
    for(int i=0;i<100;++i)advanceLegacyPlayer(dt);
    require(player.deepFloorTimer>=0 && player.position.y<0,"Player returned before two seconds on the bottom floor.");
    for(int i=0;i<25 && player.deepFloorTimer>=0;++i)advanceLegacyPlayer(dt);
    require(player.deepFloorTimer<0 && (player.position-PhVec3(-1.4841f,watergun::eyeHeight,5.5152f)).magnitude()<.01f,"Player did not return to the start after two seconds.");
    player.reset(physics.rabbit);player.position=PhVec3(-1.4841f,watergun::eyeHeight,5.5152f);player.yaw=0;player.forward=true;legacyFly=false;
    for(int i=0;i<240;++i)advanceLegacyPlayer(dt);
    require(player.position.z> -7.8f && fabsf(player.position.y-watergun::eyeHeight)<.05f,"FPS player crossed original north wall or floor.");player.clear();
    physics.mode(saved.exact,saved.threads);physics.reset(saved.capacity,saved.scene);settings=saved;
    if(logFile){fprintf(logFile,"Legacy test passed: 111 dominoes, 61 wooden props, 37 convex goblet fragments; actual domino contacts (%u moved), goblet impact, green sphere, 2 CPU curtains / authored pins / %.3fm deformation, 300-step rigid/cloth/SPH mixed-ammo Off/background Exact parity, FPS room collision.\n",moved,motion);fflush(logFile);}
}
