// Included inside Physics. The open-floor area east of the Hurricane island.
void buildOpenFloor(){
    using K=shooter::BodyKind;constexpr int s=openfloor::Station;
    PhVec3 mid=openfloor::center();const float h=openfloor::half,w=openfloor::west();
    demoBox(mid,{h,.4f,h},K::OpenFloor,s);
    // Grass bridge from the island's east edge, railed on both sides like the others.
    float bx=(openfloor::bridgeX0+w+.2f)*.5f,bh=(w+.2f-openfloor::bridgeX0)*.5f;
    demoBox({bx,-.25f,openfloor::bridgeZ},{bh,.25f,openfloor::bridgeHalf},K::ZeroShell,s);
    for(float side:{-1.f,1.f})demoBox({bx,.75f,openfloor::bridgeZ+side*openfloor::bridgeHalf},{bh,.75f,.1f},K::DemoFrame,s);
    // Platform rails: all round, with the opening where the bridge arrives.
    const float g0=openfloor::bridgeZ-openfloor::bridgeHalf,g1=openfloor::bridgeZ+openfloor::bridgeHalf,z0=mid.z-h,z1=mid.z+h;
    demoBox({w+.1f,.75f,(z0+g0)*.5f},{.1f,.75f,(g0-z0)*.5f},K::DemoFrame,s);demoBox({w+.1f,.75f,(g1+z1)*.5f},{.1f,.75f,(z1-g1)*.5f},K::DemoFrame,s);
    // East rail: opened where the Workshop's bridge leaves.
    const float ex=mid.x+h-.1f,w0=workshop::bridgeZ-openfloor::bridgeHalf,w1=workshop::bridgeZ+openfloor::bridgeHalf;
    demoBox({ex,.75f,(z0+w0)*.5f},{.1f,.75f,(w0-z0)*.5f},K::DemoFrame,s);demoBox({ex,.75f,(w1+z1)*.5f},{.1f,.75f,(z1-w1)*.5f},K::DemoFrame,s);
    for(float side:{-1.f,1.f})demoBox({mid.x,.75f,mid.z+side*(h-.1f)},{h,.75f,.1f},K::DemoFrame,s);
    // The rabbit stands where the Rabbit scene has it: a static triangle mesh on the floor.
    PhTriangleMeshShapeDesc shape;shape.meshData=rabbitCollision;PhActorDesc model;model.globalPose.t=openfloor::rabbitBase();model.shapes.pushBack(&shape);
    Box rabbitBody{actor(model),{2.9f,2.8f,2.5f},false,false,model.globalPose};rabbitBody.kind=K::DemoRabbit;rabbitBody.demo=s;boxes.push_back(rabbitBody);
    // Its six shootable targets stand on cover blocks, as in the Rabbit scene.
    if(!combatEnabled)return;
    for(int i=0;i<6;++i){PhVec3 offset=openfloor::targetHomes()[i],home(openfloor::rabbitBase().x+offset.x,offset.y,openfloor::rabbitBase().z+offset.z);
        box(home-PhVec3(0,1.05f,0),{.88f,.4f,.88f});boxes.back().kind=K::Cover;
        spawnBody(home,{.65f,.65f,.65f},K::Target,{0,0,0});}
}
