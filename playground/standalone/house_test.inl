void houseTest(){
    Settings saved=settings;selectExecutionLevel(1);physics.reset(12000,SceneKind::Legacy,true,true);
    require(glass::panels().size()==22 && physics.houseWater.empty() && !physics.houseTankAwake && !physics.count,"Glass house tank did not start empty.");
    std::vector<std::pair<PhActor*,PhVec3>> parked;
    for(const auto& b:physics.boxes)if(b.dynamic && !b.actor->readBodyFlag(PH_BF_KINEMATIC)){
        parked.push_back({b.actor,b.actor->getGlobalPosition()});}
    for(const auto& c:physics.curtains)require(c->cloth->isSleeping(),"A curtain started awake.");
    for(int i=0;i<120;++i)physics.step(false);
    for(const auto& p:parked)if((p.first->getGlobalPosition()-p.second).magnitudeSquared()>=1e-7f || !p.first->isSleeping()){
        if(logFile){auto q=p.first->getGlobalPosition();fprintf(logFile,"Idle probe start %.3f %.3f %.3f end %.3f %.3f %.3f sleeping %d.\n",p.second.x,p.second.y,p.second.z,q.x,q.y,q.z,int(p.first->isSleeping()));fflush(logFile);}require(false,"Idle scenery woke or drifted without interaction.");}
    require(!physics.brokenGlass && !physics.houseWaterCursor && !physics.count,"Idle glass fractured or sealed water woke without a breach.");
    physics.spawnBody(demos::center(demos::Tank)+PhVec3(6.9f,3,3.2f),{.15f,.15f,.15f},shooter::BodyKind::Debris,{-4,0,0},4);
    for(int i=0;i<25;++i)physics.step(false);require(!physics.brokenGlass,"A weak impact shattered the tougher panes.");
    physics.shatterGlass(glass::houseFirst,glass::pose(glass::houseFirst).t,{4,0,0});
    for(int i=0;i<20;++i)physics.step(false);require(!physics.houseTankAwake && !physics.houseWaterCursor && !physics.count,"Breaking the house alone activated the sealed tank.");
    physics.shatterGlass(glass::tankFirst,glass::pose(glass::tankFirst).t,{4,0,0});
    physics.step(false);require(!physics.houseTankAwake && !physics.houseWaterCursor && !physics.count,"Empty tank released water after a breach.");
    for(int i=0;i<80;++i)physics.step(false);require(physics.houseWater.empty() && physics.water.empty(),"Empty tank created water after a breach.");
    unsigned tankBit=1u<<glass::tankFirst;require((physics.brokenGlass&tankBit)!=0,"Tank breach mask was lost.");
    for(unsigned panel=glass::houseFirst;panel<glass::paneCount;++panel)physics.shatterGlass(panel,glass::pose(panel).t,{0,1,0});
    unsigned houseMask=((1u<<glass::paneCount)-1u)&~15u;require((physics.brokenGlass&houseMask)==houseMask,"A house wall, roof, floor or inner tank panel was not shatterable.");
    settings=saved;selectExecutionLevel(saved.level);physics.reset(saved.capacity,saved.scene);renderState.capture(true);
    if(logFile){fprintf(logFile,"House checks passed: all authored rigid/cloth scenery asleep and motionless for 120 steps; tougher impact threshold; 14 shatterable house panels and 4 inner tank walls; empty tank remains dry after a breach.\n");fflush(logFile);}
}
