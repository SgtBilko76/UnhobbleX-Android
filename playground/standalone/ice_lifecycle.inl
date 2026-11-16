// Limit unusual solver impulses while freshly created overlapping ice settles.
// Once settled, explosions, storms and other physics act without this limit.
void stabilizeIce(){
    for(auto& b:boxes)if(!b.vacuumStored && b.kind==shooter::BodyKind::Ice && b.iceStabilize>0){
        PhVec3 current=b.actor->getGlobalPosition(),delta=current-b.icePrevious;float distance=delta.magnitude(),maxTravel=6.f*dt+.035f;
        if(distance>maxTravel){current=b.icePrevious+delta*(maxTravel/distance);b.actor->setGlobalPosition(current);}
        PhVec3 v=b.actor->getLinearVelocity()*.96f;float speed=v.magnitude();if(speed>6.f)v*=6.f/speed;b.actor->setLinearVelocity(v);
        b.actor->setAngularVelocity(b.actor->getAngularVelocity()*.94f);
        b.icePrevious=current;b.iceStabilize=std::max(0.f,b.iceStabilize-dt);
    }
}
// Between seconds 10 and 15, release surface droplets in small batches. If the
// pool is full, retain anything it cannot accept and retry on later steps.
void meltIce(){
    unsigned rebuilt=0;
    for(size_t i=boxes.size();i-->0;){auto& b=boxes[i];if(b.vacuumStored || b.kind!=shooter::BodyKind::Ice || !b.ice)continue;
        b.iceAge+=dt;if(b.iceAge<10.f)continue;
        auto& offsets=b.ice->waterOffsets;float duration=std::max(.001f,shooter::iceDuration-b.iceMeltStartAge);
        float fraction=std::clamp((b.iceAge-b.iceMeltStartAge)/duration,0.f,1.f);
        unsigned due=unsigned(ceilf(float(b.iceMeltStartCount)*fraction));unsigned remaining=due>b.iceMelted?due-b.iceMelted:0;
        std::array<Particle,64> batch{};unsigned n=std::min({remaining,unsigned(offsets.size()),unsigned(batch.size())});
        PhMat34 pose=b.actor->getGlobalPose();PhVec3 linear=b.actor->getLinearVelocity(),angular=b.actor->getAngularVelocity();
        for(unsigned j=0;j<n;++j){PhVec3 offset=offsets[j],direction(0,0,0);int axis=0;float best=-1;
            for(int k=0;k<3;++k){float ratio=fabsf(offset[k])/std::max(.01f,b.half[k]);if(ratio>best){best=ratio;axis=k;}}
            direction[axis]=offset[axis]>=0?1.f:-1.f;float support=-1e30f;for(const auto& vertex:b.ice->hull)support=std::max(support,vertex.dot(direction));
            PhVec3 outside=offset+direction*std::max(0.f,support-offset.dot(direction)+.12f);PhVec3 rotated=pose.M*outside;
            batch[j].position=pose.t+rotated;batch[j].velocity=linear+angular.cross(rotated)+(pose.M*direction)*.25f;}
        unsigned added=n?addWater(batch.data(),n):0;if(added){offsets.erase(offsets.begin(),offsets.begin()+added);b.iceMelted+=added;}
        if(offsets.empty()){removeBody(i);continue;}
        // Build a new immutable visual surface so the render thread never sees
        // vectors being edited. The original convex collider remains in use.
        if(!rebuilt && added && b.iceAge>=b.iceRebuildAt){auto surface=iceSurface(offsets,PhVec3(0,0,0));b.iceRebuildAt=b.iceAge+.5f;
            if(iceSurfaceConnected(surface)){auto old=b.ice;auto fresh=std::make_shared<IceMesh>(*old);fresh->triangles=std::move(surface);old->collision=nullptr;b.ice=std::move(fresh);++rebuilt;}}
    }
}
// A direct explosive hit partitions the saved water and rebuilds each surface.
// Children inherit the parent's age, pose, rotation and velocity.
void splitIce(PhActor* target){
    size_t index=boxes.size();unsigned total=0;for(size_t i=0;i<boxes.size();++i){if(boxes[i].kind==shooter::BodyKind::Ice)++total;if(boxes[i].actor==target)index=i;}
    if(index==boxes.size() || !boxes[index].ice)return;
    auto& parent=boxes[index];auto saved=parent.ice->waterOffsets;
    if(saved.size()<16 || total>=64){parent.iceAge=shooter::iceDuration;return;}
    int axis=parent.half.y>parent.half.x?1:0;if(parent.half.z>parent.half[axis])axis=2;
    std::sort(saved.begin(),saved.end(),[axis](const PhVec3& a,const PhVec3& b){return a[axis]<b[axis];});
    std::array<std::vector<PhVec3>,2> groups;groups[0].assign(saved.begin(),saved.begin()+saved.size()/2);groups[1].assign(saved.begin()+saved.size()/2,saved.end());
    std::array<PhVec3,2> centers{PhVec3(0,0,0),PhVec3(0,0,0)};std::array<std::shared_ptr<IceMesh>,2> meshes;
    for(unsigned j=0;j<2;++j){for(auto p:groups[j])centers[j]+=p;centers[j]/=float(groups[j].size());meshes[j]=cookIceMesh(groups[j],centers[j]);
        if(!meshes[j]){for(auto& mesh:meshes)if(mesh && mesh->collision){sdk->releaseConvexMesh(*mesh->collision);mesh->collision=nullptr;}parent.iceAge=shooter::iceDuration;return;}
        for(auto p:groups[j])meshes[j]->waterOffsets.push_back(p-centers[j]);orderIceSurface(meshes[j]->waterOffsets);}
    PhMat34 pose=parent.actor->getGlobalPose();PhVec3 linear=parent.actor->getLinearVelocity(),angular=parent.actor->getAngularVelocity();float age=parent.iceAge;
    std::array<Box,2> children;
    for(unsigned j=0;j<2;++j){PhVec3 half(.01f,.01f,.01f);for(const auto& p:meshes[j]->hull){half.x=std::max(half.x,fabsf(p.x));half.y=std::max(half.y,fabsf(p.y));half.z=std::max(half.z,fabsf(p.z));}
        PhConvexShapeDesc shape;shape.meshData=meshes[j]->collision;PhBodyDesc body;PhActorDesc desc;desc.body=&body;body.linearDamping=.15f;body.angularDamping=.5f;body.maxAngularVelocity=4;desc.density=180;desc.globalPose=pose;desc.globalPose.t=pose*centers[j];desc.shapes.pushBack(&shape);
        Box child{actor(desc),half,true,false,desc.globalPose};child.kind=shooter::BodyKind::Ice;child.ice=meshes[j];child.iceAge=age;child.iceMeltStartAge=std::max(10.f,age);child.iceRebuildAt=std::max(10.5f,age+.5f);child.iceMeltStartCount=unsigned(meshes[j]->waterOffsets.size());child.iceStabilize=.75f;child.icePrevious=desc.globalPose.t;child.home=desc.globalPose.t;
        PhVec3 offset=pose.M*centers[j];child.actor->setLinearVelocity(linear+angular.cross(offset));child.actor->setAngularVelocity(angular);children[j]=child;}
    removeBody(index);for(auto& child:children)boxes.push_back(std::move(child));
}
