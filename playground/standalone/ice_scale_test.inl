void iceScaleTest(){
    if(!physics.rabbitAvailable)return;physics.mode(false,1);physics.reset(6000,SceneKind::Rabbit,true,true);
    std::vector<Particle> water;for(int y=0;y<2;++y)for(int z=0;z<31;++z)for(int x=0;x<31;++x){Particle p{};p.position=PhVec3(30+(x-15)*.14f,3+y*.14f,(z-15)*.14f);water.push_back(p);}
    require(physics.addWater(water.data(),unsigned(water.size()))==water.size(),"Could not seed large ice sheet.");physics.step(false);physics.gameplayStep=24;
    watergun::Shot shot;shot.firing=true;shot.ammo=watergun::Ammo::Ice;shot.origin=PhVec3(30,25,0);shot.direction=PhVec3(0,-1,0);
    for(int i=0;i<3;++i)physics.freezeWater(shot);auto found=std::find_if(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Ice && b.ice;});
    if(logFile){fprintf(logFile,"Sheet probe: water %u ice %d samples %u half %.2f %.2f.\n",physics.count,found!=physics.boxes.end(),found!=physics.boxes.end()?unsigned(found->ice->waterOffsets.size()):0u,found!=physics.boxes.end()?found->half.x:0.f,found!=physics.boxes.end()?found->half.z:0.f);fflush(logFile);}
    require(found!=physics.boxes.end() && found->ice->waterOffsets.size()>=1000 && found->half.x>1.5f && found->half.z>1.5f,"Long-range large ice sheet was not formed.");
    // Deliberately overlap a solid with the newly created hull to exercise solver stabilization.
    PhActor* sheet=found->actor;physics.box(sheet->getGlobalPosition(),{.3f,.3f,.3f});PhVec3 previous=sheet->getGlobalPosition();
    for(int i=0;i<120;++i){physics.step(false);PhVec3 position=sheet->getGlobalPosition();float speed=sheet->getLinearVelocity().magnitude();require((i>=80 || (position-previous).magnitude()<.14f) && speed<(i<80?6.01f:12.f),"New ice was launched by an overlapping obstacle.");previous=position;}
    require(!physics.iceSparks.empty(),"Ice gun did not emit spark particles.");
    physics.iceSparks.clear();physics.box({50,0,0},{2,.2f,2});IceSpark spark;spark.position=PhVec3(50,1,0);spark.velocity=PhVec3(0,-20,0);physics.iceSparks.push_back(spark);
    for(int i=0;i<4;++i)physics.advanceIceSparks();require(physics.iceSparks.size()==1 && physics.iceSparks[0].velocity.y>0,"Ice spark did not bounce off a collision shape.");
    for(int i=0;i<120;++i)physics.advanceIceSparks();require(physics.iceSparks.empty(),"Ice sparks did not expire after two seconds.");
    if(logFile){fprintf(logFile,"Ice scale test passed: long-range 1000+ particle sheet, visible sparks, simple collision bounce, two-second lifetime.\n");fflush(logFile);}
}
