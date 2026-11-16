void zeroGravityTest(){
    Settings saved=settings;physics.mode(false,settings.threads);physics.reset(12000,SceneKind::Legacy,true,true);
    require(!physics.zeroWaterSeeded && physics.count==0,"Zero-G arena did not start dry.");
    // Glass breaking elsewhere erases boxes, so hold the actors rather than indices.
    std::vector<std::pair<PhActor*,PhVec3>> props;for(const auto& b:physics.boxes)if(b.kind==shooter::BodyKind::ZeroProp)props.push_back({b.actor,b.home});
    require(props.size()==12,"Zero-G chamber props changed.");
    for(const auto& p:props)require(p.first->readBodyFlag(PH_BF_DISABLE_GRAVITY),"Chamber prop is not weightless.");
    // Approaching the bridge seeds the blobs; three seconds later they and the
    // props must still be floating, and nothing may have left the chamber.
    watergun::Shot approach;approach.playerPresent=true;approach.eye=PhVec3(zerog::bridgeStart,3,5);
    for(int i=0;i<6;++i){physics.seedZeroWater();physics.step(false,approach);}require(physics.zeroWaterSeeded==6 && physics.count>3500,"Zero-G water blobs were not created.");
    unsigned seeded=physics.count;float startY=0;for(PhU32 i=0;i<physics.count;++i)startY+=physics.particles[i].position.y;startY/=float(seeded);
    for(int i=0;i<180;++i)physics.step(false);
    float meanY=0,low=1e9f;unsigned outside=0;for(PhU32 i=0;i<physics.count;++i){const auto& p=physics.particles[i];require(p.position.isFinite(),"Non-finite zero-G water.");
        meanY+=p.position.y;low=std::min(low,p.position.y);if(!zerog::inside(p.position,-.4f))++outside;}
    meanY/=float(physics.count);
    require(physics.count==seeded && outside==0,"Zero-G water leaked out of the chamber.");
    require(meanY>startY-1.2f && low>.4f,"Zero-G water fell under gravity.");
    float drop=0;for(const auto& prop:props){PhVec3 p=prop.first->getGlobalPosition();require(p.isFinite() && zerog::inside(p,-.3f),"Chamber prop left the chamber.");
        drop=std::max(drop,prop.second.y-p.y);}
    require(drop<2.5f,"Chamber props fell under gravity.");
    // A particle over the bridge still falls: the weightlessness is the room's alone.
    Particle probe{};probe.position=PhVec3(15,8,5);probe.life=4;PhU32 n=1;auto data=particleData(&probe,&n);require(physics.fluid->addParticles(data)==1,"Cannot inject bridge probe.");
    PhU32 before=physics.count;for(int i=0;i<45;++i)physics.step(false);
    float lowest=1e9f;for(PhU32 i=0;i<physics.count;++i)if(physics.particles[i].position.x<zerog::x0)lowest=std::min(lowest,physics.particles[i].position.y);
    require(physics.count>=before && lowest<5,"Water outside the chamber stopped falling.");
    // Walk the bridge into the chamber, then jump: low gravity and a roof.
    renderState.capture(true);
    player.reset(physics.rabbit);player.position=PhVec3(6,watergun::eyeHeight,5);player.yaw=1.5707963f;player.forward=true;legacyFly=false;
    for(int i=0;i<420;++i)advanceLegacyPlayer(dt);
    require(player.position.x>zerog::x0+3 && fabsf(player.position.y-watergun::eyeHeight)<.05f && fabsf(player.position.z-5)<2,"Player could not walk the bridge into the chamber.");
    player.forward=false;player.vertical=zerog::jumpSpeed;float apex=player.position.y;
    for(int i=0;i<240;++i){advanceLegacyPlayer(dt);apex=std::max(apex,player.position.y);}
    require(apex>watergun::eyeHeight+2.5f,"Chamber jump is not low-gravity.");
    player.clear();
    physics.mode(saved.exact,saved.threads);physics.reset(saved.capacity,saved.scene);settings=saved;
    if(logFile){fprintf(logFile,"Zero-G test passed: %zu weightless props, %u floating blob particles held for 3s (mean drop %.2f), bridge water still falls, player walks bridge / low-gravity jump (apex %.2f).\n",props.size(),seeded,startY-meanY,apex);fflush(logFile);}
}
void vacuumThinningTest(){
    Settings saved=settings;
    auto run=[&](int level,unsigned& core,unsigned& thinned){
        physics.mode(true,settings.threads);physics.executionLevel=level;physics.reset(12000,SceneKind::Legacy,true,true);
        PhVec3 center(-20,6,-3);std::vector<Particle> ball;const float step=.14f;int n=int(ceilf(1.3f/step));
        for(int z=-n;z<=n;++z)for(int y=-n;y<=n;++y)for(int x=-n;x<=n;++x){PhVec3 o(x*step,y*step,z*step);if(o.magnitudeSquared()>1.3f*1.3f)continue;Particle p{};p.position=center+o+PhVec3(0,0,0);ball.push_back(p);}
        physics.addWater(ball.data(),unsigned(ball.size()));unsigned initial=unsigned(physics.water.size());physics.effects.push_back({shooter::EffectKind::Implosion,center,center,0,shooter::vacuumDuration,shooter::vacuumRadius});
        for(int i=0;i<150;++i)physics.step(false,watergun::Shot{});
        core=0;for(PhU32 i=0;i<physics.count;++i)if((physics.particles[i].position-center).magnitudeSquared()<1.1f*1.1f)++core;thinned=physics.vacuumThinned;
        require(physics.water.size()==initial && physics.count+physics.sleepingWater()==initial,"Vacuum merging lost water records.");
        unsigned merged=0;for(const auto& entry:physics.water)if(entry.second.representative){++merged;
            auto parent=physics.water.find(entry.second.representative);require(parent!=physics.water.end() && !parent->second.asleep,"Merged water lost its active representative.");
            require((entry.second.particle.position-parent->second.particle.position-entry.second.mergeOffset).magnitudeSquared()<1e-6f,"Merged water did not follow its representative.");}
        if(level>=2 && thinned)require(merged>0,"Vacuum recorded merges without keeping followers.");
        if(merged){
            if(level==2){for(auto& effect:physics.effects)if(effect.kind==shooter::EffectKind::Implosion)effect.age=effect.duration-dt*.5f;
                physics.step(false,watergun::Shot{});require(physics.implosionBlasts==1,"Vacuum did not finish with its explosion.");}
            else{physics.effects.clear();physics.executionLevel=1;}
            for(int i=0;i<12;++i)physics.step(false,watergun::Shot{});
            for(const auto& entry:physics.water)require(!entry.second.representative && !entry.second.releasePending,"Mode change did not restore merged water.");
            require(physics.water.size()==initial && physics.count+physics.sleepingWater()==initial,"Restoring merged water lost particles.");}
    };
    unsigned plainCore,plainThinned,plusCore,plusThinned,maxCore,maxThinned;run(1,plainCore,plainThinned);run(2,plusCore,plusThinned);run(3,maxCore,maxThinned);
    require(plainThinned==0,"Exact vacuum thinned particles; it must stay unchanged.");
    require(plusThinned>0 && plusCore<=physics.vacuumCoreCap()+450,"Plus vacuum core was not thinned to its cap.");
    require(maxCore<=physics.vacuumCoreCap()+450,"Max vacuum core was not thinned to its cap.");
    physics.mode(saved.exact,saved.threads);physics.executionLevel=saved.level;physics.reset(saved.capacity,saved.scene);settings=saved;
    if(logFile){fprintf(logFile,"Vacuum merging test passed: Exact core %u (none merged), Plus core %u (%u merged), Max core %u (%u merged).\n",plainCore,plusCore,plusThinned,maxCore,maxThinned);fflush(logFile);}
}
void debrisTest(){
    Settings saved=settings;
    physics.mode(true,settings.threads);physics.executionLevel=1;physics.reset(12000,SceneKind::Legacy,true,true);
    PhVec3 point(-5,.4f,5);physics.explosion(point,PhVec3(1,-.2f,0),3.8f,15,PhVec3(0,1,0));
    unsigned up=0,total=0;for(const auto& r:physics.debrisRocks){PhVec3 v=r.velocity;v.normalize();++total;if(v.y>.6f)++up;}
    require(total==8 && up>=6,"Block particles were not emitted away from the hit surface.");
    // Normal from a floor hit: ray down onto the arena floor gives an upward normal.
    int index=-1;PhVec3 hit;require(physics.trace(PhVec3(-5,6,5),PhVec3(0,-1,0),hit,index) && index>=0,"No floor under the debris probe.");
    PhVec3 normal=physics.surfaceNormal(physics.boxes[size_t(index)],hit,PhVec3(0,-1,0));require(normal.y>.9f,"Floor hit normal is not upward.");
    physics.mode(true,settings.threads);physics.executionLevel=3;physics.reset(12000,SceneKind::Legacy,true,true);
    for(int i=0;i<300;++i)physics.explosion(point,PhVec3(1,-.2f,0),3.8f,15,PhVec3(0,1,0));
    unsigned debris=physics.rockCount();
    require(debris==physics.rockLimit(),"Max did not fill its rock budget, recycling the oldest.");
    physics.mode(saved.exact,saved.threads);physics.executionLevel=saved.level;physics.reset(saved.capacity,saved.scene);settings=saved;
    if(logFile){fprintf(logFile,"Rock test passed: %u/%u leave the surface, Max holds %u rocks.\n",up,total,debris);fflush(logFile);}
}

void glassSettleTest(){
    Settings saved=settings;physics.mode(true,settings.threads);physics.executionLevel=1;physics.reset(12000,SceneKind::Legacy,true,true);
    physics.box(demos::center(demos::Tank)+PhVec3(0,-1.5f,0),{30,1.5f,30});
    for(unsigned p=0;p<4;++p)physics.shatterGlass(p,glass::pose(p).t+PhVec3(0,1,0),PhVec3(3,0,0));
    unsigned shards=0;for(const auto& b:physics.boxes)if(b.kind==shooter::BodyKind::GlassShard){++shards;require(b.actor->getNbShapes()==1,"A glass shard lost its collision shape.");}
    require(shards>400,"Glass fracture produced too few shards.");
    double early=0,late=0;for(int i=0;i<600;++i){physics.step(false);if(i>=450)late+=physics.lastMS;if(i>=30 && i<150)early+=physics.lastMS;}
    unsigned asleep=0,resting=0;for(const auto& b:physics.boxes)if(b.kind==shooter::BodyKind::GlassShard){PhVec3 p=b.actor->getGlobalPosition();require(p.isFinite(),"Non-finite shard.");if(b.actor->isSleeping())++asleep;if(p.y>-1)++resting;}
    require(asleep*10>=resting*9,"Settled glass shards did not go to sleep.");
    // A settled pile wakes when something hits it.
    PhVec3 target;for(const auto& b:physics.boxes)if(b.kind==shooter::BodyKind::GlassShard && b.actor->isSleeping()){target=b.actor->getGlobalPosition();break;}
    physics.spawnBody(target+PhVec3(0,2.5f,0),{.3f,.3f,.3f},shooter::BodyKind::Block,{0,-8,0});
    for(int i=0;i<60;++i)physics.step(false);unsigned awake=0;for(const auto& b:physics.boxes)if(b.kind==shooter::BodyKind::GlassShard && !b.actor->isSleeping())++awake;
    require(awake>0,"A falling block did not wake the sleeping shards.");
    physics.mode(saved.exact,saved.threads);physics.executionLevel=saved.level;physics.reset(saved.capacity,saved.scene);settings=saved;
    if(logFile){fprintf(logFile,"Glass settle test passed: %u box shards, %u/%u asleep, step %.2f ms landing / %.2f ms settled, woken by an impact.%c",shards,asleep,resting,early/120,late/150,10);fflush(logFile);}
}
void glassRabbitSettleTest(){
    Settings saved=settings;physics.mode(true,settings.threads);physics.executionLevel=1;physics.reset(12000,SceneKind::Legacy,true,true);
    auto body=std::find_if(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::GlassRabbit;});require(body!=physics.boxes.end(),"Glass rabbit missing.");
    PhVec3 base=body->actor->getGlobalPosition();physics.box(base+PhVec3(0,-1.7f,0),{30,1.5f,30});
    physics.shatterGlassRabbit(base+PhVec3(0,3,0),PhVec3(3,0,0));
    unsigned shards=0,convex=0;for(const auto& b:physics.boxes)if(b.kind==shooter::BodyKind::GlassRabbitShard){++shards;if(b.actor->getShapes()[0]->getType()==PH_SHAPE_CONVEX)++convex;}
    require(shards>20,"Glass rabbit produced too few fragments.");
    double early=0,late=0,first=0;for(int i=0;i<480;++i){physics.step(false);if(i<3)first=std::max(first,double(physics.lastMS));if(i>=330)late+=physics.lastMS;if(i>=30 && i<150)early+=physics.lastMS;}
    unsigned asleep=0,resting=0;for(const auto& b:physics.boxes)if(b.kind==shooter::BodyKind::GlassRabbitShard){PhVec3 p=b.actor->getGlobalPosition();require(p.isFinite(),"Non-finite rabbit shard.");if(b.actor->isSleeping())++asleep;if(p.y>-1)++resting;}
    require(asleep*10>=resting*9,"Settled glass rabbit fragments did not go to sleep.");
    if(logFile){fprintf(logFile,"Glass rabbit settle test: %u fragments (%u convex), %u/%u asleep, step %.2f ms first frames / %.2f ms landing / %.2f ms settled.%c",shards,convex,asleep,resting,first,early/120,late/150,10);fflush(logFile);}
    physics.mode(saved.exact,saved.threads);physics.executionLevel=saved.level;physics.reset(saved.capacity,saved.scene);settings=saved;
}
