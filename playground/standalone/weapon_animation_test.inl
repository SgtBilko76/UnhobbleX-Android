void weaponAnimationTest(){
    ensureWeapon();require(animatedWeapon.available && animatedWeapon.parts.size()==32 && animatedWeapon.sampleHz==60 && animatedWeapon.clipCount==5,"Blender weapon rig did not load.");
    require(animatedWeapon.clips[0].frames==29 && animatedWeapon.clips[1].frames==399 && animatedWeapon.clips[2].frames==399 && animatedWeapon.clips[3].frames==399 && animatedWeapon.clips[4].frames==285,"Weapon action ranges do not match Blender.");
    WeaponAnimation a;a.beginInspect();require(a.inspect==0,"First inspection did not start with animation one.");
    int reordered=0,seen[3]={1,0,0};for(int i=0;i<4096;++i){int expected=(a.inspect+1)%3;a.beginInspect();require(a.inspect>=0 && a.inspect<3,"Invalid inspection was selected.");if(a.inspect!=expected)++reordered;++seen[a.inspect];}
    require(reordered>850 && reordered<1200 && seen[0] && seen[1] && seen[2],"Inspections did not cycle through all three clips with 25 percent variation.");
    float thirdDifference=0;for(unsigned part=0;part<animatedWeapon.parts.size();++part){auto second=animatedWeapon.sample(2,part,2.f),third=animatedWeapon.sample(3,part,2.f);
        for(int i=0;i<16;++i)thirdDifference+=fabsf(second.v[i]-third.v[i]);}
    require(thirdDifference>.01f,"The new third inspection does not contain a distinct pose.");
    a.reset();a.fire();a.advance(1.f,false,true);a.inspect=WeaponAnimation::InspectOne;a.inspectTime=0;a.advance(2.f,false,true);WeaponAnimation plain=a;a.fire();a.advance(.12f,true,true);
    plain.inspectTime=a.inspectTime;unsigned index=0;for(unsigned i=0;i<animatedWeapon.parts.size();++i)if(animatedWeapon.parts[i].name=="Gun body")index=i;
    auto without=animatedWeapon.pose(index,plain),with=animatedWeapon.pose(index,a);float difference=0;for(int i=0;i<16;++i)difference+=fabsf(with.v[i]-without.v[i]);
    require(a.inspect==WeaponAnimation::InspectOne && a.inspectTime>2.f && a.recoilTime>0 && difference>.01f,"Shooting did not layer on the active inspection.");
    PhVec3 muzzle=animatedWeapon.muzzle(a);require(muzzle.isFinite() && muzzle.magnitude()<10,"Animated muzzle transform is invalid.");
    PhVec3 direction=animatedWeapon.muzzleDirection(a);require(direction.isFinite() && fabsf(direction.magnitude()-1)<.001f,"Animated muzzle direction is invalid.");
    watergun::Player aimPlayer;aimPlayer.yaw=.5f;aimPlayer.pitch=.2f;auto aimed=watergun::aim(aimPlayer,physics.rabbit,true,watergun::Ammo::Water,muzzle,1,direction);
    PhVec3 expected=aimPlayer.side()*direction.x+aimPlayer.up()*direction.y-aimPlayer.direction()*direction.z;expected.normalize();
    require(!aimed.viewRay && (aimed.direction-expected).magnitude()<.0001f,"Shots did not follow the animated barrel direction.");
    {watergun::Player horizontal;horizontal.position=PhVec3(50,10,50);horizontal.yaw=0;horizontal.pitch=0;
        auto low=watergun::aim(horizontal,physics.rabbit,true,watergun::Ammo::Water,muzzle,.5f),normal=watergun::aim(horizontal,physics.rabbit,true,watergun::Ammo::Water,muzzle,1.f);
        require(fabsf(low.direction.y)<.1f && (low.direction-normal.direction).magnitude()<.0001f,"Water pressure incorrectly tilted the nozzle upward.");}
    {auto savedPlayer=player;auto savedAnimation=weaponAnimation;auto savedAmmo=selectedAmmo;bool savedGun=gunMode,savedShooter=shooterApp,savedMouse=mouseGrabbed,savedGrenade=grenadePending,savedUse=usePending;
        player=aimPlayer;player.fire=true;gunMode=shooterApp=mouseGrabbed=true;selectedAmmo=watergun::Ammo::Water;grenadePending=usePending=false;weaponAnimation.reset();
        auto centered=currentShot();require(centered.viewRay && (centered.look-player.direction()).magnitude()<.0001f,"Normal firing did not aim at the crosshair.");
        animatedWeapon.beginInspect(weaponAnimation);weaponAnimation.advance(1.f,false,true);auto inspecting=currentShot();
        require(!inspecting.viewRay && (inspecting.look-inspecting.direction).magnitude()<.0001f,"Inspect firing did not follow the animated barrel.");
        player=savedPlayer;weaponAnimation=savedAnimation;selectedAmmo=savedAmmo;gunMode=savedGun;shooterApp=savedShooter;mouseGrabbed=savedMouse;grenadePending=savedGrenade;usePending=savedUse;}
    WeaponAnimation transition;animatedWeapon.beginInspect(transition);transition.advance(2.f,false,true);auto before=animatedWeapon.inspectPose(index,transition);
    animatedWeapon.beginInspect(transition);auto after=animatedWeapon.inspectPose(index,transition);float jump=0;for(int i=0;i<16;++i)jump+=fabsf(before.v[i]-after.v[i]);
    require(jump<.0001f && transition.inspectTime==0,"Restarting inspection caused a pose jump.");
    transition.advance(.12f,false,true);before=animatedWeapon.inspectPose(index,transition);animatedWeapon.beginInspect(transition);after=animatedWeapon.inspectPose(index,transition);jump=0;for(int i=0;i<16;++i)jump+=fabsf(before.v[i]-after.v[i]);
    require(jump<.0001f,"Restarting an inspection during a transition caused a pose jump.");
    animatedWeapon.cancelInspect(transition);transition.advance(.4f,false,true);after=animatedWeapon.inspectPose(index,transition);jump=0;for(int i=0;i<16;++i)jump+=fabsf(after.v[i]-animatedWeapon.parts[index].base.v[i]);require(jump<.0001f,"Cancelled inspection did not fade to rest.");
    WeaponAnimation alternate;auto start=animatedWeapon.motionPose(index,alternate);animatedWeapon.beginAlternate(alternate);after=animatedWeapon.motionPose(index,alternate);jump=0;for(int i=0;i<16;++i)jump+=fabsf(start.v[i]-after.v[i]);
    require(jump<.0001f && alternate.alternate==WeaponAnimation::AltEnter && alternate.alternateFrame==1,"Right-click transition did not begin smoothly at frame one.");
    alternate.advance(.5f,false,true);require(alternate.alternate==WeaponAnimation::AltLoop && alternate.alternateFrame>=15 && alternate.alternateFrame<17,"Right-click transition did not enter the frame 15 loop.");
    alternate.advance(3.f,false,true);require(alternate.alternate==WeaponAnimation::AltLoop && alternate.alternateFrame>=15 && alternate.alternateFrame<17,"Right-click hold did not loop frames 15 to 105.");
    alternate.advance(.8f,false,true);before=animatedWeapon.motionPose(index,alternate);animatedWeapon.endAlternate(alternate);after=animatedWeapon.motionPose(index,alternate);jump=0;for(int i=0;i<16;++i)jump+=fabsf(before.v[i]-after.v[i]);
    require(jump<.0001f && alternate.alternate==WeaponAnimation::AltExit && alternate.alternateFrame==105,"Right-click release did not blend into frame 105.");
    alternate.advance(39.f/30.f,false,true);after=animatedWeapon.motionPose(index,alternate);jump=0;for(int i=0;i<16;++i)jump+=fabsf(after.v[i]-animatedWeapon.parts[index].base.v[i]);
    require(alternate.alternate==WeaponAnimation::AltOff && jump<.0001f,"Right-click exit did not return to the base pose.");
    animatedWeapon.beginAlternate(alternate);alternate.advance(.2f,false,true);before=animatedWeapon.motionPose(index,alternate);animatedWeapon.endAlternate(alternate);after=animatedWeapon.motionPose(index,alternate);jump=0;for(int i=0;i<16;++i)jump+=fabsf(before.v[i]-after.v[i]);require(jump<.0001f,"Early right-click release caused a pose jump.");
    float frozen=a.inspectTime;a.advance(1.f,true,false);require(a.inspectTime==frozen,"Paused weapon animation continued advancing.");
    WeaponAnimation ball,explosive,water,ice,vacuum,blower;
    ball.fire(watergun::Ammo::Ball,1);explosive.fire(watergun::Ammo::Explosive,1);
    require(ball.recoilTime==0 && explosive.recoilAmount>ball.recoilAmount && ball.recoilDuration==.20f && explosive.recoilDuration==.22f,"Ball and explosive recoil did not match their firing cadence.");
    ball.advance(.10f,true,true,watergun::Ammo::Ball);ball.fire(watergun::Ammo::Ball);require(ball.recoilTime==0,"A subsequent shot did not restart the kick immediately.");
    for(int i=0;i<120;++i){water.advance(1.f/60,true,true,watergun::Ammo::Water,1);ice.advance(1.f/60,true,true,watergun::Ammo::Ice,1);vacuum.advance(1.f/60,true,true,watergun::Ammo::Vacuum,1);blower.advance(1.f/60,true,true,watergun::Ammo::Vacuum,1,true);}
    require(water.recoilTime<0 && water.sustainedAmount>0 && ice.sustainedAmount>water.sustainedAmount && blower.sustainedAmount>vacuum.sustainedAmount,"Continuous modes did not use distinct steady poses.");
    float steady=water.sustainedAmount;water.advance(.25f,true,true,watergun::Ammo::Water,1);require(fabsf(water.sustainedAmount-steady)<.001f,"Water recoil should remain steady while firing.");
    for(int i=0;i<60;++i)water.advance(1.f/60,true,true,watergun::Ammo::Water,2);require(water.sustainedAmount>steady*1.8f,"Water recoil did not respond to pressure.");
    water.fire(watergun::Ammo::Water,1,true);require(water.recoilTime==0 && water.recoilAmount==1,"Grenade recoil did not overlay the continuous weapon.");
    for(int i=0;i<120;++i)water.advance(1.f/60,false,true,watergun::Ammo::Water,2);require(water.sustainedAmount==0,"Continuous recoil did not relax after release.");
    if(logFile){fprintf(logFile,"Weapon animation passed: Blender clips, inspections, five firing modes, pressure, grenade overlay, animated muzzle and pause.\n");fflush(logFile);}
}
