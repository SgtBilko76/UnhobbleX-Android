void addGlassPanel(unsigned panel){
    PhBoxShapeDesc shape;shape.dimensions=PhVec3(glass::width(panel)*.5f,glass::height(panel)*.5f,.15f);
    PhActorDesc d;d.globalPose=glass::pose(panel);d.shapes.pushBack(&shape);Box b{actor(d),shape.dimensions,false,false,d.globalPose};
    b.kind=shooter::BodyKind::DemoGlass;b.demo=panel<4?int(demos::Tank):16;b.glassPanel=int(panel);boxes.push_back(b);
}
void ensureGlass(){
    if(!glassCache.ready){glass::make(glassCache);glassCache.ready=true;}
}
void shatterGlass(unsigned panel,PhVec3 impact,PhVec3 impulse){
    if(panel>=glass::paneCount || (brokenGlass&(1u<<panel)))return;
    auto found=std::find_if(boxes.begin(),boxes.end(),[&](const Box& b){return b.kind==shooter::BodyKind::DemoGlass && b.glassPanel==int(panel);});
    if(found==boxes.end())return;
    PhMat34 pose=glass::pose(panel);uint32_t random=1931+panel*76543+stepNumber*19;
    auto generated=glass::fracture(panel,pose%impact,random);
    std::vector<std::shared_ptr<glass::Piece>> pieces;pieces.reserve(generated.size());for(auto& piece:generated)pieces.push_back(std::make_shared<glass::Piece>(std::move(piece)));
    require(!pieces.empty(),"Could not create glass fracture shapes.");
    scene->releaseActor(*found->actor);boxes.erase(found);brokenGlass|=1u<<panel;
    for(unsigned i=0;i<pieces.size();++i){const auto& p=*pieces[i];
        PhBoxShapeDesc shape;glass::shardBox(p,shape.dimensions,shape.localPose);PhBodyDesc body;body.mass=std::clamp(p.area*2.f,.08f,8.f);body.angularDamping=.08f;body.linearDamping=.035f;
        PhActorDesc d;d.body=&body;d.globalPose=pose;d.globalPose.t=pose*p.offset;d.shapes.pushBack(&shape);
        Box shard{actor(d),p.half,true,false,d.globalPose};shard.kind=shooter::BodyKind::GlassShard;shard.demo=panel<4?int(demos::Tank):16;shard.glassPanel=int(panel);shard.glassPiece=int(i);shard.glassShape=pieces[i];shard.life=0;shard.bornStep=gameplayStep;
        PhVec3 radial=d.globalPose.t-impact;float distance=radial.magnitude();if(distance>.01f)radial/=distance;
        PhVec3 velocity=impulse*(.45f+.55f*std::max(0.f,1-distance/10))+radial*(1.6f+shooter::random(random)*2.4f)+PhVec3(0,.7f+shooter::random(random),0);
        shard.actor->setLinearVelocity(velocity);shard.actor->setAngularVelocity({shooter::random(random)*5-2.5f,shooter::random(random)*5-2.5f,shooter::random(random)*5-2.5f});boxes.push_back(shard);++glassShardsCreated;
    }
    glassCache.fractures.insert(glassCache.fractures.end(),pieces.begin(),pieces.end());
    wakeWaterNear(pose.t,8);
    if(logFile){fprintf(logFile,"Glass panel %u shattered into %u CPU box-collision shards; collider removed.\n",panel,unsigned(pieces.size()));fflush(logFile);}
}
// Settled shards cost nothing: a couple of seconds after breaking they get extra damping (they were
// sliding on for ages and never reached the SDK's own sleep test), then slow ones are put to sleep.
// Any contact wakes them again.
void settleGlass(){
    if(!brokenGlass)return;
    for(auto& b:boxes){if(b.vacuumStored || (b.kind!=shooter::BodyKind::GlassShard && b.kind!=shooter::BodyKind::GlassRabbitShard))continue;
        if(!b.glassSettled){if(gameplayStep-b.bornStep>=120){b.actor->setLinearDamping(.8f);b.actor->setAngularDamping(1.f);b.glassSettled=true;}continue;}
        if(gameplayStep%6==0 && !b.actor->isSleeping() && b.actor->getLinearVelocity().magnitudeSquared()<.25f && b.actor->getAngularVelocity().magnitudeSquared()<.36f)b.actor->putToSleep();}
}
void trimGlassBudget(){
    // Water pressure must not silently erase shards on the playable floor.
    // Deep-floor cleanup still removes anything that falls off the map.
}
bool glassRabbitRay(const Box& b,PhVec3 origin,PhVec3 direction,float& nearest){
    constexpr float scale=1.68720746f;PhMat34 pose=b.actor->getGlobalPose();PhVec3 localOrigin=(pose%origin)/scale,localDirection;pose.M.multiplyByTranspose(direction,localDirection);
    PhVec3 hit;if(!watergun::raycast(rabbit,localOrigin,localDirection,hit,false))return false;
    float distance=(hit-localOrigin).magnitude()*scale;if(distance>=nearest)return false;nearest=distance;return true;
}
void ensureGlassRabbitPieces(){
    if(!glassRabbitPieces.empty())return;
    constexpr float scale=1.68720746f,cell=1.15f;std::map<std::array<int,3>,std::vector<PhVec3>> groups;
    for(size_t i=0;i<rabbit.indices.size();i+=3){PhVec3 a=rabbit.vertices[rabbit.indices[i]]*scale,b=rabbit.vertices[rabbit.indices[i+1]]*scale,c=rabbit.vertices[rabbit.indices[i+2]]*scale,mid=(a+b+c)/3.f;
        auto& tris=groups[{int(floorf(mid.x/cell)),int(floorf(mid.y/cell)),int(floorf(mid.z/cell))}];tris.insert(tris.end(),{a,b,c});}
    for(const auto& group:groups){const auto& points=group.second;PhVec3 lo(1e9f,1e9f,1e9f),hi(-1e9f,-1e9f,-1e9f),normal(0,0,0);
        for(auto p:points){lo.min(p);hi.max(p);}for(size_t i=0;i<points.size();i+=3)normal+=(points[i+1]-points[i]).cross(points[i+2]-points[i]);
        if(normal.magnitudeSquared()<1e-8f)normal=PhVec3(0,1,0);else normal.normalize();
        auto piece=std::make_shared<RabbitGlassShard>();piece->center=(lo+hi)*.5f;
        std::vector<PhVec3> samples;for(int x=-1;x<=1;++x)for(int y=-1;y<=1;++y)for(int z=-1;z<=1;++z){if(!x && !y && !z)continue;
            PhVec3 direction{float(x),float(y),float(z)};float best=-1e30f;PhVec3 extreme;
            for(auto p:points){float d=p.dot(direction);if(d>best){best=d;extreme=p-piece->center;}}
            samples.push_back(extreme+normal*.12f);samples.push_back(extreme-normal*.12f);}
        PhConvexMeshDesc desc;desc.numVertices=PhU32(samples.size());desc.points=samples.data();desc.pointStrideBytes=sizeof(PhVec3);desc.flags=PH_CF_COMPUTE_CONVEX;
        piece->collision=sdk->createConvexMesh(desc);
        PhConvexMeshDesc cooked;if(piece->collision && piece->collision->saveToDesc(cooked) && cooked.points && cooked.triangles && cooked.numTriangles){
            for(PhU32 i=0;i<cooked.numTriangles;++i){const unsigned char* face=(const unsigned char*)cooked.triangles+size_t(i)*cooked.triangleStrideBytes;
                for(unsigned j=0;j<3;++j){PhU32 index=0;if(cooked.flags&PH_CF_16_BIT_INDICES){PhU16 v;memcpy(&v,face+j*2,2);index=v;}else memcpy(&index,face+j*4,4);
                    require(index<cooked.numVertices,"Invalid glass rabbit convex index.");PhVec3 p;memcpy(&p,(const unsigned char*)cooked.points+size_t(index)*cooked.pointStrideBytes,sizeof p);piece->triangles.push_back(p);
                    piece->half.x=std::max(piece->half.x,fabsf(p.x));piece->half.y=std::max(piece->half.y,fabsf(p.y));piece->half.z=std::max(piece->half.z,fabsf(p.z));}}
        }else{
            if(piece->collision){sdk->releaseConvexMesh(*piece->collision);piece->collision=nullptr;}
            piece->half=(hi-lo)*.5f+PhVec3(.12f,.12f,.12f);PhVec3 h=piece->half;
            PhVec3 v[]={{-h.x,-h.y,-h.z},{h.x,-h.y,-h.z},{h.x,h.y,-h.z},{-h.x,h.y,-h.z},{-h.x,-h.y,h.z},{h.x,-h.y,h.z},{h.x,h.y,h.z},{-h.x,h.y,h.z}};
            const int faces[]={0,2,1,0,3,2,4,5,6,4,6,7,0,1,5,0,5,4,3,7,6,3,6,2,0,4,7,0,7,3,1,2,6,1,6,5};for(int index:faces)piece->triangles.push_back(v[index]);
        }
        glassRabbitPieces.push_back(std::move(piece));}
}
void shatterGlassRabbit(PhVec3 impact,PhVec3 impulse){
    auto found=std::find_if(boxes.begin(),boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::GlassRabbit;});if(found==boxes.end())return;
    PhMat34 pose=found->actor->getGlobalPose();scene->releaseActor(*found->actor);boxes.erase(found);brokenGlass|=1u<<glass::paneCount;
    uint32_t random=0x4e8d3u+stepNumber*19;for(const auto& mesh:glassRabbitPieces){PhVec3 half=mesh->half;
        PhBoxShapeDesc boxShape;boxShape.dimensions=half;PhConvexShapeDesc convexShape;convexShape.meshData=mesh->collision;
        PhBodyDesc body;body.mass=std::clamp(half.x*half.y*half.z*3.f,.08f,4.f);body.angularDamping=.08f;body.linearDamping=.035f;
        PhActorDesc d;d.body=&body;d.globalPose=pose;d.globalPose.t=pose*mesh->center;d.shapes.pushBack(mesh->collision?static_cast<PhShapeDesc*>(&convexShape):static_cast<PhShapeDesc*>(&boxShape));
        Box shard{actor(d),half,true,false,d.globalPose};shard.kind=shooter::BodyKind::GlassRabbitShard;shard.demo=int(demos::Rabbit);shard.rabbitShard=mesh;shard.bornStep=gameplayStep;
        PhVec3 radial=d.globalPose.t-impact;float dist=radial.magnitude();if(dist>.01f)radial/=dist;
        shard.actor->setLinearVelocity(impulse*.45f+radial*(1.6f+shooter::random(random)*2.4f)+PhVec3(0,.7f,0));shard.actor->setAngularVelocity({shooter::random(random)*5-2.5f,shooter::random(random)*5-2.5f,shooter::random(random)*5-2.5f});boxes.push_back(std::move(shard));++glassShardsCreated;}
    wakeWaterNear(pose.t,8);if(logFile){fprintf(logFile,"Glass rabbit shattered into %u closed physical fragments.\n",unsigned(glassRabbitPieces.size()));fflush(logFile);}
}
void blastGlass(PhVec3 center,float radius,bool inward,PhVec3 bias=PhVec3(0,0,0)){
    std::array<bool,glass::paneCount> hit{};float reach=radius*(inward?.95f:.85f);
    for(const auto& b:boxes)if(b.kind==shooter::BodyKind::DemoGlass){PhMat34 pose=b.actor->getGlobalPose();PhVec3 p=pose%center,q(std::clamp(p.x,-b.half.x,b.half.x),std::clamp(p.y,-b.half.y,b.half.y),std::clamp(p.z,-b.half.z,b.half.z));
        if((pose*q-center).magnitudeSquared()<reach*reach)hit[size_t(b.glassPanel)]=true;}
    for(unsigned panel=0;panel<glass::paneCount;++panel)if(hit[panel]){PhVec3 delta=glass::pose(panel).t-center;if(delta.magnitudeSquared()>0)delta.normalize();if(inward)delta=-delta;shatterGlass(panel,center,delta*5+bias);}
    for(const auto& b:boxes)if(b.kind==shooter::BodyKind::GlassRabbit){PhVec3 closest=b.actor->getGlobalPosition()+PhVec3(0,4.5f,0);if((closest-center).magnitude()<radius+3.f){shatterGlassRabbit(center,bias);break;}}

}
void glassImpacts(){
    // Swept tests run between completed SDK steps, so fast projectiles cannot
    // tunnel through a pane before its collider is replaced by real shards.
    struct Impact{bool hit=false;PhVec3 point{0,0,0},impulse{0,0,0};};std::array<Impact,glass::paneCount> hits{};
    for(const auto& pane:boxes)if(pane.kind==shooter::BodyKind::DemoGlass){PhMat34 panePose=pane.actor->getGlobalPose();
        for(const auto& b:boxes)if(b.dynamic && b.kind!=shooter::BodyKind::GlassShard && !b.actor->readBodyFlag(PH_BF_KINEMATIC)){
            PhVec3 velocity=b.actor->getLinearVelocity(),position=b.actor->getGlobalPosition();PhVec3 localVelocity;panePose.M.multiplyByTranspose(velocity,localVelocity);float normalSpeed=fabsf(localVelocity.z);
            if(normalSpeed<4.5f || normalSpeed*b.actor->getMass()<10 || localVelocity.z*(panePose%position).z>=0)continue;
            PhMat33 world=b.actor->getGlobalOrientation(),r;for(int a=0;a<3;++a)for(int c=0;c<3;++c){r(a,c)=0;for(int k=0;k<3;++k)r(a,c)+=panePose.M(k,a)*world(k,c);}PhVec3 bound;
            for(int a=0;a<3;++a)bound[a]=fabsf(r(a,0))*b.half.x+fabsf(r(a,1))*b.half.y+fabsf(r(a,2))*b.half.z;
            float speed=velocity.magnitude(),travel=speed*dt+.02f;if(!shooter::boxRay(position,velocity/speed,pane.actor->getGlobalPose(),pane.half+bound,travel))continue;
            auto& h=hits[size_t(pane.glassPanel)];h.hit=true;h.point=position+velocity/speed*travel;h.impulse=velocity*.35f;break;
        }
    }
    for(unsigned i=0;i<glass::paneCount;++i)if(hits[i].hit)shatterGlass(i,hits[i].point,hits[i].impulse);
    auto rabbitBody=std::find_if(boxes.begin(),boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::GlassRabbit;});
    if(rabbitBody!=boxes.end())for(const auto& b:boxes)if(b.dynamic && b.kind!=shooter::BodyKind::GlassShard && b.kind!=shooter::BodyKind::GlassRabbitShard && !b.actor->readBodyFlag(PH_BF_KINEMATIC)){
        PhVec3 v=b.actor->getLinearVelocity();float speed=v.magnitude();if(speed<4.5f || speed*b.actor->getMass()<10)continue;
        PhVec3 p=b.actor->getGlobalPosition();float distance=speed*dt+b.half.magnitude()+.05f;
        if(glassRabbitRay(*rabbitBody,p,v/speed,distance)){shatterGlassRabbit(p+v/speed*distance,v*.35f);break;}}
}
