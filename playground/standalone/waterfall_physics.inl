// Included inside Physics. The waterfall valley's collision, spring and drain.
void valleyPlate(const waterfall::Plate& p){
    PhBoxShapeDesc shape;shape.dimensions=p.half;PhActorDesc d;d.globalPose.t=waterfall::plateCenter(p);d.globalPose.M.rotX(p.angle);d.shapes.pushBack(&shape);
    Box b{actor(d),p.half,false,false,d.globalPose};b.kind=shooter::BodyKind::Valley;b.demo=waterfall::Station;boxes.push_back(b);
}
void buildWaterfall(){
    using K=shooter::BodyKind;constexpr int s=waterfall::Station;
    for(const auto& solid:waterfall::solids())demoBox(waterfall::middle(solid),waterfall::half(solid),K::Valley,s);
    for(int i=0;i<2;++i)valleyPlate(waterfall::plates()[i]);
    for(const auto& r:waterfall::boulders()){float h=r.radius*.7f;demoBox({r.x,r.y+h*.8f,r.z},{h,h*.8f,h},K::Valley,s);}
    for(const auto& t:waterfall::trees())demoBox({t.x,t.y+1,t.z},{.22f,1,.22f},K::Valley,s);
    // Grass bridge from the island, railed like the others.
    float z=(waterfall::islandRail+waterfall::z0)*.5f,h=(waterfall::z0-waterfall::islandRail)*.5f+.2f;
    demoBox({waterfall::bridgeX,-.25f,z},{waterfall::bridgeHalf,.25f,h},K::ZeroShell,s);
    for(float side:{-1.f,1.f})demoBox({waterfall::bridgeX+side*waterfall::bridgeHalf,.75f,z},{.1f,.75f,h},K::DemoFrame,s);
}
// A shallow bed alone moves this fluid about 1 unit/s, so the river and stream
// carry a current. Thin, fast water is also what keeps the flow under budget.
PhVec3 waterfallCurrent(const Particle& p){
    const float gentle=1-keepPerStep(.95f),firm=1-keepPerStep(.8f);
    if(waterfall::inRiver(p.position))return PhVec3(-p.velocity.x*gentle,0,(-waterfall::riverSpeed-p.velocity.z)*firm);
    if(waterfall::inStream(p.position))return PhVec3((waterfall::streamSpeed-p.velocity.x)*firm,0,-p.velocity.z*gentle);
    // The pool drifts towards its outlet; otherwise it fills the whole budget first.
    if(waterfall::inPool(p.position)){PhVec3 out=PhVec3(52.5f,p.position.y,108)-p.position;out.normalize();out*=waterfall::poolDrift;return PhVec3((out.x-p.velocity.x)*gentle,0,(out.z-p.velocity.z)*gentle);}
    return PhVec3(0,0,0);
}
// Water reaching the cave is removed, the same way the deep floor removes it.
void drainWaterfall(){
    std::vector<PhU32> doomed;
    for(PhU32 i=0;i<count;++i){const auto& p=particles[i];if(!waterfall::draining(p.position))continue;
        auto it=water.find(waterBirth[p.id]);if(it==water.end() || it->second.vacuumStored || it->second.asleep)continue;
        doomed.push_back(p.id);waterBirth[p.id]=0;waterQuiet[p.id]=0;water.erase(it);++waterfallDrained;}
    deleteWater(std::move(doomed));
}
