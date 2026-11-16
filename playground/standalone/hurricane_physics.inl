// Hurricane island, reached from the open south side of the zero-G chamber.
void buildHurricane(){
    using K=shooter::BodyKind;
    // PhysX collision surfaces also provide the walking floor.
    demoBox({36,-.25f,24},{3,.25f,5},K::ZeroShell,3);
    for(const auto& b:extraRails){
        if(openfloor::opensRail(b)){EditedBox pieces[2];int n=openfloor::splitRail(b,pieces);for(int i=0;i<n;++i)demoBox(pieces[i].center,pieces[i].half,K::DemoFrame,3);}
        else if(waterfall::opensRail(b)){EditedBox pieces[2];int n=waterfall::splitRail(b,pieces);for(int i=0;i<n;++i)demoBox(pieces[i].center,pieces[i].half,K::DemoFrame,3);}
        else demoBox(b.center,b.half,K::DemoFrame,3);}
    PhMaterialDesc floorMaterial;floorMaterial.staticFriction=4.f;floorMaterial.dynamicFriction=4.f;floorMaterial.frictionCombineMode=PH_CM_MAX;
    PhMaterial* rough=scene->createMaterial(floorMaterial);require(rough!=nullptr,"Cannot create hurricane floor material.");
    demoBox({36,-.4f,51},{22,.4f,22},K::ZeroShell,3,false,false,0,rough->getMaterialIndex());
    // Blocky ruins and loose blocks, placed clear of the bridge.
    for(int i=0;i<9;++i){float x=17.f+float(i%3)*3.1f,z=35.f+float(i/3)*3.1f;
        demoBox({x,1.5f,z},{1.35f,1.5f,1.35f},K::ZeroShell,3);}
    for(const auto& b:extraRuins)demoBox(b.center,b.half,K::ZeroShell,3);
    for(int i=0;i<18;++i){float a=float(i)*2.39996f,r=7.f+float(i%4)*1.5f;
        demoBox({36+cosf(a)*r,.55f+float(i%3)*1.05f,51+sinf(a)*r},{.48f,.48f,.48f},K::Block,3,true);}
}
PhVec3 hurricaneImpulse(PhVec3 p){
    PhVec3 radial(p.x-36,0,p.z-51);float r=radial.magnitude();
    if(r>16 || p.y<-.5f || p.y>30)return PhVec3(0,0,0);
    PhVec3 outward=r>.05f?radial/r:PhVec3(1,0,0),tangent(-outward.z,0,outward.x);
    float strength=std::clamp((16-r)/5.f,0.f,1.f)*std::clamp((30-p.y)/6.f,0.f,1.f);
    // A widening core pulls inward near the ground and ejects objects aloft.
    float core=2.f+p.y*.32f,offset=core-r;
    float radialAccel=std::clamp(offset*(offset<0?4.f:2.f),-24.f,7.f);
    return (tangent*15.f+outward*radialAccel+PhVec3(0,25.f,0))*(strength*dt);
}
// PhysX 2's fluid friction is global, so apply extra tangential drag only to
// particles touching this floor while leaving airborne storm water unaffected.
PhVec3 hurricaneFloorFriction(const Particle& p){
    if(!(p.flags&PH_FP_COLLISION_WITH_STATIC) || p.position.x<14.f || p.position.x>58.f || p.position.z<29.f || p.position.z>73.f || p.position.y<-.12f || p.position.y>.45f)return PhVec3(0,0,0);
    const float drag=1-keepPerStep(.30f);return PhVec3(-p.velocity.x*drag,0,-p.velocity.z*drag);
}
void stepHurricane(){
    for(auto& b:boxes)if(b.dynamic && !b.paddle && !b.actor->readBodyFlag(PH_BF_KINEMATIC)){
        // Authored props stay parked until a contact or weapon disturbs them.
        if(b.actor->isSleeping() || b.actor->getLinearVelocity().magnitudeSquared()<1e-8f)continue;
        PhVec3 impulse=hurricaneImpulse(b.actor->getGlobalPosition());
        if(impulse.magnitudeSquared()>0){b.actor->wakeUp();b.actor->addForce(impulse,PH_VELOCITY_CHANGE);}}
    if(stepNumber%8==0)wakeWaterNear({36,5,51},19,PhVec3(0,0,0),256);
    if(!fluid || !count)return;
    if(stormBatches.size()>=4)stormBatches.pop_front();stormBatches.emplace_back();auto& batch=stormBatches.back();
    // Storm and floor friction stay inside x 14..58, z 29..73; the current only acts in the valley's water.
    for(PhU32 i=0;i<count;++i){const PhVec3& q=particles[i].position;if(!(q.x>=14.f && q.x<=58.f && q.z>=29.f && q.z<=73.f) && !waterfall::inRiver(q) && !waterfall::inStream(q) && !waterfall::inPool(q))continue;
        PhVec3 impulse=hurricaneImpulse(particles[i].position)+hurricaneFloorFriction(particles[i])+waterfallCurrent(particles[i]);if(impulse.magnitudeSquared()>0){batch.ids.push_back(particles[i].id);batch.values.push_back(impulse);}}
    if(batch.ids.empty())return;
    PhParticleUpdateData update;update.forceMode=PH_VELOCITY_CHANGE;update.numUpdates=PhU32(batch.ids.size());
    update.bufferId=batch.ids.data();update.bufferIdByteStride=sizeof(PhU32);update.bufferForce=&batch.values[0].x;update.bufferForceByteStride=sizeof(PhVec3);fluid->updateParticles(update);
}
