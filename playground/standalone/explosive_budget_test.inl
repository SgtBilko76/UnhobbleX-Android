void explosiveBudgetTest(){
    if(!physics.rabbitAvailable)return;
    for(int level=0;level<4;++level){
        physics.mode(level!=0,4);physics.executionLevel=level;physics.reset(6000,SceneKind::Rabbit,true,true);
        require(physics.transientLimit()==(level==3?6000u:level==2?900u:1800u),"Explosive transient budget incorrect.");
        physics.box({40,3,0},{.5f,2,2});watergun::Shot shot;shot.firing=true;shot.ammo=watergun::Ammo::Explosive;shot.origin=PhVec3(35,3,0);shot.direction=PhVec3(1,0,0);
        physics.combatStep(shot);unsigned count=physics.rockCount();
        require(count==(level==3?80u:24u),"Explosive shot did not produce the expected fragment count.");
        for(const auto& r:physics.debrisRocks)require(r.life>=12.f && r.life<=18.f,"Explosive debris lifetime is too short.");
        physics.maintainWater();for(const auto& r:physics.debrisRocks)require(r.life>=12.f,"Mode maintenance shortened explosive debris lifetime.");
    }
    physics.executionLevel=3;physics.reset(6000,SceneKind::Rabbit,true,true);
    for(unsigned i=0;i<910;++i)physics.spawnBody({40.f+float(i%20),20.f+float(i/20),0},{.05f,.05f,.05f},shooter::BodyKind::Debris,{0,0,0},15);
    physics.executionLevel=2;unsigned before=physics.transientCount();
    physics.spawnBody({40,30,0},{.1f,.1f,.1f},shooter::BodyKind::Debris,{0,0,0},15);
    require(physics.transientCount()==before && physics.boxes.back().kind==shooter::BodyKind::Debris,"New debris stalled after switching to a smaller budget.");
    watergun::Shot ball;ball.firing=true;ball.ammo=watergun::Ammo::Ball;ball.origin=PhVec3(40,30,0);physics.combatStep(ball);
    require(physics.transientCount()==before && physics.boxes.back().kind==shooter::BodyKind::Ball,"Ball shot stalled after switching to a smaller budget.");
    watergun::Shot grenade;grenade.throwGrenade=true;grenade.origin=PhVec3(40,30,0);physics.combatStep(grenade);
    require(physics.transientCount()==before && std::any_of(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Grenade;}),"Grenade stalled after switching to a smaller budget.");
    physics.executionLevel=1;physics.reset(6000,SceneKind::Rabbit,true,true);
    ball.origin=PhVec3(40,20,0);ball.direction=PhVec3(0,0,-1);
    for(int i=0;i<200;++i){physics.ballCooldown=0;physics.combatStep(ball);
        require(physics.boxes.back().kind==shooter::BodyKind::Ball && physics.boxes.back().explosiveBall==((i+1)%10==0),"Explosive ball did not occur on every tenth ball.");}
    unsigned armed=unsigned(std::count_if(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Ball && b.explosiveBall;}));
    require(armed==20,"Two hundred balls did not include exactly twenty explosive balls.");
    physics.reset(6000,SceneKind::Rabbit,true,true);
    physics.ballSequence=9;
    physics.combatStep(ball);auto explosive=std::find_if(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.explosiveBall;});
    require(explosive!=physics.boxes.end(),"Could not launch an explosive ball.");PhActor* explosiveActor=explosive->actor;
    physics.box({44,20,0},{.25f,.25f,.25f},true);PhActor* blastProbe=physics.boxes.back().actor;
    for(int i=0;i<295;++i)physics.combatStep({});
    require(std::any_of(physics.boxes.begin(),physics.boxes.end(),[&](const Box& b){return b.actor==explosiveActor;}) && physics.effects.empty(),"Explosive ball detonated before five seconds.");
    for(int i=0;i<10 && physics.effects.empty();++i)physics.combatStep({});
    require(std::none_of(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.explosiveBall;}) &&
        !physics.effects.empty() && physics.effects.back().kind==shooter::EffectKind::Explosion && fabsf(physics.effects.back().radius-7.6f)<.01f,
        "Explosive ball did not produce the larger blast after five seconds.");
    physics.step(false);require(blastProbe->getLinearVelocity().magnitudeSquared()>0,"Explosive ball blast did not move a nearby rigid body.");
    physics.reset(6000,SceneKind::Rabbit,true,true);
    physics.ballSequence=9;
    physics.combatStep(ball);auto held=std::find_if(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.explosiveBall;});
    require(held!=physics.boxes.end(),"Could not launch held explosive ball.");held->vacuumStored=true;held->life=dt*.5f;
    watergun::Shot owner;owner.playerPresent=true;owner.eye=PhVec3(70,20,0);physics.combatStep(owner);
    require(!physics.effects.empty() && (physics.effects.back().position-owner.eye).magnitude()<.01f,"Stored explosive ball did not detonate at its owner.");
    if(logFile){fprintf(logFile,"Explosive budget test passed: 24 fragments and tripled budgets in modes 1-3; Max remains 80 fragments.\n");fflush(logFile);}
}
