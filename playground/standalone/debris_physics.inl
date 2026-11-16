// Included inside Physics. Rocks live in a ring: the newest replaces the oldest,
// with no searching and no rigid body to create or destroy.
unsigned rockLimit()const{return executionLevel==3?20000u:executionLevel==2?3000u:6000u;}
unsigned rockCount()const{return unsigned(std::count_if(debrisRocks.begin(),debrisRocks.end(),[](const DebrisRock& r){return r.life>0;}));}
void spawnRock(PhVec3 position,PhVec3 velocity,float radius,float life,uint32_t& randomState){
    const unsigned limit=rockLimit();
    if(debrisRocks.size()>limit){debrisRocks.resize(limit);rockCursor=0;}
    if(rockCursor>=limit)rockCursor=0;
    if(rockCursor==debrisRocks.size())debrisRocks.emplace_back();
    auto& r=debrisRocks[rockCursor];rockCursor=(rockCursor+1)%limit;r=DebrisRock{};
    r.position=position;r.velocity=velocity;r.radius=radius;r.life=life;r.stamp=rockClock;
    r.shape=(unsigned short)(unsigned(shooter::random(randomState)*3)%3);r.angle=shooter::random(randomState)*6.2831853f;r.spin=(shooter::random(randomState)-.5f)*22.f;
}
// Blasts and suction send resting rocks back into the air.
void kickRock(DebrisRock& r,PhVec3 change){r.velocity+=change;r.resting=false;r.bounces=0;r.stamp=rockClock;}
void rockField(PhVec3 center,float radius,float strength,bool inward){
    for(auto& r:debrisRocks){if(r.life<=0)continue;PhVec3 delta=shooter::pull(r.position,center,radius,strength);if(delta.magnitudeSquared()<=0)continue;
        if(!inward){delta=-delta;if(r.resting)delta.y+=delta.magnitude()*.35f;}kickRock(r,delta);}
}
void stepRock(DebrisRock& r,unsigned index){
    r.life-=dt;if(r.life<=0){r.life=0;r.stamp=rockClock;return;}
    if(r.life<rockFade)r.stamp=rockClock;
    PhVec3 hit,normal;
    if(r.resting){
        // Whatever it stood on may have broken or moved away.
        if((index+gameplayStep)%30==0 && !scene->raycast(r.position,PhVec3(0,-1,0),r.radius+.2f,hit,normal,playerCollider)){r.resting=false;r.stamp=rockClock;}
        return;
    }
    const bool legacyWorld=activeScene==SceneKind::Legacy;
    if(!(legacyWorld && zerog::inside(r.position)))r.velocity.y-=worldGravity*dt;
    if(legacyWorld)r.velocity+=hurricaneImpulse(r.position);
    r.stamp=rockClock;r.angle+=r.spin*dt;
    PhVec3 move=r.velocity*dt;float length=move.magnitude();if(length<1e-5f)return;PhVec3 direction=move*(1.f/length);
    if(!scene->raycast(r.position,direction,length+r.radius,hit,normal,playerCollider)){r.position+=move;if(r.position.y<-80)r.life=0;return;}
    float into=r.velocity.dot(normal);r.velocity=(r.velocity-normal*into)*.62f-normal*(into*.3f);r.position=hit+normal*(r.radius*.8f);++r.bounces;
    if(normal.y>.5f && (r.velocity.magnitudeSquared()<2.25f || r.bounces>=4)){r.velocity=PhVec3(0,0,0);r.resting=true;}
}
void stepRocks(){if(debrisRocks.empty())return;double start=now();++rockClock;for(size_t i=0;i<debrisRocks.size();++i)if(debrisRocks[i].life>0)stepRock(debrisRocks[i],unsigned(i));rockMS+=now()-start;++rockSteps;}
