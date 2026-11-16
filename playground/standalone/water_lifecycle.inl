// Included inside Physics. All ownership changes occur between SDK steps.
// Zero lifetime means indefinite. SDK IDs are recycled, so age uses a separate
// monotonic birth token, preserved when an approximate-mode droplet wakes.
unsigned waterLimit()const{return std::min(10000u,unsigned(baseCapacity))*(executionLevel==3?6u:1u);}
unsigned sleepingWater()const{return asleepCount;}
// Every record that falls asleep or wakes passes through these two, so walks over
// sleeping water can use the index and visit the same records in the same order.
void noteAsleep(uint64_t token,WaterRecord& record){asleepIndex.emplace(token,&record);++asleepCount;}
void noteAwake(uint64_t token){asleepIndex.erase(token);--asleepCount;}
unsigned waterRecords()const{return unsigned(water.size());}
void deleteWater(std::vector<PhU32> ids){
    if(ids.empty())return;if(waterDeletes.size()>=16)waterDeletes.pop_front();waterDeletes.push_back({std::move(ids),{}});
    auto& b=waterDeletes.back();b.flags.assign(b.ids.size(),PH_FP_DELETE);PhParticleUpdateData u;
    u.numUpdates=PhU32(b.ids.size());u.bufferId=b.ids.data();u.bufferIdByteStride=sizeof(PhU32);u.bufferFlag=b.flags.data();u.bufferFlagByteStride=sizeof(PhU32);fluid->updateParticles(u);
}
// Awake water keeps waterBirth[id] pointing at its record, and waterRecord[id] holds
// that record's address: map nodes never move, and every path that erases an awake
// record or puts it to sleep clears waterBirth first.
WaterRecord& newWaterRecord(PhU32 id,uint64_t token,const WaterRecord& record){auto it=water.emplace_hint(water.end(),token,record);waterRecord[id]=&it->second;return it->second;}
void syncWater(){
    for(PhU32 i=0;i<count;++i){auto& p=particles[i];require(p.id<waterBirth.size(),"Invalid persistent-water ID.");waterSeen[p.id]=stepNumber+1;waterIdLimit=std::max(waterIdLimit,p.id+1);
        if(!waterBirth[p.id]){uint64_t token=++waterSequence;waterBirth[p.id]=token;newWaterRecord(p.id,token,{p.id,false,{},gameplayStep});nozzleBirthStep[p.id]=vacuumTouched[p.id]=0;}
        auto& record=*waterRecord[p.id];require(record.id==p.id,"Stale persistent-water record.");record.particle=p;record.particle.visualScale=1;record.particle.visualStretch=0;record.frost=std::max(0.f,record.frost-dt*.015f);record.particle.frost=record.frost;
        if(deepFloorReady && record.deepFloorHit<0 && (p.flags&PH_FP_COLLISION_WITH_STATIC) && p.position.y<=deepFloorMax.y+.35f && p.position.y>=deepFloorMax.y-.5f && p.position.x>=deepFloorMin.x && p.position.x<=deepFloorMax.x && p.position.z>=deepFloorMin.z && p.position.z<=deepFloorMax.z){record.deepFloorHit=simulatedSeconds;deepWaterQueue.push_back(waterBirth[p.id]);}
    }
    // Awake records the SDK no longer reports are exactly the ids still holding a birth token.
    // Every awake id was reported by the SDK at some point, so none lies past waterIdLimit.
    for(PhU32 id=0;id<waterIdLimit;++id)if(waterBirth[id] && waterSeen[id]!=stepNumber+1){water.erase(waterBirth[id]);waterBirth[id]=0;waterQuiet[id]=0;}
    // Followers are rendered and kept in the water ledger, but the native SDK
    // only simulates their representative. An absent representative releases
    // them at their last valid position (for example after freezing or cleanup).
    if(mayHaveMergedWater)for(auto& entry:water){auto& r=entry.second;if(!r.representative)continue;
        auto parent=water.find(r.representative);
        if(parent==water.end() || parent->second.asleep){r.representative=0;r.releasePending=true;mayHaveReleasedWater=true;continue;}
        r.particle.position=parent->second.particle.position+r.mergeOffset;r.particle.velocity=parent->second.particle.velocity;
        if(r.deepFloorHit<0 && parent->second.deepFloorHit>=0){r.deepFloorHit=parent->second.deepFloorHit;deepWaterQueue.push_back(entry.first);}}
}
unsigned retireWater(unsigned amount){
    unsigned retired=0;
    std::vector<PhU32> ids;ids.reserve(amount);
    while(amount-- && !water.empty()){
        // Select one particle from an old age window, occasionally taking the
        // oldest outright so no old entry can survive forever by chance.
        unsigned offset=waterRetired%16==0?0:unsigned(shooter::random(waterRandom)*float(std::min<size_t>(256,water.size())));
        auto it=water.begin();std::advance(it,offset);while(it!=water.end() && it->second.vacuumStored)++it;
        if(it==water.end()){it=water.begin();while(it!=water.end() && it->second.vacuumStored)++it;}if(it==water.end())break;auto& r=it->second;
        if(!r.asleep){ids.push_back(r.id);waterBirth[r.id]=0;waterQuiet[r.id]=0;}else noteAwake(it->first);
        water.erase(it);++waterRetired;++retired;
    }
    deleteWater(std::move(ids));return retired;
}
unsigned addWater(Particle* source,unsigned amount,const uint64_t* waking=nullptr,bool priority=false){
    if(!amount)return 0;
    amount=std::min(amount,4096u);
    if(!waking && !priority && executionLevel==2 && totalStepMS>12)amount=std::max(1u,amount/(totalStepMS>16?4:2));
    if(!waking){unsigned room=water.size()<waterLimit()?waterLimit()-unsigned(water.size()):0;
        if(priority){
            // Above a newly selected mode's cap, exchange old water for the
            // incoming jet while the normal gradual excess cleanup continues.
            // If all old water is held in the vacuum, allow a temporary excess;
            // later shots can recycle the newly emitted, unheld droplets.
            if(amount>room)retireWater(amount-room);
        }else{
            if(amount>room)retireWater(std::min(amount-room,128u));
            room=water.size()<waterLimit()?waterLimit()-unsigned(water.size()):0;amount=std::min(amount,room);
        }}
    if(!amount)return 0;
    for(unsigned i=0;i<amount;++i)source[i].life=0;
    PhU32 n=amount;auto data=particleData(source,&n);createdIdCount=0;unsigned added=fluid->addParticles(data);
    require(createdIdCount==added,"Persistent-water creation IDs were not written.");
    for(unsigned i=0;i<added;++i){unsigned id=createdIds[i];uint64_t token=waking?waking[i]:++waterSequence;
        waterBirth[id]=token;waterQuiet[id]=0;waterIdLimit=std::max(waterIdLimit,id+1);
        if(waking){auto& r=water.at(token);waterRecord[id]=&r;r.id=id;r.asleep=false;r.releasePending=false;nozzleRenderShift[id]=r.vacuumReleaseVisual?1:0;nozzleRenderOrigin[id]=r.vacuumReleaseOrigin;r.vacuumReleaseVisual=false;++waterWoken;noteAwake(token);}
        else{newWaterRecord(id,token,{id,false,source[i],gameplayStep});nozzleRenderShift[id]=source[i].visualScale<1?2:0;}
        nozzleBirthStep[id]=source[i].visualScale<1?gameplayStep+1:0;vacuumTouched[id]=0;vacuumParticleScale[id]=1;
        if(nozzleBirthStep[id]){nozzleBirthPosition[id]=source[i].position;hasNozzleWater=true;lastNozzleStep=gameplayStep;}}
    return added;
}
void wakeWaterNear(PhVec3 center,float radius,PhVec3 impulse=PhVec3(0,0,0),unsigned limit=128){
    if(!asleepCount)return;
    std::array<Particle,1024> batch{};std::array<uint64_t,1024> tokens{};unsigned n=0;limit=std::min(limit,unsigned(batch.size()));
    for(const auto& entry:asleepIndex)if(!entry.second->vacuumStored && !entry.second->representative && (entry.second->particle.position-center).magnitudeSquared()<radius*radius){
        batch[n]=entry.second->particle;batch[n].velocity=entry.second->releasePending?batch[n].velocity+impulse:impulse;tokens[n++]=entry.first;if(n==limit)break;}
    if(n)addWater(batch.data(),n,tokens.data());
}
void releaseMergedWater(PhVec3 center,float radius,float impulse){
    if(!mayHaveMergedWater)return;bool remaining=false;
    for(auto& entry:water){auto& r=entry.second;if(!r.representative)continue;
        if(radius>0 && (r.particle.position-center).magnitudeSquared()>radius*radius){remaining=true;continue;}
        r.representative=0;r.releasePending=true;mayHaveReleasedWater=true;
        if(impulse>0)r.particle.velocity-=shooter::pull(r.particle.position,center,radius,impulse);
    }
    mayHaveMergedWater=remaining;
}
void wakeReleasedWater(){
    if(!mayHaveReleasedWater)return;
    std::array<Particle,1024> batch{};std::array<uint64_t,1024> tokens{};unsigned n=0;
    for(const auto& entry:asleepIndex)if(!entry.second->vacuumStored && entry.second->releasePending && !entry.second->representative){
        batch[n]=entry.second->particle;tokens[n++]=entry.first;if(n==batch.size())break;}
    if(n)addWater(batch.data(),n,tokens.data());else mayHaveReleasedWater=false;
}
void maintainWater(){
    require(asleepIndex.size()==asleepCount,"Sleeping-water index out of step.");
    if(executionLevel<2)releaseMergedWater({0,0,0},0,0);
    wakeReleasedWater();
    if(water.size()>waterLimit())retireWater(std::min(64u,unsigned(water.size()-waterLimit())));
    if(executionLevel<2){
        // Leaving approximate modes gradually restores their static water to
        // the real SDK pool, preserving birth order and positions.
        wakeWaterNear({0,0,0},1e8f);return;
    }
    for(auto& b:boxes)if(b.life>0){float keep=b.kind==shooter::BodyKind::Ball?8.f:b.life;
        if(executionLevel==2)b.life=std::min(b.life,keep);}
    if(executionLevel==2 && totalStepMS>14 && !water.empty() && gameplayStep-water.begin()->second.createdStep>1200)retireWater(4);
    std::vector<PhU32> sleep;
    for(PhU32 i=0;i<count;++i){const auto& p=particles[i];if(!waterBirth[p.id])continue;
        bool settled=p.velocity.magnitudeSquared()<.055f && (p.flags&PH_FP_COLLISION_WITH_STATIC) && !(p.flags&PH_FP_COLLISION_WITH_DYNAMIC);
        unsigned& quiet=waterQuiet[p.id];quiet=settled?quiet+1:0;
        if(quiet<45 || sleep.size()>=64)continue;
        auto& r=*waterRecord[p.id];r.particle=p;r.particle.velocity=PhVec3(0,0,0);r.asleep=true;
        noteAsleep(waterBirth[p.id],r);sleep.push_back(p.id);waterBirth[p.id]=0;quiet=0;++waterSlept;
    }
    deleteWater(std::move(sleep));
    // Moving rigid bodies wake nearby static water. New falling water also
    // wakes contact patches, rather than freezing a puddle under a fresh jet.
    if(gameplayStep%6==0){unsigned checks=0;for(const auto& b:boxes)if(b.dynamic && !b.actor->isSleeping()){
        wakeWaterNear(b.actor->getGlobalPosition(),1.2f);if(++checks==6)break;}
        unsigned probes=0;for(PhU32 i=0;i<count;++i)if(particles[i].velocity.magnitudeSquared()>4){wakeWaterNear(particles[i].position,.5f);if(++probes==4)break;}}
}
