// Approximate cone field and bounded inventory for the fifth gun mode. All
// state changes occur between completed SDK steps on the simulation thread.
PhVec3 vacuumGunImpulse(PhVec3 position,const watergun::Shot& shot,bool blow){
    PhVec3 offset=position-shot.origin;float along=offset.dot(shot.direction),range=20.f*sqrtf(std::clamp(shot.strength,.5f,2.f));
    if(along<-.4f || along>range)return PhVec3(0,0,0);
    PhVec3 radial=offset-shot.direction*along;float radius=1.f+std::max(0.f,along)*.23f,dist=radial.magnitude();if(dist>radius)return PhVec3(0,0,0);
    float falloff=(1.f-.6f*std::max(0.f,along)/range)*(1.f-.55f*dist/radius),power=35.f*dt*shot.strength*falloff*(blow?3.f:1.f);
    if(blow){PhVec3 d=shot.direction;if(dist>.01f)d+=radial*(.25f/dist);d.normalize();return d*power;}
    PhVec3 d=shot.origin-position;if(d.magnitudeSquared()<1e-8f)return PhVec3(0,0,0);d.normalize();return d*power;
}
bool vacuumCrossesNozzle(PhVec3 p,PhVec3 velocity,PhVec3 nozzle,float radius){
    PhVec3 segment=velocity*dt,offset=nozzle-p;float length=segment.magnitudeSquared();
    float t=length>1e-10f?std::clamp(offset.dot(segment)/length,0.f,1.f):0.f;
    return (p+segment*t-nozzle).magnitudeSquared()<=radius*radius;
}
float vacuumVisualScale(float distance,float captureRadius){return std::clamp(.05f+.95f*(distance-captureRadius)/4.f,.05f,1.f);}
void wakeBlowerWater(const watergun::Shot& shot){
    if(!asleepCount)return;std::array<Particle,256> batch{};std::array<uint64_t,256> tokens{};unsigned n=0;
    for(const auto& entry:water){const auto& r=entry.second;if(!r.asleep || r.vacuumStored || r.representative)continue;
        PhVec3 impulse=vacuumGunImpulse(r.particle.position,shot,true);if(impulse.magnitudeSquared()<1e-10f)continue;
        batch[n]=r.particle;batch[n].velocity+=impulse;tokens[n++]=entry.first;if(n==batch.size())break;}
    if(n)addWater(batch.data(),n,tokens.data());
}
void vacuumGun(const watergun::Shot& shot){
    if(shot.ammo!=watergun::Ammo::Vacuum || (!shot.firing && !shot.blowing))return;
    bool blow=shot.blowing;unsigned held=0;for(const auto& b:boxes)held+=b.vacuumStored?1u:0u;
    if(!blow){
        wakeWaterNear(shot.origin+shot.direction*7.f,10.f,PhVec3(0,0,0),128);
    }else wakeBlowerWater(shot);
    if(activeScene==SceneKind::Legacy)wakeGoblet(shot.origin+shot.direction*4.f,5.f);
    unsigned emittedBodies=0;
    for(auto& b:boxes){
        if(b.vacuumStored){
            if(!blow || emittedBodies>=4)continue;
            PhVec3 spawn=shot.origin+shot.direction*(1.4f+std::min(3.f,b.half.magnitude()));
            b.actor->setGlobalPosition(spawn);b.actor->clearBodyFlag(PH_BF_KINEMATIC);
            if(!b.vacuumHadCollisionDisabled)b.actor->clearActorFlag(PH_AF_DISABLE_COLLISION);
            if(!b.vacuumHadFluidCollisionDisabled)b.actor->clearActorFlag(PH_AF_FLUID_DISABLE_COLLISION);
            b.actor->wakeUp();b.actor->setLinearVelocity(shot.direction*(48.f*shot.strength));b.icePrevious=spawn;b.vacuumStored=false;b.vacuumScale=.05f;b.vacuumReleaseOrigin=shot.origin;b.vacuumReleaseAge=0;++emittedBodies;continue;
        }
        if(!b.dynamic || b.paddle || b.actor->readBodyFlag(PH_BF_KINEMATIC))continue;
        PhVec3 p=b.actor->getGlobalPosition();float captureRadius=1.3f+std::min(1.5f,b.half.magnitude());
        bool capture=!blow && held<64 && vacuumCrossesNozzle(p,b.actor->getLinearVelocity(),shot.origin,captureRadius);
        PhVec3 impulse=vacuumGunImpulse(p,shot,blow);if(!capture && impulse.magnitudeSquared()<1e-10f)continue;
        if(capture){
            if(b.explosiveBall)b.home=p;
            b.vacuumHadCollisionDisabled=b.actor->readActorFlag(PH_AF_DISABLE_COLLISION);
            b.vacuumHadFluidCollisionDisabled=b.actor->readActorFlag(PH_AF_FLUID_DISABLE_COLLISION);
            b.actor->raiseActorFlag(PH_AF_DISABLE_COLLISION);b.actor->raiseActorFlag(PH_AF_FLUID_DISABLE_COLLISION);
            b.actor->raiseBodyFlag(PH_BF_KINEMATIC);b.actor->setGlobalPosition({0,-1000,0});b.vacuumStored=true;++held;
        }else{if(!blow && held>=64)continue;if(!blow){b.vacuumScale=vacuumVisualScale((p-shot.origin).magnitude(),captureRadius);b.vacuumReleaseAge=-1;}
            if(!blow && !(activeScene==SceneKind::Legacy && zerog::inside(p)))impulse.y+=worldGravity*dt;
            b.actor->wakeUp();b.actor->addForce(impulse,PH_VELOCITY_CHANGE,true);}
    }
    // Rocks are pushed by the same field; they scatter rather than being stored.
    for(auto& r:debrisRocks){if(r.life<=0)continue;PhVec3 impulse=vacuumGunImpulse(r.position,shot,blow);if(impulse.magnitudeSquared()<1e-10f)continue;
        if(!blow && !(activeScene==SceneKind::Legacy && zerog::inside(r.position)))impulse.y+=worldGravity*dt;kickRock(r,impulse);}
    unsigned released=0;if(blow && vacuumStoredWater){uint32_t spraySeed=stepNumber*747796405u+0x4f81u;
        for(auto& entry:water){auto& r=entry.second;if(!r.vacuumStored)continue;
            r.vacuumStored=false;r.releasePending=true;r.deepFloorHit=-1;
            PhVec3 spread((shooter::random(spraySeed)-.5f)*.35f,(shooter::random(spraySeed)-.5f)*.35f,(shooter::random(spraySeed)-.5f)*.35f);
            r.particle.position=shot.origin+shot.direction*1.2f+spread;r.particle.velocity=shot.direction*(54.f*shot.strength)+spread*2.f;r.particle.visualScale=.05f;
            r.vacuumReleaseVisual=true;r.vacuumReleaseOrigin=shot.origin;
            --vacuumStoredWater;mayHaveReleasedWater=true;if(++released==128)break;}
        wakeReleasedWater();
    }
    if(emittedBodies || released){++combat.blowBursts;combat.blowStrength=shot.strength;}
    if(forceBatches.size()>=16)forceBatches.pop_front();forceBatches.emplace_back();auto& batch=forceBatches.back();std::vector<PhU32> captured;
    for(PhU32 i=0;i<count;++i){const Particle& p=particles[i];if(p.id>=waterBirth.size() || !waterBirth[p.id])continue;
        bool capture=!blow && vacuumStoredWater<4096 && vacuumCrossesNozzle(p.position,p.velocity,shot.origin,1.6f);
        PhVec3 impulse=vacuumGunImpulse(p.position,shot,blow);if(!capture && impulse.magnitudeSquared()<1e-10f)continue;
        if(capture){
            auto& r=water.at(waterBirth[p.id]);r.particle=p;r.particle.frost=r.frost;r.asleep=true;r.vacuumStored=true;r.releasePending=false;r.deepFloorHit=-1;
            noteAsleep(waterBirth[p.id],r);captured.push_back(p.id);waterBirth[p.id]=0;waterQuiet[p.id]=0;++vacuumStoredWater;
        }else{if(!blow && vacuumStoredWater>=4096)continue;if(!blow){vacuumTouched[p.id]=stepNumber+1;vacuumParticleScale[p.id]=vacuumVisualScale((p.position-shot.origin).magnitude(),1.6f);}
            if(!blow && !(activeScene==SceneKind::Legacy && zerog::inside(p.position)))impulse.y+=worldGravity*dt;
            batch.ids.push_back(p.id);batch.values.push_back(impulse);}}
    if(!batch.ids.empty()){PhParticleUpdateData update;update.forceMode=PH_VELOCITY_CHANGE;update.numUpdates=PhU32(batch.ids.size());
        update.bufferId=batch.ids.data();update.bufferIdByteStride=sizeof(PhU32);update.bufferForce=&batch.values[0].x;update.bufferForceByteStride=sizeof(PhVec3);fluid->updateParticles(update);}
    deleteWater(std::move(captured));
    for(auto& c:curtains)for(unsigned i=0;i<c->count;++i){PhVec3 impulse=vacuumGunImpulse(c->positions[i],shot,blow);if(impulse.magnitudeSquared()>0){if(!blow)impulse.y+=worldGravity*dt;c->cloth->addForceAtVertex(impulse,i,PH_VELOCITY_CHANGE);}}
    for(auto& p:iceSparks){PhVec3 impulse=vacuumGunImpulse(p.position,shot,blow);if(!blow && impulse.magnitudeSquared()>0)impulse.y+=worldGravity*.35f*dt;p.velocity+=impulse;}
}
