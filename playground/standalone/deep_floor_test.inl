void deepFloorTest(){
    if(!physics.rabbitAvailable)return;physics.mode(false,1);physics.reset(6000,SceneKind::Legacy,true,true);require(physics.deepFloorReady,"Deep floor was not found.");
    float floor=physics.deepFloorMax.y;physics.box({200,floor+2,200},{.25f,.25f,.25f},true);PhActor* fallen=physics.boxes.back().actor;
    Particle p{};p.position=PhVec3(190,floor+1,190);require(physics.addWater(&p,1)==1,"Cannot seed deep-floor water.");
    auto body=[&](){return std::find_if(physics.boxes.begin(),physics.boxes.end(),[&](const Box& b){return b.actor==fallen;});};
    int bodyContact=-1,waterContact=-1,bodyGone=-1,waterGone=-1;
    for(int i=0;i<200 && (bodyGone<0 || waterGone<0);++i){physics.step(false);auto it=body();
        if(it!=physics.boxes.end() && it->deepFloorHit>=0 && bodyContact<0)bodyContact=i;if(it==physics.boxes.end() && bodyContact>=0 && bodyGone<0)bodyGone=i;
        if(!physics.deepWaterQueue.empty() && waterContact<0)waterContact=i;if(physics.water.empty() && waterContact>=0 && waterGone<0)waterGone=i;}
    require(bodyContact>=0 && bodyGone-bodyContact>=59 && bodyGone-bodyContact<=62,"Rigid object did not retire one second after deep-floor contact.");
    require(waterContact>=0 && waterGone-waterContact>=59 && waterGone-waterContact<=62,"Water particle did not retire one second after deep-floor contact.");
    if(logFile){fprintf(logFile,"Deep floor passed: rigid body and water removed one second after their own contact.\n");fflush(logFile);}
}
