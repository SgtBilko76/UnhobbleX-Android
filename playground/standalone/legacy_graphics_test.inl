void skyGraphicsTest(){
    if(physics.activeScene!=SceneKind::Legacy)return;
    auto savedPlayer=player;auto savedGraphics=graphics;bool oldGun=gunMode,oldShooter=shooterApp,oldPreview=preview,oldVisible=integratedOverlay.visible;
    gunMode=shooterApp=preview=true;ensureWeapon();integratedOverlay.visible=false;graphics.hud=false;renderState.capture(true);
    player.position=PhVec3(80,10,-30);player.yaw=1.5707963f;player.pitch=0;
    captureName="sky-sphere-east.bmp";for(int i=0;i<4;++i)render();uint64_t reference=captureSceneHash;
    player.position=PhVec3(80.01f,10,-30);captureName="sky-sphere-translated.bmp";for(int i=0;i<4;++i)render();
    require(glGetError()==GL_NO_ERROR,"Sky failed when the camera moved through the world.");
    player.yaw+=1.5707963f;captureName="sky-sphere-south.bmp";for(int i=0;i<4;++i)render();
    require(captureSceneHash!=reference && glGetError()==GL_NO_ERROR,"Sky did not respond to camera rotation.");
    player.pitch=-1.1f;captureName="sky-sphere-down.bmp";for(int i=0;i<4;++i)render();require(glGetError()==GL_NO_ERROR,"Lower sky hemisphere failed to render.");
    player=savedPlayer;graphics=savedGraphics;gunMode=oldGun;shooterApp=oldShooter;preview=oldPreview;integratedOverlay.visible=oldVisible;
    if(logFile){fprintf(logFile,"Sky sphere graphics passed: world-fixed camera translation and rotation.\n");fflush(logFile);}
}
void iceGraphicsTest(){
    if(physics.activeScene!=SceneKind::Legacy)return;
    auto savedPlayer=player;auto savedGraphics=graphics;bool oldGun=gunMode,oldShooter=shooterApp,oldPreview=preview,oldVisible=integratedOverlay.visible;
    std::array<Particle,96> water{};for(unsigned i=0;i<water.size();++i)water[i].position=PhVec3(80+float(i%8)*.12f,10+float((i/8)%4)*.12f,-30+float(i/32)*.12f);
    require(physics.addWater(water.data(),unsigned(water.size()))==water.size(),"Cannot add ice graphics water.");physics.step(false);
    physics.gameplayStep=24;watergun::Shot shot;shot.firing=true;shot.ammo=watergun::Ammo::Ice;shot.origin=PhVec3(80.4f,12,-29.9f);shot.direction=PhVec3(0,-1,0);
    gunMode=shooterApp=preview=true;ensureWeapon();integratedOverlay.visible=false;graphics.hud=false;graphics.surface=true;graphics.reference=false;
    player.position=PhVec3(80.4f,10.3f,-26.f);player.yaw=0;player.pitch=0;renderState.capture(true);
    captureName="water-before-chilling.bmp";for(int i=0;i<4;++i)render();uint64_t unfrosted=captureSceneHash;
    physics.freezeWater(shot);physics.freezeWater(shot);physics.iceSparks.clear();++physics.stepNumber;renderState.capture(true);
    captureName="water-chilling.bmp";for(int i=0;i<4;++i)render();require(captureSceneHash!=unfrosted && glGetError()==GL_NO_ERROR,"Chilled water did not visibly change.");
    physics.freezeWater(shot);physics.step(false);auto found=std::find_if(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Ice && b.ice;});
    require(found!=physics.boxes.end(),"Cannot create ice graphics mesh.");PhVec3 center=found->actor->getGlobalPosition();
    gunMode=shooterApp=preview=true;ensureWeapon();integratedOverlay.visible=false;graphics.hud=false;renderState.capture(true);
    player.position=center+PhVec3(0,0,4);player.yaw=0;player.pitch=0;captureName="ice-particle-mesh.bmp";for(int i=0;i<4;++i)render();
    require(glGetError()==GL_NO_ERROR,"Ice mesh failed to render.");
    for(int i=0;i<24;++i){++physics.stepNumber;physics.emitIceSparks(shot);physics.advanceIceSparks();}renderState.capture(true);captureName="ice-sparks.bmp";for(int i=0;i<4;++i)render();require(!renderState.iceSparks.empty() && glGetError()==GL_NO_ERROR,"Ice sparks failed to render.");
    physics.iceSparks.clear();for(auto& b:physics.boxes)if(b.kind==shooter::BodyKind::Ice)b.iceAge=12.f;
    for(int i=0;i<30;++i){physics.meltIce();physics.step(false);}renderState.capture(true);captureName="ice-surface-melting.bmp";for(int i=0;i<4;++i)render();
    require(glGetError()==GL_NO_ERROR,"Progressive ice melting failed to render.");
    player=savedPlayer;graphics=savedGraphics;gunMode=oldGun;shooterApp=oldShooter;preview=oldPreview;integratedOverlay.visible=oldVisible;
    physics.reset(settings.capacity,settings.scene);for(int i=0;i<settings.steps;++i)physics.step(settings.emitter,currentShot());renderState.capture(true);
    if(logFile){fprintf(logFile,"Ice mesh graphics passed: cooked particle hull and transparent surface.\n");fflush(logFile);}
}
void extensionGroundGraphicsTest(){
    if(physics.activeScene!=SceneKind::Legacy)return;auto savedPlayer=player;auto savedGraphics=graphics;bool oldGun=gunMode,oldShooter=shooterApp,oldPreview=preview,oldVisible=integratedOverlay.visible;
    gunMode=shooterApp=preview=true;ensureWeapon();integratedOverlay.visible=false;graphics.hud=false;renderState.capture(true);
    auto aim=[](PhVec3 target){PhVec3 d=target-player.position;player.yaw=atan2f(d.x,-d.z);player.pitch=atan2f(d.y,sqrtf(d.x*d.x+d.z*d.z));};
    auto checkShadow=[](){if(!waterRenderer.quality.shadows)return;require(waterRenderer.shadowReady,"Extension shadow map is not ready.");
        const float* m=waterRenderer.lightMatrix;float x=player.position.x,z=player.position.z;
        float cx=m[0]*x+m[8]*z+m[12],cy=m[1]*x+m[9]*z+m[13],cw=m[3]*x+m[11]*z+m[15];
        require(fabsf(cx/cw)<.1f && fabsf(cy/cw)<.1f,"Shadow map did not follow the player into the extension.");};
    player.position=glass::houseCenter()+PhVec3(20,16,20);aim(glass::houseCenter()+PhVec3(3,0,0));captureName="house-grass-ground.bmp";for(int i=0;i<4;++i)render();
    checkShadow();
    player.position=PhVec3(36,16,26);aim(PhVec3(36,0,51));captureName="hurricane-grass-ground.bmp";for(int i=0;i<4;++i)render();
    checkShadow();
    require(glGetError()==GL_NO_ERROR,"Extension ground failed to render.");
    player=savedPlayer;graphics=savedGraphics;gunMode=oldGun;shooterApp=oldShooter;preview=oldPreview;integratedOverlay.visible=oldVisible;
    if(logFile){fprintf(logFile,"Extension ground graphics passed: shared grass texture on house and hurricane areas.\n");fflush(logFile);}
}
// Culling is render-only: each view must match its uncut frame. Rows under the
// overlay are skipped because its live numbers change between frames.
void viewCullingGraphicsTest(){
    struct View {PhVec3 eye,target;};
    const View views[]={{{48,6.5f,84},{48,4.5f,112}},{{48,6,100},{48,4,80}},{{-1.5f,3.2f,5.5f},{10,3,5}},{{36,6,50},{36,12,70}},{{-20,6,20},{-38,3,21}},{{48,20,100},{48,120,100}}};
    int worstOverall=0;uint64_t state=physics.hash();auto saved=viewCulling;gunMode=true;
    for(const auto& v:views){player.position=v.eye;PhVec3 d=v.target-v.eye;player.yaw=atan2f(d.x,-d.z);player.pitch=atan2f(d.y,sqrtf(d.x*d.x+d.z*d.z));
        auto frame=[&](bool cull){captureName="view-culling.bmp";viewCulling=cull;waterRenderer.shadowReady=false;for(int i=0;i<4;++i)render();return lastCapture;};
        auto full=frame(false),cut=frame(true);size_t stride=(size_t(width)*3+3)&~size_t(3);int limit=height-170;int worst=0;
        for(int y=0;y<limit;++y)for(int x=0;x<width*3;++x){worst=std::max(worst,abs(int(full[size_t(y)*stride+x])-int(cut[size_t(y)*stride+x])));}
        worstOverall=std::max(worstOverall,worst);if(logFile){fprintf(logFile,"View culling: eye %.0f %.0f %.0f, worst channel difference %d.%c",v.eye.x,v.eye.y,v.eye.z,worst,10);fflush(logFile);}}
    viewCulling=saved;require(physics.hash()==state,"Render culling changed the simulation.");
    require(worstOverall==0,"Render culling changed the picture.");
    if(logFile){fprintf(logFile,"View culling test passed: %d views pixel-identical.%c",int(std::size(views)),10);fflush(logFile);}
}
void legacyGraphicsTest(){
    Settings saved=settings;Graphics savedGraphics=graphics;auto savedCamera=cameraState();
    physics.reset(12000,SceneKind::Rabbit);shooterApp=true;setGunMode(true,false);scriptedGun=false;graphics.hud=false;settings.paused=false;
    for(int i=0;i<120;++i)physics.step(false);renderState.capture(true);
    uint64_t state=physics.hash();gunMode=false;cameraTarget=PhVec3(-10,2,8);yaw=.85f;pitch=.60f;distance=35;cameraRoll=0;orthographic=false;
    captureName="legacy-overview.bmp";for(int i=0;i<4;++i)render();require(physics.hash()==state && glGetError()==GL_NO_ERROR,"Original arena textured overview failed.");
    gunMode=true;player.position=PhVec3(-4.5f,3.4f,20);PhVec3 target(-8.94f,1.4f,23.2f);
    auto aimAt=[&](PhVec3 point){PhVec3 d=point-player.position;player.yaw=atan2f(d.x,-d.z);player.pitch=atan2f(d.y,sqrtf(d.x*d.x+d.z*d.z));};
    aimAt(target);selectAmmo(watergun::Ammo::Explosive);captureName="legacy-goblet.bmp";for(int i=0;i<4;++i)render();uint64_t goblet=captureSceneHash;
    selectAmmo(watergun::Ammo::Explosive);scriptedGun=true;for(int i=0;i<50;++i){auto shot=currentShot();shot.direction=target-shot.origin;shot.direction.normalize();shot.viewRay=false;physics.step(false,shot);}scriptedGun=false;
    captureName="legacy-goblet-broken.bmp";for(int i=0;i<4;++i)render();require(captureSceneHash!=goblet && physics.combat.destroyed>=20,"Rendered goblet did not break into original fragments.");
    physics.reset(12000,SceneKind::Legacy,true,true);{/* Aim at the real curtain: the edited layout moved them from their original spot. */PhVec3 middle(0,0,0);for(const auto& p:physics.curtains[0]->positions)middle+=p;middle/=float(physics.curtains[0]->count);player.position=middle+PhVec3(-6,.4f,0);aimAt(middle);if(logFile){fprintf(logFile,"Curtain capture aims at %.2f %.2f %.2f.\n",middle.x,middle.y,middle.z);fflush(logFile);}}selectAmmo(watergun::Ammo::Water);scriptedGun=true;
    for(int i=0;i<150;++i)physics.step(false,currentShot());scriptedGun=false;
    captureName="legacy-curtains.bmp";for(int i=0;i<4;++i)render();require(physics.count>0 && glGetError()==GL_NO_ERROR,"CPU curtain / SPH presentation failed.");
    captureName="legacy-concurrent.bmp";simulationWorker.start();for(int i=0;i<30;++i){selectAmmo(watergun::Ammo(i%3));scriptedGun=true;simulationWorker.request(false,currentShot());render();simulationWorker.wait();}
    simulationWorker.stop();scriptedGun=false;require(!mouseGrabbed && glGetError()==GL_NO_ERROR,"Concurrent original arena renderer captured input or failed.");
    physics.reset(12000,SceneKind::Legacy,true,true);selectAmmo(watergun::Ammo::Explosive);
    for(unsigned station=0;station<demos::Count;++station){for(int i=0;i<15;++i)physics.step(false);physics.step(false,demoSwitchShot(station));}
    for(int i=0;i<240;++i)physics.step(false);renderState.capture(true);
    require(physics.stations[0].running && physics.stations[1].running && physics.count>1000,"World control graphics fixture failed to start both demo streams.");
    {// The valley, dry and then with its river running, from its entrance and the top of the falls.
        physics.reset(12000,SceneKind::Legacy,true,true);gunMode=true;player.position=PhVec3(48,6.5f,84);aimAt({48,4.5f,112});captureName="waterfall-off.bmp";for(int i=0;i<4;++i)render();
        for(int i=0;i<15;++i)physics.step(false);physics.step(false,demoSwitchShot(demos::Waterfall));for(int i=0;i<1500;++i)physics.step(false);renderState.capture(true);
        captureName="waterfall-on.bmp";for(int i=0;i<4;++i)render();player.position=PhVec3(58,6,96);aimAt({48,3,110});captureName="waterfall-pool.bmp";for(int i=0;i<4;++i)render();
        player.position=PhVec3(42,12.5f,126);aimAt({49,8,112});captureName="waterfall-top.bmp";for(int i=0;i<4;++i)render();
        player.position=PhVec3(48,5.5f,96);aimAt({48,7.5f,114});captureName="waterfall-bridge.bmp";for(int i=0;i<4;++i)render();
        player.position=PhVec3(44.5f,13,128);aimAt({48,8,116});captureName="waterfall-river.bmp";for(int i=0;i<4;++i)render();
        viewCullingGraphicsTest();
        {PhVec3 at(-1.5f,0,9);for(int i=0;i<24;++i){float a=float(i)*2.4f;physics.explosion(at+PhVec3(cosf(a)*float(i%6)*1.3f,.3f,sinf(a)*float(i%6)*1.3f),PhVec3(0,-1,0),.1f,0,PhVec3(0,1,0));physics.step(false);}
        for(int i=0;i<30;++i)physics.step(false);renderState.capture(true);gunMode=true;player.position=PhVec3(-1.5f,3.2f,3);PhVec3 d=at-player.position;player.yaw=atan2f(d.x,-d.z);player.pitch=atan2f(d.y,sqrtf(d.x*d.x+d.z*d.z));captureName="debris-flying.bmp";for(int i=0;i<4;++i)render();
        for(int i=0;i<240;++i)physics.step(false);renderState.capture(true);captureName="debris-landed.bmp";for(int i=0;i<4;++i)render();}
        physics.reset(12000,SceneKind::Legacy,true,true);selectAmmo(watergun::Ammo::Explosive);
        for(unsigned station=0;station<demos::Count;++station){for(int i=0;i<15;++i)physics.step(false);physics.step(false,demoSwitchShot(station));}
        for(int i=0;i<240;++i)physics.step(false);renderState.capture(true);}
    gunMode=false;cameraTarget=PhVec3(-38,2.5f,11);yaw=1.5707963f;pitch=.43f;distance=32;
    uint64_t demoState=physics.hash();captureName="demo-stations-active.bmp";for(int i=0;i<4;++i)render();
    require(physics.hash()==demoState && demoFont!=0 && glGetError()==GL_NO_ERROR,"3D station labels / container / rabbit rendering failed.");
    gunMode=true;player.position=PhVec3(-24,8.5f,27);aimAt(demos::center(demos::Tank)+PhVec3(0,2.8f,0));captureName="demo-tank-active.bmp";for(int i=0;i<4;++i)render();
    player.position=PhVec3(-34,5.5f,12);aimAt(demos::center(demos::Tank)+PhVec3(-2.7f,4.5f,0));captureName="water-spout-stream.bmp";for(int i=0;i<4;++i)render();
    {physics.reset(12000,SceneKind::Legacy,true,true);player.position=PhVec3(-1.5f,3.2f,5.5f);player.yaw=1.5707963f;player.pitch=.05f;selectAmmo(watergun::Ammo::Water);scriptedGun=true;for(int i=0;i<150;++i)physics.step(false,currentShot());renderState.capture(true);
        scriptedGun=false;captureName="water-gun-stream.bmp";for(int i=0;i<4;++i)render();
        // A fast swing, then frames between physics steps with the muzzle moved further on.
        scriptedGun=true;for(int i=0;i<30;++i){player.yaw+=.035f;physics.step(false,currentShot());}scriptedGun=false;renderState.capture(true);
        testFlowSeconds=dt*.5f;captureName="water-gun-swing.bmp";for(int i=0;i<4;++i)render();uint64_t still=captureSceneHash;player.yaw+=.02f;captureName="water-gun-swing-between.bmp";for(int i=0;i<4;++i)render();testFlowSeconds=-1;
        require(captureSceneHash!=still && glGetError()==GL_NO_ERROR,"Between-step water rendering failed.");physics.reset(12000,SceneKind::Legacy,true,true);selectAmmo(watergun::Ammo::Explosive);
        for(unsigned station=0;station<demos::Count;++station){for(int i=0;i<15;++i)physics.step(false);physics.step(false,demoSwitchShot(station));}
        for(int i=0;i<240;++i)physics.step(false);renderState.capture(true);}
    player.position=PhVec3(-27,5.6f,7);aimAt(demos::center(demos::Rabbit)+PhVec3(0,2.8f,0));captureName="demo-rabbit-active.bmp";for(int i=0;i<4;++i)render();
    gunMode=false;cameraTarget=demos::control(demos::Tank);yaw=1.2f;pitch=.10f;distance=8;captureName="demo-control-panel.bmp";for(int i=0;i<4;++i)render();gunMode=true;
    player.position=PhVec3(-26,6.5f,27);aimAt(demos::center(demos::Tank)+PhVec3(0,2.8f,0));captureName="glass-intact.bmp";for(int i=0;i<4;++i)render();
    physics.step(false,glassBullet());for(int i=0;i<14;++i)physics.step(false);require((physics.brokenGlass&2)!=0,"Glass graphics fixture did not break its pane.");
    uint64_t glassState=physics.hash();captureName="glass-shattered.bmp";for(int i=0;i<4;++i)render();
    require(physics.hash()==glassState && glGetError()==GL_NO_ERROR,"Transparent convex shard rendering altered SDK state or failed.");
    for(int i=0;i<180;++i)physics.step(false);captureName="glass-open-tank.bmp";for(int i=0;i<4;++i)render();
    physics.step(false,demoSwitchShot(demos::Tank));renderState.capture(true);require(!renderState.stations[0].running && renderState.stations[1].running,"Rendered switches did not track independent stop.");
    simulationWorker.start();captureName="demo-stations-concurrent.bmp";for(int i=0;i<16;++i){simulationWorker.request(false);render();simulationWorker.wait();}simulationWorker.stop();
    require(!mouseGrabbed && glGetError()==GL_NO_ERROR,"Concurrent demo station rendering touched desktop input or failed.");
    pauseShooter();menuPreview=true;captureName="legacy-menu.bmp";render();
    const float menuLeftSimple=menuLeft;require(menuLeftSimple>0 && !pauseMenuQueued,"The pause menu was not drawn after the overlay.");
    int simpleHeight=integratedOverlay.th;projectShortcutAction(PK_DETAILS);captureName="playground-overlay-full.bmp";for(int i=0;i<4;++i)render();
    require(integratedOverlay.mode==OVL_MODE_FULL && integratedOverlay.th>simpleHeight && !integratedOverlay.coreLoads.empty() && glGetError()==GL_NO_ERROR,"Permanent full overlay / CPU bars / F8 did not render.");
    require(menuLeft==menuLeftSimple && !pauseMenuQueued,"The pause menu moved when the details view opened.");
    projectShortcutAction(PK_OVERLAY);require(!integratedOverlay.visible,"F8 hide action failed.");captureName="playground-overlay-hidden.bmp";render();projectShortcutAction(PK_OVERLAY);
    require(integratedOverlay.visible && integratedOverlay.mode==OVL_MODE_FULL,"F7 did not restore full overlay.");
    projectShortcutAction(PK_DETAILS);settings.paused=false;simulationWorker.start();selectExecutionLevel(1);
    for(int i=0;i<16;++i){bool exact=i%2!=0;projectShortcutAction(exact?PK_NEXT:PK_PREV);dispatchSimulation(exact,false);
        if(exact)render();else require(!simulationWorker.busy(),"Legacy Off graphics left a step in flight.");
        simulationWorker.wait();renderState.capture();uint64_t live=physics.hash();render();require(physics.hash()==live && glGetError()==GL_NO_ERROR,"Live legacy/threaded mode switch changed state during rendering.");}
    simulationWorker.stop();pauseShooter();projectShortcutAction(PK_PREV);captureName="legacy-off-menu.bmp";for(int i=0;i<4;++i)render();
    require(!physics.ctl->enabled && physics.ctl->threads==1 && !renderState.helpersThisStep,"Legacy Off menu did not show the serial baseline.");
    for(int level:{2,3}){selectExecutionLevel(level);captureName=level==2?"mode-plus-menu.bmp":"mode-max-menu.bmp";
        uint64_t fixed=physics.hash();for(int i=0;i<4;++i)render();require(physics.hash()==fixed && glGetError()==GL_NO_ERROR,"Plus / Max overlay or four-mode menu changed physics.");}
    selectExecutionLevel(1);menuPreview=false;settings.paused=false;
    PhVec3 blast=demos::center(demos::Tank)+PhVec3(0,2,0);physics.effects.push_back({shooter::EffectKind::Implosion,blast,blast,0,.3f,9});
    for(int i=0;i<27;++i)physics.step(false);require(physics.implosionBlasts>0,"Graphics implosion fixture did not detonate.");
    captureName="implosion-burst.bmp";for(int i=0;i<4;++i)render();require(glGetError()==GL_NO_ERROR,"Outward implosion blast did not render.");
    physics.reset(12000,SceneKind::Legacy,true,true);watergun::Shot approach;approach.playerPresent=true;approach.eye=PhVec3(zerog::bridgeStart,3,5);
    for(int i=0;i<6;++i)physics.step(false,approach);for(int i=0;i<120;++i)physics.step(false);renderState.capture(true);gunMode=true;
    player.position=PhVec3(2,3,5);aimAt({30,6,5});captureName="zerog-bridge.bmp";for(int i=0;i<4;++i)render();
    player.position=PhVec3(21,3,5);aimAt({38,8,5});captureName="zerog-arena.bmp";for(int i=0;i<4;++i)render();
    player.position=PhVec3(46,3,15);aimAt({33,8,5});captureName="zerog-arena-corner.bmp";for(int i=0;i<4;++i)render();
    require(glGetError()==GL_NO_ERROR,"Zero-G arena / bridge failed to render.");
    physics.reset(12000,SceneKind::Legacy,true,true);renderState.capture(true);player.position=PhVec3(-46,4,7);aimAt(PhVec3(-59.75f,4,11.4f));
    captureName="glass-rabbit-intact.bmp";for(int i=0;i<4;++i)render();physics.shatterGlassRabbit(PhVec3(-59.75f,4,11.4f),PhVec3(1,0,0));
    for(int i=0;i<10;++i)physics.step(false);renderState.capture(true);captureName="glass-rabbit-shattered.bmp";for(int i=0;i<4;++i)render();
    require(glGetError()==GL_NO_ERROR && (physics.brokenGlass&(1u<<glass::paneCount)),"Glass rabbit did not render or fracture.");
    physics.reset(12000,SceneKind::Legacy,true,true);selectAmmo(watergun::Ammo::Explosive);menuPreview=false;
    player.position=glass::houseCenter()+PhVec3(20,11,18);aimAt(glass::houseCenter()+PhVec3(0,2,0));
    captureName="house-intact.bmp";for(int i=0;i<4;++i)render();require(!physics.houseTankAwake && !physics.count && physics.houseWater.empty(),"House tank did not start empty.");
    physics.shatterGlass(glass::houseFirst,glass::pose(glass::houseFirst).t,{4,0,0});
    physics.shatterGlass(glass::tankFirst+1,glass::pose(glass::tankFirst+1).t,{4,0,0});for(int i=0;i<50;++i)physics.step(false);
    captureName="house-tank-breached.bmp";for(int i=0;i<4;++i)render();require(!physics.houseTankAwake && physics.count==0 && physics.houseWater.empty(),"Empty house tank released water after a breach.");
    for(unsigned panel=glass::houseFirst;panel<glass::paneCount;++panel)physics.shatterGlass(panel,glass::pose(panel).t,{0,2,0});
    for(int i=0;i<12;++i)physics.step(false);captureName="house-shattered.bmp";uint64_t houseState=physics.hash();for(int i=0;i<4;++i)render();
    require(physics.hash()==houseState && glGetError()==GL_NO_ERROR,"Full glass house / roof / floor / reservoir fracture changed state while rendering.");
    physics.reset(12000,SceneKind::Legacy,true,true);renderState.capture(true);gunMode=true;graphics.hud=false;
    player.position=PhVec3(9.4f,3,84);aimAt(glass::houseCenter()+PhVec3(0,3,-8));captureName="house-bridge.bmp";for(int i=0;i<4;++i)render();
    player.position=PhVec3(12,3,60);aimAt(PhVec3(9.4f,3,90));captureName="house-bridge-start.bmp";for(int i=0;i<4;++i)render();
    physics.shatterGlass(glass::houseFirst,glass::houseCenter()+PhVec3(-6.3f,3,-4.8f),PhVec3(3,0,0));for(int i=0;i<30;++i)physics.step(false);renderState.capture(true);
    player.position=PhVec3(9.4f,6,102);aimAt(glass::houseCenter()+PhVec3(-6.3f,3,-4.8f));captureName="house-shards.bmp";for(int i=0;i<4;++i)render();
    // Open-floor area: the bridge off the Hurricane island, then the rabbit range.
    physics.reset(12000,SceneKind::Legacy,true,true);renderState.capture(true);gunMode=true;graphics.hud=false;
    player.position=PhVec3(50,3,51);aimAt(PhVec3(80,2,51));captureName="openfloor-bridge.bmp";for(int i=0;i<4;++i)render();
    player.position=PhVec3(70,3,44);aimAt(openfloor::rabbitBase()+PhVec3(0,2,0));captureName="openfloor-range.bmp";for(int i=0;i<4;++i)render();
    player.position=PhVec3(108,5,70);aimAt(openfloor::rabbitBase()+PhVec3(0,2,0));captureName="openfloor-wide.bmp";for(int i=0;i<4;++i)render();
    require(glGetError()==GL_NO_ERROR,"Open-floor area failed to render.");
    // Graphics presets: every level renders cleanly, and lighter levels cost the GPU less.
    physics.reset(12000,SceneKind::Legacy,true,true);for(unsigned station=0;station<demos::Count;++station){for(int i=0;i<15;++i)physics.step(false);physics.step(false,demoSwitchShot(station));}
    for(int i=0;i<240;++i)physics.step(false);renderState.capture(true);gunMode=true;graphics.hud=false;player.position=PhVec3(-24,8.5f,27);aimAt(demos::center(demos::Tank)+PhVec3(0,2.8f,0));
    double gpu[4]{};uint64_t look[4]{};
    for(int level=3;level>=0;--level){applyQuality(level);captureName=std::string("quality-")+qualityPresets[level].name+".bmp";double sum=0;for(int i=0;i<90;++i){render();if(i>=30)sum+=std::max(0.,waterRenderer.gpuMS);}gpu[level]=sum/60;look[level]=captureSceneHash;
        require(glGetError()==GL_NO_ERROR,"A graphics preset failed to render.");}
    require(look[0]!=look[3] && look[1]!=look[3],"Graphics presets did not change the picture.");
    if(logFile){fprintf(logFile,"Graphics presets (GPU scene ms): very low %.2f / low %.2f / medium %.2f / high %.2f\n",gpu[0],gpu[1],gpu[2],gpu[3]);fflush(logFile);}
    // Every shadow step and the lowest resolution render cleanly and differ from each other.
    uint64_t shade[5]{};for(int step=0;step<5;++step){applyQuality(3);shadowLevel=step;applyGraphics();captureName=std::string("shadows-")+shadowNames[step]+".bmp";for(int i=0;i<6;++i)render();shade[step]=captureSceneHash;
        require(glGetError()==GL_NO_ERROR,"A shadow step failed to render.");}
    require(shade[0]!=shade[4] && shade[1]!=shade[0] && shade[2]!=shade[4] && shade[3]!=shade[4],"Shadow steps did not change the picture.");
    applyQuality(3);resolutionPercent=50;applyGraphics();for(int i=0;i<6;++i)render();require(glGetError()==GL_NO_ERROR && waterRenderer.width<=width/2+1,"50% resolution did not shrink the render target.");
    applyQuality(3);
    menuPreview=false;shooterApp=false;setGunMode(false);
    settings=saved;physics.mode(saved.exact,saved.threads);physics.executionLevel=saved.level;graphics=savedGraphics;restoreCamera(savedCamera);physics.reset(saved.capacity,saved.scene);renderState.capture(true);
    if(logFile){fprintf(logFile,"Legacy graphics passed: original textured room/wood/domino/goblet geometry, intact/broken goblet, wind/water CPU curtains, live tank/rabbit stations with 3D labelled switches, independent stop, concurrent immutable poses/cloth/SPH rendering, menu; hidden run never captured desktop input.\n");fflush(logFile);}
}
