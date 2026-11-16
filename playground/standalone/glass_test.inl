watergun::Shot glassBullet(unsigned panel=1){watergun::Shot shot;shot.firing=true;shot.ammo=watergun::Ammo::Explosive;shot.viewRay=true;
    if(panel<2){shot.eye=demos::center(demos::Tank)+PhVec3(panel==0?-10.f:10.f,5,0);shot.look=PhVec3(panel==0?1.f:-1.f,0,0);}
    else{shot.eye=demos::center(demos::Tank)+PhVec3(0,5,panel==2?-9.f:9.f);shot.look=PhVec3(0,0,panel==2?1.f:-1.f);}
    shot.origin=shot.eye;shot.direction=shot.look;return shot;}
void glassTest(){
    Settings saved=settings;physics.mode(false,saved.threads);physics.reset(12000,SceneKind::Legacy,true,true);
    auto count=[](shooter::BodyKind kind){return unsigned(std::count_if(physics.boxes.begin(),physics.boxes.end(),[&](const Box& b){return b.kind==kind;}));};
    require(physics.glassCache.pieces.size()==glass::cookedTotal && count(shooter::BodyKind::DemoGlass)==glass::paneCount,"Glass pane / shard-template counts changed.");
    for(unsigned panel=0;panel<4;++panel){float area=0;for(const auto& p:physics.glassCache.pieces)if(p.panel==panel){require(p.outline.size()>=3,"Missing glass shard geometry.");area+=p.area;}
        require(fabsf(area-glass::width(panel)*6)<.01f,"Glass fracture cells leave gaps or overlap.");}
    for(PhVec3 origin:{PhVec3(0,0,0),PhVec3(3,2,0),PhVec3(-4,-2,0)}){auto pieces=glass::fracture(0,origin,123);float area=0,minArea=1e9f,maxArea=0;
        for(const auto& p:pieces){area+=p.area;minArea=std::min(minArea,p.area);maxArea=std::max(maxArea,p.area);}
        require(pieces.size()>30 && fabsf(area-glass::width(0)*glass::height(0))<.5f && maxArea>minArea*10,"Impact fracture has gaps or insufficient size variation.");}
    physics.step(false,demoSwitchShot(demos::Tank));require(physics.brokenGlass==0,"Start switch fractured its glass tank.");
    physics.step(false);for(int i=0;i<15;++i)physics.step(false);auto bullet=glassBullet();int index=-1;PhVec3 hit;
    require(physics.trace(bullet.eye,bullet.look,hit,index) && index>=0 && physics.boxes[size_t(index)].kind==shooter::BodyKind::DemoGlass,"Pane ray missed actual glass.");
    physics.step(false,bullet);require(physics.brokenGlass==2 && count(shooter::BodyKind::GlassShard)>30 && count(shooter::BodyKind::DemoGlass)==glass::paneCount-1,"Direct bullet did not selectively replace its pane with real shards.");
    for(const auto& b:physics.boxes)if(b.kind==shooter::BodyKind::GlassShard)require(b.actor->getNbShapes()==1 && b.actor->getShapes()[0]->getType()==PH_SHAPE_BOX && b.glassShape,"Glass shard does not use its fitted box collider.");
    std::vector<std::pair<PhActor*,PhVec3>> first;for(const auto& b:physics.boxes)if(b.kind==shooter::BodyKind::GlassShard)first.push_back({b.actor,b.actor->getGlobalPosition()});
    for(int i=0;i<20;++i)physics.step(false);unsigned moved=0;for(const auto& original:first){auto found=std::find_if(physics.boxes.begin(),physics.boxes.end(),[&](const Box& b){return b.actor==original.first;});
        if(found==physics.boxes.end())continue;PhVec3 position=found->actor->getGlobalPosition();require(position.isFinite(),"Non-finite physical shard.");if((position-original.second).magnitude()>.1f)++moved;}
    require(moved>20,"Glass shards did not move under real SDK physics.");
    physics.reset(12000,SceneKind::Legacy,true,true);physics.spawnBody(demos::center(demos::Tank)+PhVec3(6.9f,3,3.2f),{.2f,.2f,.2f},shooter::BodyKind::Debris,{-1,0,0},4);
    for(int i=0;i<60;++i)physics.step(false);require(physics.brokenGlass==0,"Gentle contact broke glass.");
    physics.reset(12000,SceneKind::Legacy,true,true);watergun::Shot ball;ball.throwBall=true;ball.origin=demos::center(demos::Tank)+PhVec3(10,3,3.2f);ball.direction=PhVec3(-1,0,0);
    physics.step(false,ball);for(int i=0;i<30;++i)physics.step(false);require((physics.brokenGlass&2)!=0,"Fast physical sphere did not shatter glass on impact.");
    auto probe=[](){Particle p{};p.position=demos::center(demos::Tank)+PhVec3(5.5f,2.5f,0);p.velocity=PhVec3(5,0,0);p.life=4;PhU32 n=1;auto data=particleData(&p,&n);require(physics.fluid->addParticles(data)==1,"Cannot inject glass collision probe.");};
    auto escaped=[](){for(PhU32 i=0;i<physics.count;++i)if(physics.particles[i].position.x>demos::center(demos::Tank).x+6.6f)return true;return false;};
    physics.reset(12000,SceneKind::Legacy,true,true);probe();for(int i=0;i<40;++i)physics.step(false);require(!escaped(),"Intact tank did not contain water.");
    physics.reset(12000,SceneKind::Legacy,true,true);physics.shatterGlass(1,glass::pose(1).t,{7,0,0});for(int i=0;i<120;++i)physics.step(false);
    probe();for(int i=0;i<40;++i)physics.step(false);require(escaped(),"Water did not escape through the actual missing collider.");
    physics.reset(12000,SceneKind::Legacy,true,true);physics.blastGlass(demos::center(demos::Tank)+PhVec3(0,2,0),8.f,true);
    require(physics.brokenGlass==15 && count(shooter::BodyKind::GlassShard)>120,"Implosion did not fracture nearby panes.");
    for(int i=0;i<740;++i)physics.step(false);unsigned retained=count(shooter::BodyKind::GlassShard);require(retained>0 && physics.glassShardsRetired==0,"Glass was retired without particle pressure.");
    auto resting=std::find_if(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::GlassShard;});
    PhActor* protectedShard=resting->actor;protectedShard->setGlobalPosition(PhVec3(0,2,0));protectedShard->setLinearVelocity(PhVec3(0,0,0));protectedShard->setAngularVelocity(PhVec3(0,0,0));protectedShard->putToSleep();
    for(unsigned start=0;start<9500;){unsigned n=std::min(1000u,9500-start);std::vector<Particle> fill(n);
        for(unsigned fillIndex=0;fillIndex<n;++fillIndex){unsigned k=start+fillIndex;fill[fillIndex].position=PhVec3(50+float(k%100)*.18f,20,float(k/100)*.18f);}
        require(physics.addWater(fill.data(),n)==n,"Cannot create glass-pressure water fixture.");unsigned before=physics.glassShardsRetired;physics.step(false);
        require(physics.glassShardsRetired-before<=1,"Glass cleanup removed a batch at once.");start+=n;}
    require(physics.glassShardsRetired==0 && std::any_of(physics.boxes.begin(),physics.boxes.end(),[&](const Box& b){return b.actor==protectedShard;}),"Water pressure retired a resting shard on the playable floor.");
    auto input=[&](int i){if(i==0)return demoSwitchShot(demos::Tank);if(i==30)return bullet;if(i==100){auto s=ball;s.origin=demos::center(demos::Tank)+PhVec3(0,4,2);return s;}
        if(i==180){auto s=bullet;s.ammo=watergun::Ammo::Implosion;s.origin=demos::center(demos::Tank)+PhVec3(0,2,0);s.viewRay=false;s.direction=PhVec3(0,0,0);return s;}
        if(i>60 && i<80){auto s=bullet;s.ammo=watergun::Ammo::Water;return s;}return watergun::Shot{};};
    std::vector<uint64_t> reference;physics.reset(12000,SceneKind::Legacy,true,true);
    for(int i=0;i<300;++i){physics.step(false,input(i));reference.push_back(physics.hash());}
    physics.mode(true,saved.threads);physics.reset(12000,SceneKind::Legacy,true,true);simulationWorker.start();
    for(int i=0;i<300;++i){simulationWorker.request(false,input(i));simulationWorker.wait();require(physics.hash()==reference[i],"Glass / SPH Off-background Exact parity changed.");}simulationWorker.stop();
    physics.reset(12000,SceneKind::Legacy,true,true);require(count(shooter::BodyKind::DemoGlass)==glass::paneCount && count(shooter::BodyKind::GlassShard)==0 && physics.brokenGlass==0,"Reset did not repair the glass tank.");
    physics.mode(saved.exact,saved.threads);physics.reset(saved.capacity,saved.scene);renderState.capture(true);
    if(logFile){fprintf(logFile,"Glass test passed: impact-centred fracture coverage and size variation, %u moving box-collision shards, impact thresholds, SPH containment/leak, shard persistence under water pressure, reset and 300-step Off/background Exact parity.\n",moved);fflush(logFile);}
}
void glassRabbitTest(){
    Settings saved=settings;physics.mode(false,saved.threads);physics.reset(12000,SceneKind::Legacy,true,true);
    auto rabbitBody=std::find_if(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::GlassRabbit;});
    require(rabbitBody!=physics.boxes.end() && physics.glassRabbitCollision,"Edited glass rabbit is missing its collision mesh.");PhMat34 pose=rabbitBody->actor->getGlobalPose();
    PhVec3 localEye(0,4.f,14.f),localDirection(0,0,-1),origin=pose*localEye,direction=pose.M*localDirection,hit;int index=-1;
    require(physics.trace(origin,direction,hit,index) && index>=0 && physics.boxes[size_t(index)].kind==shooter::BodyKind::GlassRabbit,"Explosive ray missed the glass rabbit.");
    watergun::Shot shot;shot.firing=true;shot.viewRay=true;shot.ammo=watergun::Ammo::Explosive;shot.eye=shot.origin=origin;shot.look=shot.direction=direction;
    physics.step(false,shot);unsigned shards=0;for(const auto& b:physics.boxes)if(b.kind==shooter::BodyKind::GlassRabbitShard){++shards;require(b.dynamic && b.rabbitShard && b.actor->getShapes()[0]->getType()==(b.rabbitShard->collision?PH_SHAPE_CONVEX:PH_SHAPE_BOX),"Glass rabbit fragment collider does not match its geometry.");
        using Key=std::array<int,3>;std::map<std::pair<Key,Key>,unsigned> edges;double volume=0;const auto& v=b.rabbitShard->triangles;
        require(v.size()>=12 && v.size()%3==0,"Glass rabbit fragment has no closed mesh.");
        auto key=[](PhVec3 p){return Key{int(lroundf(p.x*10000)),int(lroundf(p.y*10000)),int(lroundf(p.z*10000))};};
        for(size_t i=0;i<v.size();i+=3){volume+=v[i].dot(v[i+1].cross(v[i+2]));for(int j=0;j<3;++j){Key a=key(v[i+j]),c=key(v[i+(j+1)%3]);if(c<a)std::swap(a,c);++edges[{a,c}];}}
        require(fabs(volume)>1e-6 && std::all_of(edges.begin(),edges.end(),[](const auto& e){return e.second==2;}),"Glass rabbit fragment is not a closed 3D volume.");}
    require(shards>20,"Glass rabbit produced too few 3D fragments.");
    for(int i=0;i<15;++i)physics.step(false);float peakSpeed=0;for(const auto& b:physics.boxes)if(b.kind==shooter::BodyKind::GlassRabbitShard){PhVec3 v=b.actor->getLinearVelocity();require(v.isFinite(),"Glass rabbit fragment velocity is invalid.");peakSpeed=std::max(peakSpeed,v.magnitude());}
    require(peakSpeed>.1f && peakSpeed<80.f,"Glass rabbit fragments did not move stably.");
    physics.reset(12000,SceneKind::Legacy,true,true);require(std::any_of(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::GlassRabbit;}) && !(physics.brokenGlass&(1u<<glass::paneCount)),"Reset did not restore glass rabbit.");
    watergun::Shot ball;ball.throwBall=true;ball.origin=origin;ball.direction=direction;physics.step(false,ball);
    for(int i=0;i<60 && !(physics.brokenGlass&(1u<<glass::paneCount));++i)physics.step(false);
    require((physics.brokenGlass&(1u<<glass::paneCount))!=0,"Fast ball did not shatter the glass rabbit.");
    physics.mode(saved.exact,saved.threads);physics.reset(saved.capacity,saved.scene);renderState.capture(true);
    if(logFile){fprintf(logFile,"Glass rabbit passed: accurate ray hit, %u closed 3D fragments with matching colliders, motion and reset.\n",shards);fflush(logFile);}
}
void projectShortcutTest(){
    const unsigned defaults[]={0x10074,0x10075,0x10077,0x10076};const unsigned keys[]={VK_F5,VK_F6,VK_F8,VK_F7};for(unsigned i=0;i<4;++i)require(playkeys::actionFor(defaults,keys[i],0)==int(i),"Default F5/F6/F7/F8 binding failed.");
    unsigned custom[]={PK_ENABLED|0x200|'K',0x10075,0x76,PK_ENABLED|0x100|'J'};
    require(playkeys::actionFor(custom,'K',0x200)==0 && playkeys::actionFor(custom,'K',0)<0 && playkeys::actionFor(custom,VK_F7,0)<0 && playkeys::actionFor(custom,'J',0x100)==3,"Custom / disabled shortcut binding failed.");
    bool visible=integratedOverlay.visible;int mode=integratedOverlay.mode,level=settings.level;selectExecutionLevel(1);
    projectShortcutAction(PK_PREV);require(!settings.exact && !physics.ctl->enabled,"F5 action did not select Original.");projectShortcutAction(PK_PREV);require(!settings.exact,"F5 wrapped below Original.");
    for(int next=1;next<=3;++next){projectShortcutAction(PK_NEXT);require(settings.exact && physics.ctl->enabled && settings.level==next && physics.executionLevel==next,"F6 did not advance the four physics modes.");}
    projectShortcutAction(PK_NEXT);require(settings.level==3 && !legacyFly && physics.waterLimit()==std::min(10000u,unsigned(physics.baseCapacity))*6,"Max cap / hold-to-start flight / upper mode clamp failed.");
    for(int previous=2;previous>=0;--previous){projectShortcutAction(PK_PREV);require(settings.level==previous,"F5 did not step down through physics modes.");}
    integratedOverlay.visible=true;integratedOverlay.mode=OVL_MODE_SIMPLE;projectShortcutAction(PK_DETAILS);require(integratedOverlay.mode==OVL_MODE_FULL,"F7 did not open details.");
    projectShortcutAction(PK_OVERLAY);require(!integratedOverlay.visible,"F8 did not hide overlay.");projectShortcutAction(PK_DETAILS);require(integratedOverlay.mode==OVL_MODE_FULL,"Hidden F7 changed the remembered view.");
    projectShortcutAction(PK_OVERLAY);require(integratedOverlay.visible && integratedOverlay.mode==OVL_MODE_FULL,"F8 did not restore the previous detail view.");
    integratedOverlay.visible=visible;integratedOverlay.mode=mode;selectExecutionLevel(level);
    if(logFile){fprintf(logFile,"Project shortcuts passed: F5/F6 supported-mode bounds, F8 show/hide with remembered view, hidden F7 no-op, details and custom/disabled/modifier bindings.\n");fflush(logFile);}
}
