void openFloorTest(){
    Settings saved=settings;physics.mode(false,settings.threads);physics.reset(12000,SceneKind::Legacy,true,true);
    unsigned rabbits=0,covers=0,targets=0,floors=0;int rabbitIndex=-1;
    for(size_t i=0;i<physics.boxes.size();++i){const auto& b=physics.boxes[i];
        if(b.kind==shooter::BodyKind::OpenFloor)++floors;
        if(b.kind==shooter::BodyKind::DemoRabbit){++rabbits;if((b.actor->getGlobalPosition()-openfloor::rabbitBase()).magnitude()<.01f)rabbitIndex=int(i);}
        if(b.kind==shooter::BodyKind::Cover && b.demo<0)++covers;if(b.kind==shooter::BodyKind::Target)++targets;}
    require(floors==1 && rabbits==2 && rabbitIndex>=0 && covers==6 && targets==6,"Open-floor area is missing its floor, rabbit or six-target range.");
    // The same rabbit mesh, so its weapon ray works at the new position.
    PhVec3 centroid(0,0,0);for(const auto& v:physics.rabbit.vertices)centroid+=v;centroid/=float(physics.rabbit.vertices.size());
    PhVec3 aim=openfloor::rabbitBase()+centroid,hit;int index=-1;
    require(physics.trace(aim+PhVec3(10,0,0),PhVec3(-1,0,0),hit,index) && index==rabbitIndex,"A ray did not hit the open-floor rabbit.");
    // Walk from the Hurricane island east over the bridge, through the opened rail.
    renderState.capture(true);
    player.reset(physics.rabbit);player.position=PhVec3(50,watergun::eyeHeight,openfloor::bridgeZ);player.yaw=1.5707963f;player.forward=true;legacyFly=false;
    for(int i=0;i<420;++i)advanceLegacyPlayer(dt);
    require(player.position.x>openfloor::west()+8 && fabsf(player.position.y-watergun::eyeHeight)<.05f && fabsf(player.position.z-openfloor::bridgeZ)<2.5f,"Player could not walk from the Hurricane island to the open floor.");
    // The rabbit and a cover block are solid to the walking player: it slides round them, never through.
    auto closest=[&](PhVec3 from,PhVec3 target,float yaw){player.position=PhVec3(from.x,watergun::eyeHeight,from.z);player.vertical=0;player.yaw=yaw;player.forward=true;float nearest=1e9f;
        for(int i=0;i<300;++i){advanceLegacyPlayer(dt);PhVec3 d=player.position-target;d.y=0;nearest=std::min(nearest,d.magnitude());}return nearest;};
    float rabbitGap=closest(PhVec3(aim.x-6,0,aim.z),aim,1.5707963f);
    require(rabbitGap>.8f,"The player walked through the open-floor rabbit.");
    PhVec3 cover=openfloor::rabbitBase()+openfloor::targetHomes()[1];
    float coverGap=closest(PhVec3(cover.x+6,0,cover.z),cover,-1.5707963f);
    require(coverGap>.85f,"The player walked through a target's cover block.");
    player.clear();
    // Explosive hit on a target: it is destroyed and respawns, like the Rabbit scene range.
    watergun::Shot shot;shot.firing=true;shot.ammo=watergun::Ammo::Explosive;shot.origin=PhVec3(cover.x,1.45f,cover.z+6);shot.direction=PhVec3(0,0,-1);
    unsigned before=targets;for(int i=0;i<40;++i)physics.step(false,shot);
    unsigned now=0;for(const auto& b:physics.boxes)now+=b.kind==shooter::BodyKind::Target;
    require(physics.combat.destroyed>0 || now<before,"A shot did not destroy an open-floor target.");
    physics.mode(saved.exact,saved.threads);physics.reset(saved.capacity,saved.scene);settings=saved;
    if(logFile){fprintf(logFile,"Open floor test passed: floor, second rabbit, %u covers / %u targets, ray hit, walked from the Hurricane island over the bridge, rabbit and cover solid, target destroyed.\n",covers,before);fflush(logFile);}
}
