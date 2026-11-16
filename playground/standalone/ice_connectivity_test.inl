void iceConnectivityTest(){
    if(!physics.rabbitAvailable)return;physics.mode(false,1);physics.reset(6000,SceneKind::Rabbit,true,true);
    std::vector<Particle> drops;for(int group=0;group<2;++group)for(int y=0;y<4;++y)for(int z=0;z<4;++z)for(int x=0;x<4;++x){Particle p{};p.position=PhVec3(30+group*1.6f+x*.14f,3+y*.14f,z*.14f);drops.push_back(p);}
    require(physics.addWater(drops.data(),unsigned(drops.size()))==drops.size(),"Could not seed separated water patches.");physics.step(false);physics.gameplayStep=24;
    watergun::Shot shot;shot.firing=true;shot.ammo=watergun::Ammo::Ice;shot.origin=PhVec3(30.2f,6,.2f);shot.direction=PhVec3(0,-1,0);
    size_t before=physics.water.size();for(int i=0;i<3;++i)physics.freezeWater(shot);
    auto ice=std::find_if(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Ice && b.ice;});
    require(ice!=physics.boxes.end() && ice->ice->waterOffsets.size()>=24 && ice->ice->waterOffsets.size()<=64 && physics.water.size()==before-ice->ice->waterOffsets.size(),"Separated water patches were frozen into one actor.");
    using Key=std::array<int,3>;std::map<Key,unsigned> vertices;std::vector<unsigned> parent;
    auto vertex=[&](PhVec3 p){Key key{int(lroundf(p.x*10000)),int(lroundf(p.y*10000)),int(lroundf(p.z*10000))};auto it=vertices.find(key);if(it!=vertices.end())return it->second;unsigned id=unsigned(parent.size());vertices[key]=id;parent.push_back(id);return id;};
    auto root=[&](unsigned id){while(parent[id]!=id){parent[id]=parent[parent[id]];id=parent[id];}return id;};
    const auto& mesh=ice->ice->triangles;for(size_t i=0;i+2<mesh.size();i+=3){unsigned a=vertex(mesh[i]),b=vertex(mesh[i+1]),c=vertex(mesh[i+2]);parent[root(b)]=root(a);parent[root(c)]=root(a);}
    unsigned components=0;for(unsigned i=0;i<parent.size();++i)if(root(i)==i)++components;
    require(components==1 && physics.iceSurfaceConnected(mesh),"One ice actor contains disconnected mesh islands.");
    std::vector<PhVec3> distant;for(const auto& p:drops)distant.push_back(p.position);auto disconnected=physics.iceSurface(distant,PhVec3(30.8f,3.2f,.2f));require(!physics.iceSurfaceConnected(disconnected),"Disconnected mesh islands were not detected.");
    PhActor* actor=ice->actor;actor->setLinearVelocity(PhVec3(4,0,0));physics.step(false);
    require(actor->getLinearVelocity().magnitude()<4.f,"Initial ice motion was not damped.");
    if(logFile){fprintf(logFile,"Ice connectivity passed: separated patches stay independent, one connected mesh, first-second damping.\n");fflush(logFile);}
}
