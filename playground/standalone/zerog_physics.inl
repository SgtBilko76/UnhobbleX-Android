// Included inside Physics. The zero-G chamber shares the scene and the world's
// one SPH fluid, so weightlessness is applied per body and per particle inside
// its volume. Every SDK write happens between completed steps.
void zeroBox(PhVec3 position,PhVec3 half,shooter::BodyKind kind){demoBox(position,half,kind,zerog::Station);}
void zeroProp(PhVec3 position,PhVec3 half,bool round,int tint,PhVec3 velocity,PhVec3 spin){
    PhBodyDesc body;body.angularDamping=.04f;body.linearDamping=.005f;body.sleepLinearVelocity=.01f;body.sleepAngularVelocity=.01f;
    PhBoxShapeDesc cube;cube.dimensions=half;PhSphereShapeDesc ball;ball.radius=half.x;
    PhActorDesc d;d.body=&body;d.density=14;d.globalPose.t=position;d.shapes.pushBack(round?static_cast<PhShapeDesc*>(&ball):static_cast<PhShapeDesc*>(&cube));
    Box b{actor(d),half,true,false,d.globalPose};b.kind=shooter::BodyKind::ZeroProp;b.demo=int(zerog::Station);b.tint=tint;b.round=round;b.home=position;
    b.actor->raiseBodyFlag(PH_BF_DISABLE_GRAVITY);b.actor->setLinearVelocity(velocity);b.actor->setAngularVelocity(spin);boxes.push_back(b);
}
void buildZeroG(){
    using Kind=shooter::BodyKind;
    const float mid=(zerog::bridgeZ0+zerog::bridgeZ1)*.5f,halfDeck=(zerog::bridgeZ1-zerog::bridgeZ0)*.5f;
    // Walk bridge: the original floor's open east edge to the chamber door.
    float deckX=(zerog::bridgeStart+zerog::x0+zerog::wall)*.5f,deckHalf=(zerog::x0+zerog::wall-zerog::bridgeStart)*.5f;
    for(const auto& b:zeroBridge)zeroBox(b.center,b.half,Kind::ZeroShell);
    for(float side:{-1.f,1.f})zeroBox({deckX,.75f,mid+side*(halfDeck-.08f)},{deckHalf,.75f,.08f},Kind::DemoFrame);
    // Chamber shell: the floor plus the north (left) and east (back) walls; the
    // west (entrance) and south (right) walls and the roof are gone, so it is open.
    float cx=(zerog::x0+zerog::x1)*.5f,cz=(zerog::z0+zerog::z1)*.5f,hx=(zerog::x1-zerog::x0)*.5f,hz=(zerog::z1-zerog::z0)*.5f,t=zerog::wall*.5f,h=zerog::top*.5f;
    zeroBox({cx,-t,cz},{hx,t,hz},Kind::ZeroShell);
    zeroBox({cx,h,zerog::z0+t},{hx,h,t},Kind::ZeroShell);
    zeroBox({zerog::x1-t,h,cz},{t,h,hz},Kind::ZeroShell);
    // Floating solids: cubes, a long bar and spheres, all weightless and drifting.
    struct Prop {float x,y,z,hx,hy,hz;bool round;int tint;};
    static const Prop props[]={
        {29,9.5f,-2,.7f,.7f,.7f,false,0},{33.5f,5.5f,11,.6f,.6f,.6f,false,1},{42,8,1,.65f,.65f,.65f,false,2},
        {37,11,13,.7f,.7f,.7f,true,3},{44.5f,5,-4,.6f,.6f,.6f,false,4},{26.5f,6.5f,9,.65f,.65f,.65f,false,5},
        {45,11.5f,10,.75f,.75f,.75f,false,6},{30.5f,12.5f,5,.55f,.55f,.55f,false,7},{40,4.5f,7,1.3f,.3f,.3f,false,8},
        {25.5f,10,15,.6f,.6f,.6f,true,9},{47,7,15,.6f,.6f,.6f,false,2},{36,13,-4,.5f,.5f,.5f,true,0}};
    uint32_t randomState=0x2f6b71u;
    for(const auto& p:props){auto r=[&]{return shooter::random(randomState)*2-1;};
        zeroProp({p.x,p.y,p.z},{p.hx,p.hy,p.hz},p.round,p.tint,{r()*.55f,r()*.45f,r()*.55f},{r(),r(),r()});}
}
// Test hook: the arena starts dry; this drops six floating blobs in, one per call.
void seedZeroWater(){
    if(!fluid || zeroWaterSeeded>=6)return;
    // The fluid accepts at most 4096 new particles per step, so one blob per step.
    struct Blob {PhVec3 center;float radius;};
    static const Blob blobs[]={{{33,8,5},1.15f},{{41.5f,6.5f,10},.85f},{{28.5f,9,12},.65f},{{43,10.5f,-1},.5f},{{36,4.5f,-3},.4f},{{30,5,0},.3f}};
    uint32_t randomState=0x91c3u+zeroWaterSeeded*977u;const float step=.14f;
    {const auto& blob=blobs[zeroWaterSeeded++];
        std::vector<Particle> batch;int n=int(ceilf(blob.radius/step));
        for(int z=-n;z<=n;++z)for(int y=-n;y<=n;++y)for(int x=-n;x<=n;++x){PhVec3 offset(x*step,y*step,z*step);
            if(offset.magnitudeSquared()>blob.radius*blob.radius || batch.size()>=4096)continue;
            Particle p{};p.position=blob.center+offset;p.velocity=PhVec3(shooter::random(randomState)-.5f,shooter::random(randomState)-.5f,shooter::random(randomState)-.5f)*.2f;p.life=0;batch.push_back(p);}
        addWater(batch.data(),unsigned(batch.size()));
    }
}
void stepZeroG(const watergun::Shot& shot){
    for(auto& b:boxes)if(b.dynamic && !b.paddle){
        bool weightless=zerog::inside(b.actor->getGlobalPosition());
        if(b.actor->readBodyFlag(PH_BF_DISABLE_GRAVITY)!=weightless){
            if(weightless)b.actor->raiseBodyFlag(PH_BF_DISABLE_GRAVITY);else b.actor->clearBodyFlag(PH_BF_DISABLE_GRAVITY);b.actor->wakeUp();}}
    if(!count || !fluid)return;
    // Cancel gravity for every particle in the chamber, and pull each one gently
    // toward the centroid of its neighbours: interior particles feel nothing, a
    // blob's surface feels an inward tug, so masses hold together, merge and split.
    constexpr float cell=.5f,invCell=1/cell;constexpr int nx=int((zerog::x1-zerog::x0)/cell)+2,nz=int((zerog::z1-zerog::z0)/cell)+2,ny=int(zerog::top/cell)+2;
    std::vector<PhU32> inside;for(PhU32 i=0;i<count;++i)if(zerog::inside(particles[i].position))inside.push_back(i);
    if(inside.empty())return;
    if(zeroGrid.size()!=size_t(nx)*ny*nz*4)zeroGrid.assign(size_t(nx)*ny*nz*4,0.f);
    auto index=[&](PhVec3 p,int& cx,int& cy,int& cz){cx=int((p.x-zerog::x0)*invCell);cy=int((p.y+.2f)*invCell);cz=int((p.z-zerog::z0)*invCell);};
    for(PhU32 i:inside){int cx,cy,cz;index(particles[i].position,cx,cy,cz);float* c=&zeroGrid[((size_t(cz)*ny+cy)*nx+cx)*4];
        c[0]+=particles[i].position.x;c[1]+=particles[i].position.y;c[2]+=particles[i].position.z;c[3]+=1;}
    if(zeroBatches.size()>=4)zeroBatches.pop_front();zeroBatches.emplace_back();auto& batch=zeroBatches.back();
    batch.values.reserve(inside.size());batch.ids.reserve(inside.size());
    const float lift=worldGravity*dt;
    for(PhU32 i:inside){const PhVec3 p=particles[i].position;int cx,cy,cz;index(p,cx,cy,cz);
        float sum[3]={},total=0;
        for(int z=std::max(cz-1,0);z<=std::min(cz+1,nz-1);++z)for(int y=std::max(cy-1,0);y<=std::min(cy+1,ny-1);++y)for(int x=std::max(cx-1,0);x<=std::min(cx+1,nx-1);++x){
            const float* c=&zeroGrid[((size_t(z)*ny+y)*nx+x)*4];sum[0]+=c[0];sum[1]+=c[1];sum[2]+=c[2];total+=c[3];}
        PhVec3 delta(0,lift,0);
        if(total>=8){PhVec3 centroid((sum[0]-p.x)/(total-1),(sum[1]-p.y)/(total-1),(sum[2]-p.z)/(total-1)),pull=(centroid-p)*(zeroCohesion*dt);
            float length=pull.magnitude();if(length>zeroPullLimit)pull*=zeroPullLimit/length;delta+=pull;}
        batch.ids.push_back(particles[i].id);batch.values.push_back(delta);}
    for(PhU32 i:inside){int cx,cy,cz;index(particles[i].position,cx,cy,cz);float* c=&zeroGrid[((size_t(cz)*ny+cy)*nx+cx)*4];c[0]=c[1]=c[2]=c[3]=0;}
    PhParticleUpdateData update;update.forceMode=PH_VELOCITY_CHANGE;update.numUpdates=PhU32(batch.ids.size());
    update.bufferId=batch.ids.data();update.bufferIdByteStride=sizeof(PhU32);
    update.bufferForce=&batch.values[0].x;update.bufferForceByteStride=sizeof(PhVec3);fluid->updateParticles(update);
}
