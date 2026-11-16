// Included inside Physics: every method runs between completed SDK steps on
// the simulation owner thread. Rendering consumes copied poses/effects only.
unsigned transientLimit()const{return executionLevel==3?6000u:executionLevel==2?900u:1800u;}
unsigned transientCount()const{return unsigned(std::count_if(boxes.begin(),boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Debris || b.kind==shooter::BodyKind::Grenade || b.kind==shooter::BodyKind::Ball;}));}
bool makeTransientRoom(shooter::BodyKind kind){
    if(transientCount()<transientLimit())return true;
    // Keep held objects and live grenade fuses intact. Prefer replacing the
    // oldest debris, then an old ball when spawning a player projectile.
    for(auto candidate:{shooter::BodyKind::Debris,shooter::BodyKind::Ball}){
        if(candidate==shooter::BodyKind::Ball && kind==shooter::BodyKind::Debris)break;
        for(size_t i=0;i<boxes.size();++i)if(!boxes[i].vacuumStored && !boxes[i].explosiveBall && boxes[i].kind==candidate){removeBody(i);return true;}
    }
    return false;
}
void spawnBody(PhVec3 position,PhVec3 half,shooter::BodyKind kind,PhVec3 velocity,float life=0){
    bool transient=kind==shooter::BodyKind::Debris || kind==shooter::BodyKind::Grenade || kind==shooter::BodyKind::Ball;
    if(transient && !makeTransientRoom(kind) && kind==shooter::BodyKind::Debris)return;
    box(position,half,true);auto& body=boxes.back();body.kind=kind;body.life=life;body.home=position;
    if(executionLevel==2 && kind!=shooter::BodyKind::Debris && body.life>0)body.life=std::min(body.life,4.f);
    body.actor->setLinearVelocity(velocity);body.actor->setAngularVelocity({velocity.z*.6f,velocity.x*.4f,velocity.y*.3f});
}
void buildArena(){
    for(PhVec3 home:{PhVec3(-5,1.45f,2),PhVec3(5,1.45f,2),PhVec3(-5,1.45f,-5),PhVec3(5,1.45f,-5),PhVec3(0,1.45f,-8),PhVec3(-8,1.45f,-1)}){
        box(home-PhVec3(0,1.05f,0),{.88f,.4f,.88f});boxes.back().kind=shooter::BodyKind::Cover;
        spawnBody(home,{.65f,.65f,.65f},shooter::BodyKind::Target,{0,0,0});
    }
}
void removeBody(size_t index){auto mesh=boxes[index].ice;scene->releaseActor(*boxes[index].actor);if(mesh && mesh->collision){sdk->releaseConvexMesh(*mesh->collision);mesh->collision=nullptr;}boxes.erase(boxes.begin()+index);}
void debris(PhVec3 position,PhVec3 normal,unsigned amount){
    // Block particles leave the surface they came from: a cone around its outward normal.
    if(executionLevel==3)amount*=10;
    uint32_t randomState=stepNumber*747796405u+combat.shots*2891336453u+combat.destroyed*1777u+1;
    for(unsigned i=0;i<amount;++i){
        PhVec3 direction=normal+PhVec3(shooter::random(randomState)*2-1,shooter::random(randomState)*2-1,shooter::random(randomState)*2-1)*.5f;
        direction.normalize();float size=.055f+shooter::random(randomState)*.10f;
        PhVec3 point=position+direction*.24f;point.y=std::max(.20f,point.y);
        float speed=6+shooter::random(randomState)*11,life=(3+shooter::random(randomState)*1.5f)*4.f;
        spawnRock(point,direction*speed,size,life,randomState);
    }
}
void field(PhVec3 center,float radius,float strength,bool inward){
    wakeWaterNear(center,radius,PhVec3(0,0,0),1024);
    if(activeScene==SceneKind::Legacy)wakeGoblet(center,radius);
    rockField(center,radius,strength,inward);
    for(auto& body:boxes)if(body.dynamic){PhVec3 p=body.actor->getGlobalPosition(),delta=shooter::pull(p,center,radius,strength);
        if(!inward)delta=-delta;
        if(delta.magnitudeSquared()>0){body.actor->addForce(delta,PH_VELOCITY_CHANGE,true);
            if(inward && body.kind==shooter::BodyKind::Target && (p-center).magnitudeSquared()<1.4f)body.health-=dt*55;}}
    if(!count)return;
    // The legacy core can retain update inputs across a fetch. Keep bounded
    // batches alive rather than passing scratch/stack pointers into the SDK.
    if(forceBatches.size()>=16)forceBatches.pop_front();forceBatches.emplace_back();auto& batch=forceBatches.back();
    batch.values.reserve(count);batch.ids.reserve(count);
    for(PhU32 i=0;i<count;++i){PhVec3 delta=shooter::pull(particles[i].position,center,radius,strength);
        if(!inward)delta=-delta;if(delta.magnitudeSquared()<1e-8f)continue;
        batch.ids.push_back(particles[i].id);batch.values.push_back(delta);}
    if(batch.ids.empty())return;
    PhParticleUpdateData update;update.forceMode=PH_VELOCITY_CHANGE;update.numUpdates=PhU32(batch.ids.size());
    update.bufferId=batch.ids.data();update.bufferIdByteStride=sizeof(PhU32);
    update.bufferForce=&batch.values[0].x;update.bufferForceByteStride=sizeof(PhVec3);fluid->updateParticles(update);
}
void explosion(PhVec3 point,PhVec3 direction,float radius=3.8f,float strength=15,PhVec3 normal=PhVec3(0,0,0),unsigned fragments=8){
    if(activeScene==SceneKind::Legacy){blastGlass(point,radius,false,direction*2);blastWorkshop(point,radius,strength);}
    effects.push_back({shooter::EffectKind::Explosion,point,point,0,.32f,radius});field(point,radius,strength,false);
    for(auto& body:boxes)if(body.kind==shooter::BodyKind::Target){float distance=(body.actor->getGlobalPosition()-point).magnitude();
        body.health-=std::max(0.f,1-distance/radius)*55;}
    debris(point,normal.magnitudeSquared()>0?normal:-direction,fragments);
}
bool trace(PhVec3 origin,PhVec3 direction,PhVec3& hit,int& bodyIndex){
    bool found=false;float nearest=80;bodyIndex=-1;
    if(activeScene!=SceneKind::Legacy){found=watergun::raycast(rabbit,origin,direction,hit);nearest=(hit-origin).magnitude();}
    for(size_t i=0;i<boxes.size();++i){float distance=nearest;
        if(boxes[i].kind==shooter::BodyKind::DemoRabbit){if(demoRabbitRay(boxes[i].actor->getGlobalPosition(),origin,direction,distance)){nearest=distance;bodyIndex=int(i);found=true;}continue;}
        if(boxes[i].kind==shooter::BodyKind::GlassRabbit){if(glassRabbitRay(boxes[i],origin,direction,distance)){nearest=distance;bodyIndex=int(i);found=true;}continue;}
        if(shooter::boxRay(origin,direction,boxes[i].actor->getGlobalPose(),boxes[i].half,distance)){
            if(boxes[i].legacyObject>=0 && legacy.objects[size_t(boxes[i].legacyObject)].kind==3){
                distance=nearest;if(!legacy.raycast(unsigned(boxes[i].legacyObject),boxes[i].actor->getGlobalPose(),origin,direction,distance))continue;}
            nearest=distance;bodyIndex=int(i);found=true;}}
    for(const auto& c:curtains){float distance=nearest;PhMat34 identity;identity.id();
        if(legacy.raycast(c->object,identity,origin,direction,distance,&c->positions)){nearest=distance;bodyIndex=-1;found=true;}}
    hit=origin+direction*nearest;return found;
}
PhVec3 surfaceNormal(const Box& b,PhVec3 hit,PhVec3 direction)const{
    // Box faces only: legacy meshes and props are tested by their bounds.
    PhMat34 pose=b.actor->getGlobalPose();PhVec3 p=pose%hit,local(0,0,0);int axis=0;float best=-1;
    for(int a=0;a<3;++a){float r=fabsf(p[a])/std::max(b.half[a],1e-4f);if(r>best){best=r;axis=a;}}
    local[axis]=p[axis]>=0?1.f:-1.f;PhVec3 n=pose.M*local;n.normalize();if(n.dot(direction)>0)n=-n;return n;
}
// Plus and Max only: replace dense local groups by one real SDK particle and
// seven visible followers. PhysX 2.8 cannot give the representative extra mass
// or radius, so this is a visual approximation, not a weighted SPH particle.
unsigned vacuumCoreCap()const{return executionLevel==3?2200u:executionLevel==2?1500u:0u;}
void thinVacuumCore(PhVec3 center){
    unsigned cap=vacuumCoreCap();if(!cap || !count)return;
    constexpr float radius=1.1f;std::vector<PhU32> core;
    for(PhU32 i=0;i<count;++i)if((particles[i].position-center).magnitudeSquared()<radius*radius && waterBirth[particles[i].id])core.push_back(particles[i].id);
    if(core.size()<=cap)return;
    // Avoid merging an existing representative again. Bins keep each group
    // spatially local and bounded to eight particles, with stable ordering.
    std::map<uint64_t,bool> parents;for(const auto& entry:water)if(entry.second.representative)parents[entry.second.representative]=true;
    std::map<std::array<int,3>,std::vector<PhU32>> cells;
    constexpr float cellSize=.42f;
    for(PhU32 id:core){uint64_t token=waterBirth[id];if(parents.count(token))continue;const PhVec3 p=water.at(token).particle.position;
        cells[{int(floorf(p.x/cellSize)),int(floorf(p.y/cellSize)),int(floorf(p.z/cellSize))}].push_back(id);}
    unsigned budget=std::min(399u,((unsigned(core.size()-cap)+6u)/7u)*7u);
    std::vector<PhU32> doomed;doomed.reserve(budget);
    for(const auto& cell:cells){const auto& ids=cell.second;
        for(size_t i=0;i+7<ids.size() && doomed.size()+7<=budget;i+=8){uint64_t leader=waterBirth[ids[i]];
            const PhVec3 origin=water.at(leader).particle.position;
            for(unsigned j=1;j<8;++j){PhU32 id=ids[i+j];auto& r=water.at(waterBirth[id]);
                r.mergeOffset=r.particle.position-origin;r.representative=leader;r.asleep=true;r.releasePending=false;
                noteAsleep(waterBirth[id],r);doomed.push_back(id);waterBirth[id]=0;waterQuiet[id]=0;}
        }
        if(doomed.size()+7>budget)break;
    }
    vacuumThinned+=unsigned(doomed.size());if(!doomed.empty())mayHaveMergedWater=true;
    deleteWater(std::move(doomed));
}
// Gravity bombs other than the implosion: inside the sphere gravity is changed for a few
// seconds. The same velocity change reaches rigid bodies, SPH water, debris rocks and cloth.
// Where the zero-G room already removed gravity there is nothing to cancel.
float gravityAt(PhVec3 p)const{return activeScene==SceneKind::Legacy && zerog::inside(p)?0.f:worldGravity;}
PhVec3 gravityBombChange(const shooter::Effect& e,PhVec3 p)const{
    float distance=(p-e.position).magnitude();if(distance>=e.radius)return PhVec3(0,0,0);
    float edge=std::min(1.f,(e.radius-distance)/(e.radius*.2f));
    switch(e.bomb){
    case shooter::BombRepulsor:return shooter::pull(p,e.position,e.radius,-dt*40.f);
    case shooter::BombZeroG:return PhVec3(0,(gravityAt(p)+2.f)*dt*edge,0);
    case shooter::BombLift:return PhVec3(0,(gravityAt(p)+16.f)*dt*edge,0);
    case shooter::BombCrush:return PhVec3(0,-worldGravity*2.5f*dt*edge,0);
    }
    return PhVec3(0,0,0);
}
void gravityBomb(const shooter::Effect& e){
    if(e.age<0)return;
    wakeWaterNear(e.position,e.radius,PhVec3(0,0,0),1024);
    if(activeScene==SceneKind::Legacy)wakeGoblet(e.position,e.radius);
    for(auto& body:boxes){if(!body.dynamic || body.paddle || body.vacuumStored || body.actor->readBodyFlag(PH_BF_KINEMATIC))continue;
        PhVec3 change=gravityBombChange(e,body.actor->getGlobalPosition());
        if(change.magnitudeSquared()>0)body.actor->addForce(change,PH_VELOCITY_CHANGE,true);}
    for(auto& r:debrisRocks)if(r.life>0){PhVec3 change=gravityBombChange(e,r.position);if(change.magnitudeSquared()>0)kickRock(r,change);}
    for(auto& c:curtains)for(unsigned i=0;i<c->count;++i){PhVec3 change=gravityBombChange(e,c->positions[i]);if(change.magnitudeSquared()>0)c->cloth->addForceAtVertex(change,i,PH_VELOCITY_CHANGE);}
    if(!count)return;
    if(forceBatches.size()>=16)forceBatches.pop_front();forceBatches.emplace_back();auto& batch=forceBatches.back();
    for(PhU32 i=0;i<count;++i){PhVec3 change=gravityBombChange(e,particles[i].position);if(change.magnitudeSquared()<1e-10f)continue;
        batch.ids.push_back(particles[i].id);batch.values.push_back(change);}
    if(batch.ids.empty())return;
    PhParticleUpdateData update;update.forceMode=PH_VELOCITY_CHANGE;update.numUpdates=PhU32(batch.ids.size());
    update.bufferId=batch.ids.data();update.bufferIdByteStride=sizeof(PhU32);
    update.bufferForce=&batch.values[0].x;update.bufferForceByteStride=sizeof(PhVec3);fluid->updateParticles(update);
}
void combatStep(const watergun::Shot& shot){
    for(auto& b:boxes)if(!b.vacuumStored){if(b.vacuumScale<1)b.vacuumScale=std::min(1.f,b.vacuumScale+dt/0.3f);
        if(b.vacuumReleaseAge>=0){b.vacuumReleaseAge+=dt;if(b.vacuumReleaseAge>=.3f)b.vacuumReleaseAge=-1;}}
    ballCooldown=std::max(0.f,ballCooldown-dt);
    if((shot.throwBall || (shot.firing && shot.ammo==watergun::Ammo::Ball)) && ballCooldown<=0){makeTransientRoom(shooter::BodyKind::Ball);ballCooldown=.20f;++combat.shots;combat.lastShot=unsigned(watergun::Ammo::Ball);combat.shotStrength=shot.strength;combat.lastGrenade=false;PhSphereShapeDesc shape;shape.radius=.25f;
        PhBodyDesc body;body.mass=1;body.angularDamping=.05f;PhActorDesc d;d.body=&body;d.globalPose.t=shot.origin;d.shapes.pushBack(&shape);
        Box b{actor(d),{.25f,.25f,.25f},true,false,d.globalPose};b.kind=shooter::BodyKind::Ball;ballSequence=(ballSequence+1)%10;b.explosiveBall=ballSequence==0;b.life=b.explosiveBall?5.f:20.f;b.home=shot.origin;
        b.actor->setLinearVelocity(shot.direction*(19*shot.strength));boxes.push_back(b);}
    if(shot.throwGrenade){++combat.shots;combat.lastGrenade=true;combat.shotStrength=1;spawnBody(shot.origin,{.18f,.18f,.18f},shooter::BodyKind::Grenade,shot.direction*13,1.6f);boxes.back().bomb=std::min<unsigned>(shot.bomb,shooter::BombCount-1);}
    weaponCooldown=std::max(0.f,weaponCooldown-dt);
    for(auto& e:effects){e.age+=dt;if(e.kind==shooter::EffectKind::Implosion && e.rise>0)e.position=e.from+PhVec3(0,e.rise*std::clamp(e.age/e.duration,0.f,1.f),0);}
std::vector<PhVec3> completedPulls;
    for(const auto& e:effects)if(e.kind==shooter::EffectKind::Implosion && e.age>=e.duration)completedPulls.push_back(e.position);
    effects.erase(std::remove_if(effects.begin(),effects.end(),[](const shooter::Effect& e){return e.age>=e.duration;}),effects.end());
    for(auto point:completedPulls){++implosionBlasts;explosion(point,{0,-1,0},7.5f,27);
        // Released followers receive the same outward field; they re-enter
        // the SDK in bounded batches on subsequent gameplay steps.
        releaseMergedWater(point,7.5f,27);}
    for(const auto& e:effects)if(e.kind==shooter::EffectKind::Implosion){field(e.position,shooter::effectRadius(e),dt*36*shooter::vacuumStrength(e),true);thinVacuumCore(e.position);}
    for(const auto& e:effects)if(e.kind==shooter::EffectKind::Gravity)gravityBomb(e);
    if(std::none_of(effects.begin(),effects.end(),[](const shooter::Effect& e){return e.kind==shooter::EffectKind::Implosion;}))releaseMergedWater({0,0,0},0,0);
    std::vector<PhVec3> ballBlasts;
    for(size_t i=boxes.size();i-->0;){auto& b=boxes[i];if((b.vacuumStored && !b.explosiveBall) || b.life<=0)continue;b.life-=dt;
        if(b.life<=0){bool grenade=b.kind==shooter::BodyKind::Grenade,explosiveBall=b.explosiveBall;unsigned bomb=b.bomb;PhVec3 point=b.vacuumStored?(shot.playerPresent?shot.eye:b.home):b.actor->getGlobalPosition();removeBody(i);
            if(explosiveBall)ballBlasts.push_back(point);
            if(grenade && bomb==shooter::BombImplosion){uint32_t riseSeed=stepNumber*747796405u+unsigned(i)*2891336453u+combat.shots*1777u+1;float rise=(1.f+shooter::random(riseSeed))*(3.f/1.7f);effects.push_back({shooter::EffectKind::Implosion,point,point,0,shooter::vacuumDuration,shooter::vacuumRadius,rise});if(activeScene==SceneKind::Legacy)blastGlass(point,6.5f,true);}
            else if(grenade){effects.push_back({shooter::EffectKind::Gravity,point,point,0,shooter::bombDuration(bomb),shooter::bombRadius(bomb),0,bomb});
                if(bomb==shooter::BombRepulsor && activeScene==SceneKind::Legacy)blastGlass(point,6.5f,false);}}}
    // Blast glass and debris only after traversal: both can change boxes.
    for(const auto& point:ballBlasts)explosion(point,{0,-1,0},3.8f*2.f,15.f*2.f,PhVec3(0,1,0),executionLevel==3?8u:24u);
    for(size_t i=respawns.size();i-->0;){respawns[i].seconds-=dt;if(respawns[i].seconds<=0){
        spawnBody(respawns[i].home,{.65f,.65f,.65f},shooter::BodyKind::Target,{0,0,0});respawns.erase(respawns.begin()+i);}}
    if(!shot.firing || shot.ammo==watergun::Ammo::Water || shot.ammo==watergun::Ammo::Ball || shot.ammo==watergun::Ammo::Ice || shot.ammo==watergun::Ammo::Vacuum)return;
    if(shot.ammo!=lastAmmo){weaponCooldown=0;lastAmmo=shot.ammo;}
    if(weaponCooldown>0)return;++combat.shots;combat.lastShot=unsigned(shot.ammo);combat.shotStrength=shot.strength;combat.lastGrenade=shot.ammo==watergun::Ammo::Implosion;
    if(shot.ammo==watergun::Ammo::Explosive){weaponCooldown=.22f;PhVec3 hit;int index=-1;
        bool contact=trace(shot.viewRay?shot.eye:shot.origin,shot.viewRay?shot.look:shot.direction,hit,index);
        effects.push_back({shooter::EffectKind::Tracer,hit,shot.origin,0,.085f,1});
        if(contact){++combat.hits;
            if(index>=0 && boxes[size_t(index)].kind==shooter::BodyKind::Target)boxes[size_t(index)].health-=75;
            PhActor* struckIce=index>=0 && boxes[size_t(index)].kind==shooter::BodyKind::Ice?boxes[size_t(index)].actor:nullptr;
            PhVec3 normal=-shot.direction;if(index>=0 && boxes[size_t(index)].kind!=shooter::BodyKind::DemoRabbit && boxes[size_t(index)].kind!=shooter::BodyKind::GlassRabbit)normal=surfaceNormal(boxes[size_t(index)],hit,shot.viewRay?shot.look:shot.direction);
            if(index>=0 && boxes[size_t(index)].kind==shooter::BodyKind::DemoGlass)shatterGlass(unsigned(boxes[size_t(index)].glassPanel),hit,shot.direction*7);
            else if(index>=0 && boxes[size_t(index)].kind==shooter::BodyKind::GlassRabbit)shatterGlassRabbit(hit,shot.direction*7);
            explosion(hit,shot.direction,3.8f,15*shot.strength,normal,executionLevel==3?8u:24u);if(struckIce)splitIce(struckIce);}
    }else{weaponCooldown=.85f;spawnBody(shot.origin,{.18f,.18f,.18f},shooter::BodyKind::Grenade,shot.direction*13,1.6f);boxes.back().bomb=std::min<unsigned>(shot.bomb,shooter::BombCount-1);}
}
void combatContacts(){
    // Wet hits use completed particle output near the target surface, rather
    // than awarding a hit just because the crosshair points at a crate.
    for(auto& body:boxes)if(body.kind==shooter::BodyKind::Target && count){
        PhMat34 pose=body.actor->getGlobalPose();unsigned wet=0;
        // Anything inside the .91 cube lies within .91*sqrt(3) of its centre; the bound is a little wider than that.
        for(PhU32 i=0;i<count && wet<8;++i){if((particles[i].position-pose.t).magnitudeSquared()>2.5f)continue;PhVec3 p=pose%particles[i].position;
            if(fabsf(p.x)<.91f && fabsf(p.y)<.91f && fabsf(p.z)<.91f && particles[i].velocity.magnitudeSquared()>6)++wet;}
        body.health-=wet*dt*8;
        if(wet)++combat.hits;
    }
    for(size_t i=boxes.size();i-->0;)if(boxes[i].kind==shooter::BodyKind::Target && boxes[i].health<=0){
        PhVec3 point=boxes[i].actor->getGlobalPosition(),home=boxes[i].home;removeBody(i);++combat.destroyed;combat.score+=100;
        respawns.push_back({home,4});debris(point,{0,1,0},12);
    }
}
