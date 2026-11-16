// The Workshop: the page's layout stands in the world and holds still, the player
// walks in over the bridge, and a blast frees shelving, bursts boxes and raises
// dust, smoke and sparks, the same way every run.
const Box* workshopUpright(int row,int post){
    for(const auto& b:physics.boxes)if(b.kind==shooter::BodyKind::ShelfPart && b.shopRole==workshop::Upright && b.shopRow==row && b.shopSlot==post && b.home.z<workshop::world(0,0,-1.4f+(row-2)*3.4f).z)return &b;
    return nullptr;
}
// An explosive shot from the aisle south of row 2 at the front upright in the middle of the row.
watergun::Shot workshopShot(){
    const Box* post=workshopUpright(2,4);require(post!=nullptr,"Workshop upright missing.");
    watergun::Shot shot;shot.firing=true;shot.ammo=watergun::Ammo::Explosive;shot.origin=post->home+PhVec3(0,0,-3);shot.direction=PhVec3(0,0,1);return shot;
}
unsigned workshopCount(shooter::BodyKind kind){unsigned n=0;for(const auto& b:physics.boxes)n+=b.kind==kind;return n;}
void workshopTest(){
    Settings saved=settings;physics.mode(false,settings.threads);physics.reset(12000,SceneKind::Legacy,true,true);
    using namespace workshop;unsigned roles[16]{};for(const auto& b:physics.boxes)if(b.demo==Station)++roles[b.shopRole];
    require(roles[Upright]==90 && roles[Deck]==160 && roles[Beam]==320 && roles[Pallet]==8 && roles[Bench]==12 && roles[Wall]==3 && roles[Floor]==1 && roles[Crate]>=300,
        "Workshop layout does not match the page: 5 rows of 9 post pairs, 4-level bays, 8 pallets, 2 benches.");
    // Woken boxes stay put: nothing in the layout overlaps or hangs in the air.
    std::vector<std::pair<PhActor*,PhVec3>> start;for(auto& b:physics.boxes)if(b.kind==shooter::BodyKind::Crate){start.push_back({b.actor,b.actor->getGlobalPosition()});b.actor->wakeUp(.4f);}
    for(int i=0;i<120;++i)physics.step(false);
    float drift=0;PhVec3 worst(0,0,0),worstNow(0,0,0);unsigned moved=0;for(const auto& s:start){if(physics.boxes.end()==std::find_if(physics.boxes.begin(),physics.boxes.end(),[&](const Box& b){return b.actor==s.first;}))continue;
        float d=(s.first->getGlobalPosition()-s.second).magnitude();moved+=d>.25f;if(d>drift){drift=d;worst=s.second;worstNow=s.first->getGlobalPosition();}}
    if(logFile && (drift>=.25f || physics.shopBroken)){fprintf(logFile,"Workshop settle: %u of %zu boxes moved, %u broke; worst %.3f from (%.2f %.2f %.2f) to (%.2f %.2f %.2f).\n",moved,start.size(),physics.shopBroken,drift,worst.x,worst.y,worst.z,worstNow.x,worstNow.y,worstNow.z);fflush(logFile);}
    require(drift<.25f && physics.shopBroken==0,"Workshop boxes shifted or broke when woken with nothing touching them.");
    // Walk from the open floor east over the bridge and into the hall.
    physics.reset(12000,SceneKind::Legacy,true,true);renderState.capture(true);
    player.reset(physics.rabbit);player.position=PhVec3(108,watergun::eyeHeight,bridgeZ);player.yaw=1.5707963f;player.forward=true;legacyFly=false;
    for(int i=0;i<320;++i)advanceLegacyPlayer(dt);player.clear();
    require(player.position.x>westInner()+3 && fabsf(player.position.y-watergun::eyeHeight)<.05f && fabsf(player.position.z-bridgeZ)<2.5f,"Player could not walk from the open floor into the Workshop.");
    // Shelving is solid: walking from the aisle straight at a row stops at its front.
    const Box* post=workshopUpright(2,4);player.position=PhVec3(post->home.x,watergun::eyeHeight,post->home.z-3);player.yaw=3.14159265f;player.forward=true;
    for(int i=0;i<200;++i)advanceLegacyPlayer(dt);player.clear();
    require(player.position.z<post->home.z-.3f,"The player walked through a shelf upright.");
    // One explosive shot: the upright and both bays it holds come loose, nearby boxes burst
    // into card panels, and the blast leaves fire, smoke, dust and sparks behind.
    double idleMS=0,blastMS=0;for(int i=0;i<60;++i){physics.step(false);idleMS+=physics.lastStepMS/60;}
    auto blast=[&](){physics.reset(12000,SceneKind::Legacy,true,true);watergun::Shot shot=workshopShot();physics.step(false,shot);shot.firing=false;blastMS=0;for(int i=0;i<90;++i){physics.step(false,shot);blastMS+=physics.lastStepMS/90;}};
    const unsigned crates=workshopCount(shooter::BodyKind::Crate);blast();
    unsigned puffs[8]{};for(const auto& p:physics.shopPuffs)++puffs[p.kind];
    const unsigned chunks=workshopCount(shooter::BodyKind::CrateChunk);
    require(physics.shopReleased>=20 && physics.shopBroken>=1 && workshopCount(shooter::BodyKind::Crate)<crates && chunks>=6,"A blast did not free the shelving or burst the boxes.");
    require(puffs[Smoke]>0 && puffs[Dust]>0 && puffs[Fleck]>0,"The blast left no smoke, dust or card flecks.");
    for(const auto& b:physics.boxes)require(b.actor->getGlobalPosition().isFinite(),"Non-finite Workshop body after a blast.");
    // Same shot, same result.
    const uint64_t first=physics.hash();const unsigned released=physics.shopReleased,broken=physics.shopBroken;blast();
    require(physics.hash()==first && physics.shopReleased==released && physics.shopBroken==broken,"The same Workshop blast gave a different result.");
    // Spent card is retired and the particles die out.
    for(int i=0;i<60*20;++i)physics.step(false);
    require(workshopCount(shooter::BodyKind::CrateChunk)==0 && physics.shopPuffs.empty(),"Workshop card pieces or particles were never retired.");
    physics.mode(saved.exact,saved.threads);physics.reset(saved.capacity,saved.scene);settings=saved;
    if(logFile){fprintf(logFile,"Workshop test passed: %u boxes on 90 uprights / 160 decks, walked in over the bridge, upright solid, one blast freed %u parts and burst %u boxes into %u pieces with %u smoke / %u dust / %u fire / %u spark / %u fleck particles, repeatable, all retired after 20 s. Whole step %.2f ms idle, %.2f ms over the 1.5 s after the blast.\n",
        crates,released,broken,chunks,puffs[Smoke],puffs[Dust],puffs[Fire],puffs[Spark],puffs[Fleck],idleMS,blastMS);fflush(logFile);}
}
// Pictures: the hall from the bridge, down an aisle, from above, then a blast and its aftermath.
void workshopGraphicsTest(){
    auto savedPlayer=player;auto savedGraphics=graphics;bool oldGun=gunMode,oldShooter=shooterApp,oldPreview=preview,oldVisible=integratedOverlay.visible;
    auto aimAt=[&](PhVec3 point){PhVec3 d=point-player.position;player.yaw=atan2f(d.x,-d.z);player.pitch=atan2f(d.y,sqrtf(d.x*d.x+d.z*d.z));};
    physics.reset(12000,SceneKind::Legacy,true,true);gunMode=shooterApp=preview=true;ensureWeapon();integratedOverlay.visible=false;graphics.hud=false;renderState.capture(true);
    using workshop::world;
    player.position=PhVec3(112,4,workshop::bridgeZ);aimAt(world(-6,1.5f,.3f));captureName="workshop-bridge.bmp";for(int i=0;i<4;++i)render();
    player.position=world(-11,0,.3f)+PhVec3(0,3,0);aimAt(world(6,1.2f,.3f));captureName="workshop-aisle.bmp";for(int i=0;i<4;++i)render();
    player.position=world(-11.5f,9,-11.5f);aimAt(world(1,0,1));captureName="workshop-overview.bmp";for(int i=0;i<4;++i)render();
    require(glGetError()==GL_NO_ERROR,"Workshop failed to render.");
    watergun::Shot shot=workshopShot();PhVec3 target=shot.origin+PhVec3(0,0,3);physics.step(false,shot);shot.firing=false;
    // Down the aisle the shot came from, a few bays back.
    player.position=PhVec3(target.x-11,4.2f,shot.origin.z+.6f);aimAt(target-PhVec3(0,.8f,0));
    for(int i=0;i<3;++i)physics.step(false,shot);renderState.capture(true);captureName="workshop-blast.bmp";for(int i=0;i<4;++i)render();
    for(int i=0;i<12;++i)physics.step(false,shot);renderState.capture(true);captureName="workshop-burst.bmp";for(int i=0;i<4;++i)render();
    for(int i=0;i<30;++i)physics.step(false,shot);renderState.capture(true);captureName="workshop-collapse.bmp";for(int i=0;i<4;++i)render();
    for(int i=0;i<180;++i)physics.step(false,shot);renderState.capture(true);captureName="workshop-aftermath.bmp";for(int i=0;i<4;++i)render();
    require(glGetError()==GL_NO_ERROR,"Workshop blast failed to render.");
    player=savedPlayer;graphics=savedGraphics;gunMode=oldGun;shooterApp=oldShooter;preview=oldPreview;integratedOverlay.visible=oldVisible;
    if(logFile){fprintf(logFile,"Workshop graphics passed: bridge, aisle, overview, blast, collapse and aftermath pictures.\n");fflush(logFile);}
}
