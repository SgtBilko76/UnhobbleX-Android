// Included inside Physics. The Workshop hall east of the open floor. Shelving and
// benches stay fixed until a blast knocks them loose; boxes are loose bodies that
// burst into card panels when a blast or a hard landing wrecks them. Dust, smoke,
// fire, sparks and card flecks are visual-only: they never enter the rigid-body solver.
std::vector<workshop::Puff> shopPuffs;unsigned shopReleased=0,shopBroken=0,shopChunks=0,shopPuffCursor=0;uint32_t shopRandom=0x2545f491u;
unsigned shopPuffLimit()const{return executionLevel==3?6000u:3000u;}
unsigned shopChunkLimit()const{return executionLevel==3?1600u:executionLevel==2?500u:900u;}
float shopRand(){return shooter::random(shopRandom);}
PhVec3 shopScatter(){return PhVec3(shopRand()*2-1,shopRand()*2-1,shopRand()*2-1);}
PhVec3 shopDirection(){for(;;){PhVec3 d=shopScatter();float m=d.magnitudeSquared();if(m>.01f && m<=1)return d/sqrtf(m);}}
void shopBody(const workshop::Part& p){
    using K=shooter::BodyKind;const bool loose=p.role==workshop::Crate;
    PhBoxShapeDesc shape;shape.dimensions=p.half;PhActorDesc d;d.globalPose.t=p.center;d.shapes.pushBack(&shape);
    PhBodyDesc body;if(loose){body.angularDamping=.1f;body.linearDamping=.02f;d.body=&body;d.density=workshop::density(p.role);}
    Box b{actor(d),p.half,loose,false,d.globalPose};
    b.kind=loose?K::Crate:workshop::structural(p.role)?K::ShelfPart:K::Workshop;b.demo=workshop::Station;b.tint=p.tint;b.home=p.center;
    b.shopRole=p.role;b.shopRow=p.row;b.shopSlot=p.slot;b.shopLevel=p.level;b.health=loose?60.f:100.f;boxes.push_back(b);
}
void buildWorkshop(){
    using K=shooter::BodyKind;constexpr int s=workshop::Station;
    shopPuffs.clear();shopReleased=shopBroken=shopChunks=shopPuffCursor=0;shopRandom=0x2545f491u;
    // Grass bridge from the open floor's east edge to the hall's open side, railed like the others.
    const float x0=openfloor::center().x+openfloor::half,x1=workshop::westOuter(),bx=(x0+x1)*.5f,bh=(x1-x0)*.5f;
    demoBox({bx,-.25f,workshop::bridgeZ},{bh,.25f,openfloor::bridgeHalf},K::ZeroShell,s);
    for(float side:{-1.f,1.f})demoBox({bx,.75f,workshop::bridgeZ+side*openfloor::bridgeHalf},{bh,.75f,.1f},K::DemoFrame,s);
    for(const auto& p:workshop::layout())shopBody(p);
}
void shopPuff(workshop::PuffKind kind,PhVec3 position,PhVec3 velocity,float size,float grow,float life,float r,float g,float b,float a){
    workshop::Puff p;p.kind=kind;p.position=position;p.velocity=velocity;p.size=size;p.grow=grow;p.life=life;p.r=r;p.g=g;p.b=b;p.a=a;
    p.angle=shopRand()*6.2831853f;p.spin=(shopRand()-.5f)*(kind==workshop::Fleck?16.f:1.2f);
    // Full: the oldest-written slot is reused, so a long fight keeps a fixed budget.
    if(shopPuffs.size()<shopPuffLimit())shopPuffs.push_back(p);else{shopPuffs[shopPuffCursor%shopPuffs.size()]=p;++shopPuffCursor;}
}
// Fireball, flash, smoke column, a dust ring along the floor and a spray of sparks.
void shopBlastPuffs(PhVec3 point,float radius,float power){
    using namespace workshop;const float root=sqrtf(power);
    shopPuff(Flash,point,{0,0,0},radius*.55f,radius*3.5f,.14f,1.f,.86f,.58f,1);
    for(int i=0,n=int(8+8*root);i<n;++i){PhVec3 d=shopDirection();d.y=fabsf(d.y)*.7f+.15f;
        shopPuff(Fire,point+d*.25f,d*((3.5f+shopRand()*5.5f)*root),.45f+shopRand()*.5f,2.2f+shopRand()*1.6f,.28f+shopRand()*.32f,1.f,.48f+shopRand()*.3f,.12f,.9f);}
    for(int i=0,n=int(10+8*root);i<n;++i){PhVec3 d=shopDirection();float shade=.13f+shopRand()*.12f;
        shopPuff(Smoke,point+d*(.3f+shopRand()*.8f),d*(1.4f+shopRand()*2.f)+PhVec3(0,.8f+shopRand()*1.2f,0),.7f+shopRand()*.6f,.9f+shopRand()*.7f,2.6f+shopRand()*2.2f,shade,shade*.96f,shade*.92f,.62f);}
    // Near the floor the blast also lifts a ring of dust that rolls outward.
    float floorY=0;if(point.y-floorY<radius*.9f)for(int i=0,n=int(14+10*root);i<n;++i){float a=float(i)/float(n)*6.2831853f+shopRand()*.3f;PhVec3 d(cosf(a),0,sinf(a));
        float shade=.55f+shopRand()*.1f;shopPuff(Dust,PhVec3(point.x,floorY+.35f,point.z)+d*(.3f+shopRand()*.6f),d*((5.f+shopRand()*4.f)*root)+PhVec3(0,.4f,0),.55f+shopRand()*.35f,1.4f+shopRand()*.8f,1.8f+shopRand()*1.4f,shade,shade*.96f,shade*.9f,.5f);}
    for(int i=0,n=int(26*root);i<n;++i){PhVec3 d=shopDirection();d.y=d.y*.8f+.35f;d.normalize();
        shopPuff(Spark,point+d*.15f,d*(9.f+shopRand()*16.f),.05f,0,.5f+shopRand()*.7f,1.f,.62f+shopRand()*.3f,.25f,1);}
}
// A fixed shelf part becomes a loose body where it stands.
void releaseShopPart(size_t index){
    Box& b=boxes[index];if(b.dynamic)return;PhMat34 pose=b.actor->getGlobalPose();scene->releaseActor(*b.actor);
    // A hair smaller than the slot it filled, so loose neighbours do not start interpenetrating.
    PhVec3 half=b.half*.97f;PhBoxShapeDesc shape;shape.dimensions=half;PhBodyDesc body;body.angularDamping=.12f;body.linearDamping=.03f;
    PhActorDesc d;d.globalPose=pose;d.shapes.pushBack(&shape);d.body=&body;d.density=workshop::density(b.shopRole);
    b.actor=actor(d);b.half=half;b.dynamic=true;b.renderPose=pose;++shopReleased;
    b.actor->setAngularVelocity(shopScatter()*.5f);
    if(workshop::steel(b.shopRole))for(int i=0;i<4;++i){PhVec3 v=shopDirection()*(4.f+shopRand()*6.f);v.y=fabsf(v.y)+1;
        shopPuff(workshop::Spark,pose.t+shopScatter()*.3f,v,.05f,0,.35f+shopRand()*.45f,1.f,.7f,.3f,1);}
}
void shopChunk(const PhMat34& pose,PhVec3 half,int tint,PhVec3 velocity,PhVec3 spin,float life){
    PhBoxShapeDesc shape;shape.dimensions=half;PhBodyDesc body;body.angularDamping=.3f;body.linearDamping=.08f;
    PhActorDesc d;d.globalPose=pose;d.shapes.pushBack(&shape);d.body=&body;d.density=workshop::density(workshop::Chunk);
    Box b{actor(d),half,true,false,pose};b.kind=shooter::BodyKind::CrateChunk;b.demo=workshop::Station;b.tint=tint;b.shopRole=workshop::Chunk;b.life=life;b.home=pose.t;
    b.actor->setLinearVelocity(velocity);b.actor->setAngularVelocity(spin);boxes.push_back(b);++shopChunks;
}
void makeChunkRoom(unsigned needed){
    unsigned live=0;for(const auto& b:boxes)live+=b.kind==shooter::BodyKind::CrateChunk;
    const unsigned limit=shopChunkLimit();if(live+needed<=limit)return;unsigned remove=std::min(live,live+needed-limit);
    // Bodies keep their creation order, so the oldest pieces go first.
    for(size_t i=0;i<boxes.size() && remove;)if(boxes[i].kind==shooter::BodyKind::CrateChunk && !boxes[i].vacuumStored){removeBody(i);--remove;}else ++i;
}
// A box bursts along its seams: each face becomes a card panel (long faces tear in two),
// anything packed inside spills out, and dust and card flecks fly.
void burstCrate(size_t index){
    Box crate=boxes[index];const PhMat34 pose=crate.actor->getGlobalPose();const PhVec3 velocity=crate.actor->getLinearVelocity(),spin=crate.actor->getAngularVelocity();
    removeBody(index);++shopBroken;makeChunkRoom(14);
    const PhVec3 h=crate.half;const float card=std::min(.024f,std::min({h.x,h.y,h.z})*.3f);float tr,tg,tb;workshop::unpack(crate.tint,tr,tg,tb);
    for(int axis=0;axis<3;++axis)for(float side:{-1.f,1.f}){
        const int a=(axis+1)%3,b=(axis+2)%3,split=h[a]>=h[b]?a:b;const int pieces=h[split]>.32f?2:1;
        for(int piece=0;piece<pieces;++piece){PhVec3 local(0,0,0),half;local[axis]=side*(h[axis]-card);half[axis]=card;half[a]=std::max(card,h[a]-card);half[b]=std::max(card,h[b]-card);
            if(pieces==2){half[split]*=.5f;local[split]=(piece?1.f:-1.f)*half[split];}
            PhVec3 normal(0,0,0);normal[axis]=side;PhMat34 at=pose;at.t=pose*local;PhVec3 out=pose.M*normal;
            float shade=.88f+shopRand()*.16f;int tint=workshop::pack(tr*shade,tg*shade,tb*shade);
            shopChunk(at,half,tint,velocity+out*(1.6f+shopRand()*2.6f)+shopScatter()*.8f,spin+shopScatter()*6.f,10.f+shopRand()*6.f);}
    }
    // Workshop stock: a couple of small parts in dull steel or coloured plastic.
    if(h.x>.22f && h.y>.22f && h.z>.22f)for(int i=0,n=1+int(shopRand()*2.5f);i<n;++i){PhVec3 half(.06f+shopRand()*.08f,.05f+shopRand()*.07f,.06f+shopRand()*.08f);
        static const float stock[4][3]={{.34f,.36f,.39f},{.24f,.26f,.29f},{.72f,.20f,.14f},{.18f,.36f,.62f}};const float* c=stock[unsigned(shopRand()*4)%4];
        PhMat34 at=pose;at.t=pose*PhVec3(shopScatter().x*h.x*.4f,shopScatter().y*h.y*.4f,shopScatter().z*h.z*.4f);
        shopChunk(at,half,workshop::pack(c[0],c[1],c[2]),velocity+shopScatter()*2.f,shopScatter()*8.f,12.f+shopRand()*6.f);}
    const float size=std::max(.35f,h.magnitude()*.7f);
    for(int i=0;i<7;++i){float light=.62f+shopRand()*.12f;
        shopPuff(workshop::Dust,pose.t+shopScatter()*size*.5f,velocity*.3f+shopDirection()*(1.2f+shopRand()*1.8f),size*(.6f+shopRand()*.4f),size*.9f,1.3f+shopRand()*1.3f,
            light*.55f+tr*.45f,light*.55f+tg*.45f,light*.55f+tb*.45f,.42f);}
    for(int i=0;i<16;++i){PhVec3 d=shopDirection();d.y=fabsf(d.y)*.8f+.2f;float shade=.8f+shopRand()*.3f;
        shopPuff(workshop::Fleck,pose.t+shopScatter()*size*.4f,velocity*.5f+d*(2.5f+shopRand()*4.5f),.045f+shopRand()*.05f,0,4.5f+shopRand()*3.f,tr*shade,tg*shade,tb*shade,1);}
}
// A blast in or near the hall: fixed parts it reaches come loose (a lost upright drops
// both bays it holds, a lost beam drops its deck, a bench goes as one), boxes take damage
// and burst, and whatever was resting on fallen shelving wakes up.
void blastWorkshop(PhVec3 point,float radius,float strength){
    using K=shooter::BodyKind;using namespace workshop;if(!nearHall(point,radius))return;
    const float power=std::clamp(strength/15.f,.25f,3.f),reach=radius*.8f*std::min(1.5f,sqrtf(power));
    auto gap=[](const Box& b,PhVec3 p){PhVec3 c=b.home;PhVec3 q(std::clamp(p.x,c.x-b.half.x,c.x+b.half.x),std::clamp(p.y,c.y-b.half.y,c.y+b.half.y),std::clamp(p.z,c.z-b.half.z,c.z+b.half.z));return (p-q).magnitude();};
    bool posts[5][9]{},bays[5][8][4]{},benches[2]{};std::vector<char> loose(boxes.size(),0);
    for(size_t i=0;i<boxes.size();++i){const Box& b=boxes[i];if(b.kind!=K::ShelfPart || b.dynamic)continue;
        if(gap(b,point)>=(b.shopRole==Upright?reach*.7f:reach))continue;loose[i]=1;
        if(b.shopRole==Upright && b.shopRow>=0 && b.shopRow<5 && b.shopSlot>=0 && b.shopSlot<9)posts[b.shopRow][b.shopSlot]=true;
        if(b.shopRole==Beam && b.shopRow>=0 && b.shopRow<5 && b.shopSlot>=0 && b.shopSlot<8 && b.shopLevel<4)bays[b.shopRow][b.shopSlot][b.shopLevel]=true;
        if(b.shopRole==Bench && b.shopRow>=100 && b.shopRow<102)benches[b.shopRow-100]=true;}
    for(size_t i=0;i<boxes.size();++i){const Box& b=boxes[i];if(b.kind!=K::ShelfPart || b.dynamic || loose[i])continue;
        const int row=b.shopRow,slot=b.shopSlot;
        if((b.shopRole==Deck || b.shopRole==Beam) && row>=0 && row<5 && slot>=0 && slot<8)
            loose[i]=posts[row][slot] || posts[row][slot+1] || (b.shopRole==Deck && b.shopLevel<4 && bays[row][slot][b.shopLevel]);
        else if(b.shopRole==Bench && row>=100 && row<102)loose[i]=benches[row-100];}
    // Free them, and remember where things may now be resting on nothing.
    struct Region{PhVec3 low,high;};std::vector<Region> fallen;
    for(size_t i=0;i<boxes.size();++i)if(loose[i]){const Box& b=boxes[i];fallen.push_back({b.home-b.half-PhVec3(.3f,.2f,.3f),b.home+b.half+PhVec3(.3f,4.5f,.3f)});releaseShopPart(i);}
    if(!fallen.empty())for(auto& b:boxes){if(!b.dynamic || b.demo!=Station || b.vacuumStored)continue;PhVec3 p=b.actor->getGlobalPosition();
        for(const auto& r:fallen)if(p.x>r.low.x && p.y>r.low.y && p.z>r.low.z && p.x<r.high.x && p.y<r.high.y && p.z<r.high.z){b.actor->wakeUp(.4f);break;}}
    // Boxes: closer means more damage; a wrecked box bursts, the rest are thrown by the blast field.
    std::vector<PhActor*> burst;
    for(size_t i=0;i<boxes.size();++i){Box& b=boxes[i];if(b.kind!=K::Crate || b.vacuumStored)continue;
        float d=std::max(0.f,(b.actor->getGlobalPosition()-point).magnitude()-b.half.magnitude()*.5f);if(d>=radius)continue;
        b.health-=150.f*power*(1-d/radius);if(b.health<=0)burst.push_back(b.actor);else b.actor->wakeUp(.4f);}
    shopBlastPuffs(point,radius,power);burstCrates(burst);
}
// Making room for new pieces can remove old ones, so boxes are found again by body.
void burstCrates(const std::vector<PhActor*>& doomed){
    for(PhActor* a:doomed)for(size_t i=0;i<boxes.size();++i)if(boxes[i].actor==a){burstCrate(i);break;}
}
void stepShopPuffs(){
    using namespace workshop;if(shopPuffs.empty())return;
    for(size_t i=shopPuffs.size();i-->0;){auto& p=shopPuffs[i];p.age+=dt;
        if(p.age>=p.life){p=shopPuffs.back();shopPuffs.pop_back();continue;}
        p.angle+=p.spin*dt;p.size+=p.grow*dt*std::max(0.f,1.f-p.age/p.life);
        if(p.kind==Flash)continue;
        if(p.kind==Dust){p.velocity*=keepPerStep(.92f);p.velocity.y+=.35f*dt;}
        else if(p.kind==Smoke){p.velocity*=keepPerStep(.95f);p.velocity.y=std::min(3.2f,p.velocity.y+2.f*dt);}
        else if(p.kind==Fire){p.velocity*=keepPerStep(.87f);p.velocity.y+=3.f*dt;}
        else if(p.kind==Spark || p.kind==Fleck){
            if(p.resting)continue;
            if(p.kind==Spark)p.velocity.y-=worldGravity*dt;
            else{p.velocity.y-=worldGravity*.5f*dt;p.velocity*=keepPerStep(.94f);p.velocity.x+=sinf(p.age*7.f+p.angle)*2.f*dt;p.velocity.z+=cosf(p.age*6.f+p.angle)*2.f*dt;}
            PhVec3 move=p.velocity*dt;float length=move.magnitude();if(length<1e-5f)continue;PhVec3 hit,normal;
            if(scene->raycast(p.position,move/length,length+.02f,hit,normal,playerCollider)){
                if(p.kind==Fleck && normal.y>.5f){p.position=hit+normal*.01f;p.velocity=PhVec3(0,0,0);p.resting=true;continue;}
                float into=p.velocity.dot(normal);p.velocity=(p.velocity-normal*(2*into))*(p.kind==Spark?.38f:.25f);p.position=hit+normal*.02f;continue;}
            p.position+=move;if(p.position.y<-60)p.age=p.life;continue;}
        p.position+=p.velocity*dt;
        // Smoke and dust stay above the hall floor.
        if(inside(p.position) && p.position.y<p.size*.3f){p.position.y=p.size*.3f;if(p.velocity.y<0)p.velocity.y=0;}
    }
}
// Hard landings: a box that loses a lot of speed in one step took a knock. Blasts only
// add speed, so they never count; a fall from the top shelf is enough to split one.
void stepWorkshop(){
    using K=shooter::BodyKind;if(activeScene!=SceneKind::Legacy)return;std::vector<PhActor*> burst;
    for(size_t i=0;i<boxes.size();++i){Box& b=boxes[i];if(b.kind!=K::Crate || b.vacuumStored)continue;
        if(b.actor->isSleeping()){b.shopSpeed=0;continue;}
        float speed=b.actor->getLinearVelocity().magnitude(),lost=b.shopSpeed-speed;b.shopSpeed=speed;if(lost<=7.f)continue;
        b.health-=(lost-7.f)*9.f;PhVec3 p=b.actor->getGlobalPosition();
        if(lost>9.f)for(int k=0;k<2;++k){float light=.6f+shopRand()*.1f;shopPuff(workshop::Dust,p-PhVec3(0,b.half.y*.7f,0)+shopScatter()*.2f,shopDirection()*1.2f,.35f,.8f,1.f+shopRand(),light,light*.97f,light*.92f,.35f);}
        if(b.health<=0)burst.push_back(b.actor);}
    burstCrates(burst);stepShopPuffs();
}
