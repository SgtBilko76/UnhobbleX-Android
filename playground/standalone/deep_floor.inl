// Find the original deep catch floor from its actual authored geometry.
void setupDeepFloor(){
    for(const auto& object:legacy.objects)if(object.name=="Cube.029" && object.kind==1){
        deepFloorMin=PhVec3(1e9f,1e9f,1e9f);deepFloorMax=PhVec3(-1e9f,-1e9f,-1e9f);
        for(const auto& vertex:object.vertices){PhVec3 p=object.pose*vertex;deepFloorMin.min(p);deepFloorMax.max(p);}deepFloorReady=true;break;}
}
// One second is measured from first contact even if a body bounces afterwards.
void cleanupDeepFloor(){
    if(!deepFloorReady)return;for(size_t i=boxes.size();i-->0;){auto& b=boxes[i];if(!b.dynamic || b.paddle || b.explosiveBall || b.actor->readBodyFlag(PH_BF_KINEMATIC))continue;
        if(b.deepFloorHit<0){PhVec3 p=b.actor->getGlobalPosition();float reach=b.half.x+b.half.y+b.half.z;
            if(p.y-reach>deepFloorMax.y+.12f || p.y+reach<deepFloorMax.y-.5f || p.x<deepFloorMin.x || p.x>deepFloorMax.x || p.z<deepFloorMin.z || p.z>deepFloorMax.z)continue;PhMat33 rotation=b.actor->getGlobalOrientation();
            float h=fabsf(rotation(1,0))*b.half.x+fabsf(rotation(1,1))*b.half.y+fabsf(rotation(1,2))*b.half.z;
            if(p.x>=deepFloorMin.x && p.x<=deepFloorMax.x && p.z>=deepFloorMin.z && p.z<=deepFloorMax.z && p.y-h<=deepFloorMax.y+.12f && p.y+h>=deepFloorMax.y-.5f)b.deepFloorHit=1.f;}
        else{b.deepFloorHit-=dt;if(b.deepFloorHit<=0)removeBody(i);}}
    std::vector<PhU32> doomed;size_t keep=0;for(uint64_t token:deepWaterQueue){auto it=water.find(token);if(it==water.end())continue;
        auto& r=it->second;if(r.deepFloorHit<0)continue;if(r.vacuumStored || simulatedSeconds-r.deepFloorHit<1.){deepWaterQueue[keep++]=token;continue;}
        if(r.asleep)noteAwake(it->first);else{doomed.push_back(r.id);waterBirth[r.id]=0;waterQuiet[r.id]=0;}water.erase(it);}
    deepWaterQueue.resize(keep);
    deleteWater(std::move(doomed));
}
