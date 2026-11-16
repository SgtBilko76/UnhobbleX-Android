void vacuumGunTest(){
    if(!physics.rabbitAvailable)return;Settings saved=settings;physics.mode(false,1);physics.reset(6000,SceneKind::Rabbit,true,true);
    physics.box({51,5,0},{.2f,.2f,.2f},true);PhActor* body=physics.boxes.back().actor;
    physics.box({55,5,0},{.2f,.2f,.2f},true);PhActor* distant=physics.boxes.back().actor;
    std::array<Particle,24> water{};for(unsigned i=0;i<water.size();++i)water[i].position=PhVec3(50.65f+float(i%3)*.05f,5+float((i/3)%4)*.05f,float(i/12)*.05f);
    require(physics.addWater(water.data(),unsigned(water.size()))==water.size(),"Vacuum test could not add water.");physics.step(false);
    IceSpark spark;spark.position=PhVec3(49,5,0);spark.velocity=PhVec3(0,0,0);physics.iceSparks.push_back(spark);physics.advanceIceSparks();
    require(!physics.iceSparks.empty() && physics.iceSparks.back().velocity.x>0,"Ice sparks were not attracted toward nearby water.");physics.iceSparks.clear();
    watergun::Shot shot;shot.ammo=watergun::Ammo::Vacuum;shot.firing=true;shot.origin=PhVec3(50,5,0);shot.direction=PhVec3(1,0,0);
    PhVec3 pull=physics.vacuumGunImpulse(PhVec3(55,5,0),shot,false),push=physics.vacuumGunImpulse(PhVec3(55,5,0),shot,true);
    require(fabsf(push.magnitude()-pull.magnitude()*3.f)<.001f,"Blower field is not three times stronger than before.");
    require(physics.vacuumCrossesNozzle(PhVec3(55,5,0),PhVec3(-600,0,0),shot.origin,1.6f),"Fast moving suction failed the swept nozzle test.");
    physics.box({55,5,1},{.15f,.15f,.15f},true);PhActor* fast=physics.boxes.back().actor;fast->setLinearVelocity(PhVec3(-600,0,0));
    float beforeY=distant->getLinearVelocity().y;physics.step(false,shot);auto held=std::find_if(physics.boxes.begin(),physics.boxes.end(),[&](const Box& b){return b.actor==body;});
    require(held!=physics.boxes.end() && held->vacuumStored && body->readBodyFlag(PH_BF_KINEMATIC),"Vacuum did not capture the rigid body.");
    require(distant->getLinearVelocity().x<0,"Vacuum did not pull a distant rigid body toward the nozzle.");
    require(std::any_of(physics.boxes.begin(),physics.boxes.end(),[&](const Box& b){return b.actor==fast && b.vacuumStored;}),"Fast body flew through the nozzle instead of being captured.");
    require(fabsf(distant->getLinearVelocity().y-beforeY)<.02f,"Vacuum did not cancel gravity on the affected body.");
    require(physics.vacuumStoredWater>0 && physics.water.size()==water.size(),"Vacuum did not store water without losing it.");
    require(std::none_of(physics.effects.begin(),physics.effects.end(),[](const shooter::Effect& e){return e.kind==shooter::EffectKind::Snow;}),"Vacuum added the old extra particle effect.");
    renderState.capture(true);require(renderState.storedBodies>0 && renderState.storedWater>0 && std::none_of(renderState.boxes.begin(),renderState.boxes.end(),[&](const Box& b){return b.actor==body;}),"Vacuum inventory stayed visible in the scene.");
    beforeY=distant->getLinearVelocity().y;physics.step(false);require(physics.vacuumStoredWater>0 && held->vacuumStored,"Vacuum inventory did not persist when released.");require(distant->getLinearVelocity().y<beforeY-.1f,"Gravity did not return after vacuum stopped.");
    auto savedPlayer=player;auto savedAnimation=weaponAnimation;auto savedAmmo=selectedAmmo;bool oldShooter=shooterApp,oldGun=gunMode,oldMouse=mouseGrabbed;unsigned oldBursts=displayedBlowBursts;
    shooterApp=gunMode=mouseGrabbed=true;settings.paused=false;selectedAmmo=watergun::Ammo::Vacuum;weaponAnimation.reset();displayedBlowBursts=renderState.combat.blowBursts;
    windowProc(window,WM_RBUTTONDOWN,0,0);require(player.loadedBlow && player.blow && weaponAnimation.alternate==WeaponAnimation::AltOff,"Loaded blower incorrectly started the dry-blowing pose.");
    shot.firing=false;shot.blowing=true;physics.step(false,shot);held=std::find_if(physics.boxes.begin(),physics.boxes.end(),[&](const Box& b){return b.actor==body;});
    require(held!=physics.boxes.end() && !held->vacuumStored && !body->readBodyFlag(PH_BF_KINEMATIC) && body->getLinearVelocity().x>1,"Blower did not release the stored body.");
    require(!physics.vacuumStoredWater && physics.water.size()==water.size(),"Blower did not restore the stored water.");
    renderState.capture(true);auto released=std::find_if(renderState.boxes.begin(),renderState.boxes.end(),[&](const Box& b){return b.actor==body;});
    updateBlowerAnimation();require(physics.combat.blowBursts>0 && player.loadedBlow && weaponAnimation.recoilTime>=0 && weaponAnimation.alternate==WeaponAnimation::AltOff,"Loaded blower did not animate its emitted ammunition with recoil.");
    require(released!=renderState.boxes.end() && released->vacuumScale<.2f,"Blown object did not start small at the nozzle.");
    auto waterRelease=std::find_if(renderState.particles.begin(),renderState.particles.end(),[&](const Particle& p){return p.id<physics.nozzleRenderShift.size() && physics.nozzleRenderShift[p.id];});
    require(waterRelease!=renderState.particles.end() && waterRelease->visualScale<1 && (waterRelease->position-shot.origin).magnitude()<1.f,"Blown water did not start small at the nozzle.");
    weaponAnimation.advance(.23f,false,true);updateBlowerAnimation();require(!player.loadedBlow && weaponAnimation.alternate==WeaponAnimation::AltEnter,"Empty blower did not return to its right-click pose.");
    windowProc(window,WM_RBUTTONUP,0,0);player=savedPlayer;weaponAnimation=savedAnimation;selectedAmmo=savedAmmo;shooterApp=oldShooter;gunMode=oldGun;mouseGrabbed=oldMouse;displayedBlowBursts=oldBursts;
    physics.executionLevel=2;physics.reset(6000,SceneKind::Rabbit,true,true);Particle settled{};settled.position=PhVec3(55,.25f,0);
    require(physics.addWater(&settled,1)==1,"Could not seed sleeping blower water.");uint64_t sleepingToken=physics.waterBirth[physics.createdIds[0]];
    for(int i=0;i<240 && !physics.water.at(sleepingToken).asleep;++i)physics.step(false);
    require(physics.water.at(sleepingToken).asleep,"Blower test water did not settle to sleep.");unsigned beforeBursts=physics.combat.blowBursts;
    shot.origin=PhVec3(50,.25f,0);physics.step(false,shot);require(!physics.water.at(sleepingToken).asleep && physics.water.at(sleepingToken).particle.velocity.x>0 && physics.combat.blowBursts==beforeBursts,"Empty blower failed to wake and push sleeping water without a projectile burst.");
    physics.executionLevel=1;physics.reset(6000,SceneKind::Rabbit,true,true);
    std::array<Particle,27> normal{},strong{};watergun::Shot jet;jet.firing=true;jet.ammo=watergun::Ammo::Water;jet.origin=PhVec3(80,20,0);jet.direction=PhVec3(1,0,0);
    unsigned n=watergun::particles(jet,normal.data(),unsigned(normal.size()),6000);jet.strength=1.5f;watergun::particles(jet,strong.data(),unsigned(strong.size()),6000);
    require(n && strong[0].velocity.x>normal[0].velocity.x*1.49f && normal[0].visualScale<1 && normal[0].position.x<jet.origin.x,"Water jet did not start small inside the nozzle or respond to pressure.");
    physics.barrelPoint=jet.origin-jet.direction*.45f;require(physics.addWater(normal.data(),n)==n,"Could not create nozzle scaling test water.");PhU32 nozzleId=physics.createdIds[0];physics.step(false);renderState.capture(true);
    auto visual=[&](){return std::find_if(renderState.particles.begin(),renderState.particles.end(),[&](const Particle& p){return p.id==nozzleId;});};
    auto fresh=visual();require(fresh!=renderState.particles.end() && fresh->visualScale<.9f && fresh->visualStretch>0,"New nozzle water did not render small and elongated.");
    require(fresh->visualFollow>.5f,"New gun water does not follow the live muzzle.");
    {PhVec3 before=fresh->position;physics.barrelPoint+=PhVec3(0,0,3);renderState.capture(true);auto moved=visual();require(moved->position.z-before.z>1.5f,"Gun water stayed at the old barrel position.");physics.barrelPoint-=PhVec3(0,0,3);
    // A swing between steps spreads one step's water along the muzzle's path, without opening a gap.
    watergun::Shot swing=jet;swing.strength=1;swing.hasPrevious=true;swing.previousOrigin=jet.origin+PhVec3(0,0,-1.2f);swing.previousDirection=PhVec3(.8f,0,.6f);std::array<Particle,27> path{};unsigned m=watergun::particles(swing,path.data(),unsigned(path.size()),6000);
    require(m>=9 && path[0].position.z<jet.origin.z-.6f && fabsf(path[m-1].position.z-jet.origin.z)<.3f && path[0].velocity.z>path[m-1].velocity.z+1,"Gun water did not leave along the muzzle's path.");
    for(unsigned i=0;i<m;++i)require(fabsf(path[i].velocity.magnitude()-watergun::jetSpeed)<.01f,"Swept gun water changed speed.");}
    for(int i=0;i<60;++i)physics.step(false);renderState.capture(true);auto grown=visual();require(grown!=renderState.particles.end() && grown->visualScale==1,"Nozzle water did not grow to full size.");
    physics.mode(saved.exact,saved.threads);physics.executionLevel=saved.level;physics.reset(saved.capacity,saved.scene);settings=saved;
    if(logFile){fprintf(logFile,"Vacuum gun test passed: capture, hidden inventory, blowing rigid bodies and water, and adjustable water jet pressure.\n");fflush(logFile);}
}
