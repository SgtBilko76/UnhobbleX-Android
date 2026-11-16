// Lightweight sparks are visual-only: they bounce against approximate body
// bounds, never add work to the PhysX rigid-body or SPH pools.
void emitIceSparks(const watergun::Shot& shot){
    constexpr unsigned cap=768;PhVec3 side=shot.direction.cross(PhVec3(0,1,0));
    if(side.magnitudeSquared()<1e-6f)side=PhVec3(1,0,0);else side.normalize();PhVec3 up=side.cross(shot.direction);up.normalize();
    uint32_t randomState=stepNumber*747796405u+0x8d3a1c27u;
    for(int i=0;i<12 && iceSparks.size()<cap;++i){float angle=shooter::random(randomState)*6.2831853f,spread=sqrtf(shooter::random(randomState))*.15f;
        PhVec3 d=shot.direction+side*(cosf(angle)*spread)+up*(sinf(angle)*spread);d.normalize();
        IceSpark spark;spark.position=shot.origin;spark.velocity=d*((22.f+shooter::random(randomState)*14.f)*std::clamp(shot.strength,.5f,2.f));iceSparks.push_back(spark);}
}
void advanceIceSparks(){
    if(iceSparks.empty())return;
    // Spatial bins keep water attraction local even when a benchmark has tens
    // of thousands of droplets. Spark particles remain visual-only.
    auto key=[](int x,int y,int z){return (uint64_t(uint32_t(x)&0x1fffff)<<42)|(uint64_t(uint32_t(y)&0x1fffff)<<21)|uint64_t(uint32_t(z)&0x1fffff);};
    constexpr float cell=2.5f;std::unordered_map<uint64_t,std::vector<PhVec3>> waterGrid;waterGrid.reserve(water.size()/12+1);
    PhVec3 low=iceSparks[0].position,high=low;for(const auto& p:iceSparks){low.min(p.position);high.max(p.position);}low-=PhVec3(cell,cell,cell);high+=PhVec3(cell,cell,cell);
    for(const auto& entry:water){if(entry.second.vacuumStored)continue;const PhVec3 p=entry.second.particle.position;
        if(p.x<low.x || p.y<low.y || p.z<low.z || p.x>high.x || p.y>high.y || p.z>high.z)continue;
        waterGrid[key(int(floorf(p.x/cell)),int(floorf(p.y/cell)),int(floorf(p.z/cell)))].push_back(p);}
    struct Collider{const Box* box;PhMat34 pose;float radius;};std::vector<Collider> colliders;colliders.reserve(boxes.size());
    for(const auto& b:boxes)if(!b.paddle && b.kind!=shooter::BodyKind::GlassShard)colliders.push_back({&b,b.actor->getGlobalPose(),b.half.magnitude()});
    for(size_t i=iceSparks.size();i-->0;){auto& p=iceSparks[i];p.age+=dt;if(p.age>=2.f){iceSparks[i]=iceSparks.back();iceSparks.pop_back();continue;}
        int cx=int(floorf(p.position.x/cell)),cy=int(floorf(p.position.y/cell)),cz=int(floorf(p.position.z/cell));float best=cell*cell;PhVec3 attraction(0,0,0);
        for(int x=-1;x<=1;++x)for(int y=-1;y<=1;++y)for(int z=-1;z<=1;++z){auto found=waterGrid.find(key(cx+x,cy+y,cz+z));if(found==waterGrid.end())continue;
            const auto& points=found->second;for(size_t k=0;k<std::min<size_t>(points.size(),96);++k){const PhVec3 q=points[k];PhVec3 d=q-p.position;float d2=d.magnitudeSquared();if(d2<best && d2>1e-6f){best=d2;attraction=d;}}}
        if(attraction.magnitudeSquared()>0){if(best<.12f*.12f){iceSparks[i]=iceSparks.back();iceSparks.pop_back();continue;}
            attraction.normalize();p.velocity*=keepPerStep(.92f);p.velocity+=attraction*(180.f*dt*(.3f+.7f*(1.f-sqrtf(best)/cell)));}
        p.velocity.y-=worldGravity*.35f*dt;PhVec3 delta=p.velocity*dt;float distance=delta.magnitude();if(distance<.021f){p.position+=delta;continue;}
        PhVec3 ray=delta/distance;float nearest=distance;const Box* contact=nullptr;
        for(const auto& c:colliders){const Box& b=*c.box;float reach=c.radius+distance;if((c.pose.t-p.position).magnitudeSquared()>reach*reach)continue;
            PhVec3 local=c.pose%p.position;
            if(fabsf(local.x)<b.half.x && fabsf(local.y)<b.half.y && fabsf(local.z)<b.half.z)continue;
            float t=nearest;if(shooter::boxRay(p.position,ray,c.pose,b.half,t)){nearest=t;contact=&b;}}
        if(contact){PhVec3 hit=p.position+ray*nearest,normal=surfaceNormal(*contact,hit,ray);p.position=hit+normal*.025f;
            p.velocity=(p.velocity-normal*(2.f*p.velocity.dot(normal)))*.32f;}
        else p.position+=delta;
    }
}
