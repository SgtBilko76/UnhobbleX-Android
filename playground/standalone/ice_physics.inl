// One bounded chunk per burst; water records and PhysX IDs are retired together.
void freezeWater(const watergun::Shot& shot){
    if(!shot.firing || shot.ammo!=watergun::Ammo::Ice)return;
    if(gameplayStep%2==0)emitIceSparks(shot);
    if(gameplayStep%8)return;
    PhVec3 hit;int index=-1;float range=55.f;
    if(trace(shot.origin,shot.direction,hit,index))range=std::min(range,(hit-shot.origin).magnitude());

    unsigned chunks=0;for(const auto& b:boxes)if(b.kind==shooter::BodyKind::Ice)++chunks;
    if(chunks>=64 || !fluid)return;
    PhVec3 center;float bestScore=1e30f;bool found=false;
    for(const auto& entry:water){if(entry.second.vacuumStored)continue;const PhVec3 p=entry.second.particle.position,d=p-shot.origin;float along=d.dot(shot.direction);
        if(along<.3f || along>=range)continue;float radius=.25f+along*.16f;
        float offAxis=(d-shot.direction*along).magnitudeSquared();if(offAxis>radius*radius)continue;float score=along+2.f*sqrtf(offAxis);if(score>=bestScore)continue;bestScore=score;center=p;found=true;}
    if(!found)return;
    std::vector<uint64_t> tokens;std::vector<PhVec3> positions;PhVec3 sum(0,0,0),velocity(0,0,0);
    for(const auto& entry:water){if(entry.second.vacuumStored)continue;const auto& p=entry.second.particle;if((p.position-center).magnitudeSquared()>3.f*3.f)continue;
        tokens.push_back(entry.first);positions.push_back(p.position);if(tokens.size()>=4096)break;}
    if(tokens.empty())return;
    auto group=connectedIcePatch(positions,shot.origin,shot.direction);if(group.empty())return;
    std::vector<uint64_t> selected;std::vector<PhVec3> connected;selected.reserve(group.size());connected.reserve(group.size());
    hasChilledWater=true;for(unsigned i:group){auto& r=water.at(tokens[i]);r.frost=std::min(1.f,r.frost+.34f*std::clamp(shot.strength,.5f,2.f));r.particle.frost=r.frost;
        if(r.frost>=.98f){selected.push_back(tokens[i]);connected.push_back(positions[i]);}}
    tokens.swap(selected);positions.swap(connected);
    // Fresh droplets can continue joining a puddle without delaying older,
    // fully chilled water indefinitely. Freeze one connected ready patch.
    if(tokens.empty())return;auto ready=connectedIcePatch(positions,shot.origin,shot.direction);if(ready.empty())return;
    selected.clear();connected.clear();for(unsigned i:ready){selected.push_back(tokens[i]);connected.push_back(positions[i]);sum+=positions[i];velocity+=water.at(tokens[i]).particle.velocity;}
    tokens.swap(selected);positions.swap(connected);
    sum/=float(tokens.size());velocity/=float(tokens.size());auto mesh=cookIceMesh(positions,sum);if(!mesh)return;for(auto p:positions)mesh->waterOffsets.push_back(p-sum);orderIceSurface(mesh->waterOffsets);std::vector<PhU32> ids;
    for(uint64_t token:tokens){auto it=water.find(token);if(it==water.end())continue;auto& record=it->second;
        if(record.asleep)noteAwake(it->first);else{ids.push_back(record.id);waterBirth[record.id]=0;waterQuiet[record.id]=0;}water.erase(it);}
    deleteWater(std::move(ids));
    PhVec3 half(.01f,.01f,.01f);for(const auto& p:mesh->hull){half.x=std::max(half.x,fabsf(p.x));half.y=std::max(half.y,fabsf(p.y));half.z=std::max(half.z,fabsf(p.z));}
    PhConvexShapeDesc shape;shape.meshData=mesh->collision;PhBodyDesc body;PhActorDesc desc;desc.body=&body;body.linearDamping=.15f;body.angularDamping=.5f;body.maxAngularVelocity=4;desc.density=180;desc.globalPose.t=sum;desc.shapes.pushBack(&shape);
    Box ice{actor(desc),half,true,false,desc.globalPose};ice.kind=shooter::BodyKind::Ice;ice.home=sum;ice.ice=mesh;ice.iceMeltStartCount=unsigned(mesh->waterOffsets.size());ice.iceStabilize=1.5f;ice.icePrevious=sum;float speed=velocity.magnitude();if(speed>4.f)velocity*=4.f/speed;ice.actor->setLinearVelocity(velocity);boxes.push_back(ice);
}
