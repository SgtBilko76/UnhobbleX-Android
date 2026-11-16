void buildGlassHouse(){
    for(unsigned panel=glass::houseFirst;panel<glass::paneCount;++panel)addGlassPanel(panel);
    PhVec3 p=glass::houseCenter();
    demoBox(p+PhVec3(-3,-.55f,0),{14,.12f,11.5f},shooter::BodyKind::HouseGround,16);
    demoBox(p+PhVec3(0,.25f,0),{2.15f,.1f,2.15f},shooter::BodyKind::DemoBase,16);
    for(const auto& b:houseBridge)demoBox(b.center,b.half,shooter::BodyKind::ZeroShell,16);
    for(const auto& b:houseRails)demoBox(b.center,b.half,shooter::BodyKind::DemoFrame,16);
    // The glasshouse tank starts empty.
    houseWater.clear();houseWaterCursor=0;houseTankAwake=false;
}
void releaseHouseWater(){}
void sleepInitialObjects(){
    for(auto& b:boxes)if(b.dynamic && !b.actor->readBodyFlag(PH_BF_KINEMATIC)){
        b.actor->setLinearVelocity(PhVec3(0,0,0));b.actor->setAngularVelocity(PhVec3(0,0,0));b.actor->putToSleep();b.actor->wakeUp(0);}
    for(auto& c:curtains){c->cloth->setWindAcceleration(PhVec3(0,0,0));c->cloth->putToSleep();}
}
