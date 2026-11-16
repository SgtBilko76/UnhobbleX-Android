void hurricaneFloorTest(){
    Settings saved=settings;physics.mode(false,1);physics.executionLevel=1;physics.reset(6000,SceneKind::Legacy,true,true);
    auto floor=std::find_if(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.demo==3 && b.kind==shooter::BodyKind::ZeroShell && b.half.x==22.f && b.half.z==22.f;});
    require(floor!=physics.boxes.end(),"Hurricane floor is missing.");PhMaterialIndex index=floor->actor->getShapes()[0]->getMaterial();
    PhMaterial* material=physics.scene->getMaterialFromIndex(index);require(material && material->getDynamicFriction()>=4.f && index!=0,"Hurricane floor lacks its high-friction rigid material.");
    physics.box({90,-.25f,90},{8,.25f,8});std::array<Particle,2> drops{};
    drops[0].position=PhVec3(18,.23f,30);drops[1].position=PhVec3(90,.23f,90);for(auto& p:drops)p.velocity=PhVec3(4,0,0);
    require(physics.addWater(drops.data(),2)==2,"Could not seed floor friction test.");uint64_t rough=physics.waterBirth[physics.createdIds[0]],normal=physics.waterBirth[physics.createdIds[1]];
    for(int i=0;i<40;++i)physics.step(false);
    require(physics.water.count(rough) && physics.water.count(normal),"Floor test droplets were lost.");
    float slow=fabsf(physics.water.at(rough).particle.velocity.x),fast=fabsf(physics.water.at(normal).particle.velocity.x);
    require(slow<fast*.5f && fast>.2f,"Hurricane floor did not slow contacting water more than ordinary ground.");
    if(logFile){fprintf(logFile,"Hurricane floor friction passed: water %.3f vs ordinary floor %.3f, high-friction rigid material.\n",slow,fast);fflush(logFile);}
    physics.mode(saved.exact,saved.threads);physics.executionLevel=saved.level;physics.reset(saved.capacity,saved.scene);settings=saved;
}
