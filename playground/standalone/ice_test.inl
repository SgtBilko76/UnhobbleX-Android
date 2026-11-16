void iceGunTest(){
    physics.mode(false,1);physics.reset(6000,SceneKind::Tank,true,true);
    {Particle drop{};drop.position=PhVec3(50,5,0);require(physics.addWater(&drop,1)==1,"Could not seed isolated water droplet.");PhU32 dropId=physics.createdIds[0];physics.step(false);physics.gameplayStep=24;size_t beforeSmall=physics.water.size();
        watergun::Shot smallShot;smallShot.firing=true;smallShot.ammo=watergun::Ammo::Ice;smallShot.origin=physics.water.at(physics.waterBirth[dropId]).particle.position+PhVec3(0,2,0);smallShot.direction=PhVec3(0,-1,0);
        for(int i=1;i<=3;++i){physics.gameplayStep=8*i;physics.freezeWater(smallShot);}auto tiny=std::find_if(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Ice && b.ice;});
        require(tiny!=physics.boxes.end() && tiny->ice->waterOffsets.size()==1 && physics.water.size()+1==beforeSmall,"A single isolated water droplet did not become ice.");
        tiny->iceAge=shooter::iceDuration;physics.meltIce();require(physics.water.size()==beforeSmall && std::none_of(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Ice;}),"A single frozen droplet did not melt back into water.");}
    physics.reset(6000,SceneKind::Tank,true,true);
    std::array<Particle,32> water{};for(unsigned i=0;i<water.size();++i){water[i].position=PhVec3(12+float(i%4)*.1f,3+float((i/4)%4)*.1f,float(i/16)*.1f);}
    require(physics.addWater(water.data(),unsigned(water.size()))==water.size(),"Ice test could not create water.");
    physics.step(false);physics.gameplayStep=24;
    watergun::Shot shot;shot.firing=true;shot.ammo=watergun::Ammo::Ice;shot.origin=PhVec3(12.15f,5,.05f);shot.direction=PhVec3(0,-1,0);
    auto before=physics.water.size();physics.freezeWater(shot);require(physics.water.size()==before && std::any_of(physics.water.begin(),physics.water.end(),[](const auto& e){return e.second.frost>.3f;}),"Water did not visibly chill before freezing.");physics.freezeWater(shot);physics.freezeWater(shot);physics.step(false);
    auto ice=std::find_if(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Ice;});
    require(ice!=physics.boxes.end() && ice->dynamic && ice->ice && ice->ice->collision && ice->ice->triangles.size()>=12 && before-physics.water.size()>=24,"Ice gun did not convert water into a dynamic chunk.");
    // Shared triangle edges must pair up: the generated surface has no open boundary.
    using Key=std::array<int,3>;std::map<std::pair<Key,Key>,unsigned> edges;
    auto key=[](PhVec3 v){return Key{int(lroundf(v.x*10000)),int(lroundf(v.y*10000)),int(lroundf(v.z*10000))};};
    const auto& mesh=ice->ice->triangles;for(size_t i=0;i+2<mesh.size();i+=3)for(int j=0;j<3;++j){Key a=key(mesh[i+j]),b=key(mesh[i+(j+1)%3]);if(b<a)std::swap(a,b);++edges[{a,b}];}
    for(const auto& edge:edges)require(edge.second==2,"Frozen particle surface has an open or non-manifold edge.");
    require(ice->actor->getNbShapes()==1 && ice->actor->getShapes()[0]->getType()==PH_SHAPE_CONVEX,"Ice lacks its physical convex collider.");
    // Explosive shots split the actual physical body without losing its saved water.
    PhVec3 point=ice->actor->getGlobalPosition();size_t frozen=ice->ice->waterOffsets.size(),beforeMelt=physics.water.size();
    watergun::Shot bullet;bullet.firing=true;bullet.ammo=watergun::Ammo::Explosive;bullet.origin=point+PhVec3(0,2,0);bullet.direction=PhVec3(0,-1,0);physics.combatStep(bullet);
    auto chunks=[&](){return std::count_if(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Ice;});};
    auto saved=[&](){size_t n=0;for(const auto& b:physics.boxes)if(b.kind==shooter::BodyKind::Ice && b.ice)n+=b.ice->waterOffsets.size();return n;};
    require(chunks()==2 && saved()==frozen,"Explosive hit did not split ice while preserving water.");
    auto child=std::find_if(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Ice;});physics.splitIce(child->actor);
    require(chunks()==3 && saved()==frozen,"Repeated hits did not split ice into smaller pieces.");
    std::vector<std::shared_ptr<IceMesh>> originalSurfaces;for(auto& b:physics.boxes)if(b.kind==shooter::BodyKind::Ice){b.iceAge=9.f;originalSurfaces.push_back(b.ice);}
    for(int i=0;i<59;++i)physics.meltIce();require(chunks()==3 && saved()==frozen,"Ice melted before ten seconds.");
    for(int i=0;i<90;++i)physics.meltIce();require(chunks()==3 && saved()>0 && saved()<frozen && physics.water.size()==beforeMelt+frozen-saved(),"Surface melt did not progressively restore water after ten seconds.");
    bool surfaceUpdated=false;for(const auto& b:physics.boxes)if(b.kind==shooter::BodyKind::Ice && std::find(originalSurfaces.begin(),originalSurfaces.end(),b.ice)==originalSurfaces.end())surfaceUpdated=true;require(surfaceUpdated,"Melting ice surface did not update.");
    for(int i=0;i<240;++i)physics.meltIce();require(chunks()==0 && physics.water.size()==beforeMelt+frozen,"Ice did not finish melting after fifteen seconds.");
    // A full water pool and Plus-mode throttling must not discard unreturned ice.
    physics.reset(1000,SceneKind::Rabbit,true,true);for(unsigned i=0;i<water.size();++i)water[i].position=PhVec3(30+float(i%4)*.1f,3+float((i/4)%4)*.1f,float(i/16)*.1f);
    require(physics.addWater(water.data(),unsigned(water.size()))==water.size(),"Cannot seed full-pool ice test.");physics.step(false);physics.gameplayStep=24;
    shot.origin=physics.particles[0].position+PhVec3(0,2,0);for(int i=0;i<3;++i)physics.freezeWater(shot);physics.step(false);
    auto fullIce=std::find_if(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Ice;});require(fullIce!=physics.boxes.end(),"Full-pool ice did not freeze.");
    std::vector<Particle> fill(1000);for(unsigned i=0;i<fill.size();++i)fill[i].position=PhVec3(40+float(i%20)*.14f,5+float(i/400)*.14f,float((i/20)%20)*.14f);
    physics.addWater(fill.data(),unsigned(fill.size()));physics.step(false);require(physics.water.size()==physics.waterLimit(),"Could not fill the water pool.");
    fullIce=std::find_if(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Ice;});size_t pending=fullIce->ice->waterOffsets.size();fullIce->iceAge=shooter::iceDuration;physics.executionLevel=2;physics.totalStepMS=20;physics.meltIce();
    fullIce=std::find_if(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Ice;});require(fullIce!=physics.boxes.end() && fullIce->ice->waterOffsets.size()<pending && !fullIce->ice->waterOffsets.empty(),"Throttled melt lost or immediately discarded pending particles.");
    for(int i=0;i<40 && chunks();++i){physics.totalStepMS=20;physics.step(false);}require(chunks()==0 && physics.water.size()<=physics.waterLimit(),"Full-pool melt did not finish within the water budget.");
    physics.reset(6000,SceneKind::Rabbit,true,true);for(unsigned i=0;i<water.size();++i)water[i].position=PhVec3(30+float(i%4)*.1f,3+float((i/4)%4)*.1f,float(i/16)*.1f);
    require(physics.addWater(water.data(),unsigned(water.size()))==water.size(),"Cannot add background ice water.");physics.step(false);physics.gameplayStep=24;
    shot.origin=physics.particles[0].position+PhVec3(0,2,0);physics.freezeWater(shot);physics.freezeWater(shot);simulationWorker.start();simulationWorker.request(false,shot);simulationWorker.wait();simulationWorker.stop();
    require(std::any_of(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Ice && b.ice && !b.ice->triangles.empty();}),"Background physics did not create an ice mesh.");
    if(logFile){fprintf(logFile,"Ice gun test passed: real fluid conversion, physical mesh, explosive splitting, surface-first particle return from ten to fifteen seconds.\n");fflush(logFile);}
}
