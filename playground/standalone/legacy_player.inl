bool advanceMaxNoClip(float elapsed){
    if(settings.level!=3 || !legacyFly)return false;
    PhVec3 move=player.side()*float(int(player.right)-int(player.left))+player.direction()*float(int(player.forward)-int(player.back));
    move.y+=.8f*float(int(flyUp)-int(flyDown));if(move.magnitudeSquared()>0)move.normalize();
    player.position+=move*(std::clamp(elapsed,0.f,.05f)*10.f*(player.sprint?4.f:1.f));player.vertical=0;return true;
}
float legacyFloor(PhVec3 eye){
    PhVec3 origin=eye+PhVec3(0,.35f-watergun::eyeHeight,0);float nearest=100000.f;bool found=false;
    for(const auto& b:renderState.boxes)if((b.legacyObject>=0 || b.demo>=0) && !b.dynamic && b.kind!=shooter::BodyKind::DemoRabbit && b.kind!=shooter::BodyKind::GlassRabbit){float t=nearest;
        if(!shooter::boxRay(origin,{0,-1,0},b.renderPose,b.half,t))continue;
        // Original level meshes can have large bounds with holes inside them.
        // Use their actual triangles, not their bounding boxes, as walkable floor.
        if(b.legacyObject>=0){t=nearest;if(!physics.legacy.raycast(unsigned(b.legacyObject),b.renderPose,origin,{0,-1,0},t))continue;}
        nearest=t;found=true;}
    return found?origin.y-nearest:-100000.f;
}
float legacyJumpSpeed(){return (zerog::inside(player.position)?zerog::jumpSpeed:6.f)*1.732050808f;}
void updateDeepFloorRespawn(float seconds,bool contact){
    if(contact && player.deepFloorTimer<0)player.deepFloorTimer=0;
    if(player.deepFloorTimer<0)return;
    player.deepFloorTimer+=seconds;if(player.deepFloorTimer<2.f)return;
    player.position=PhVec3(-1.4841f,watergun::eyeHeight,5.5152f);player.vertical=0;player.deepFloorTimer=-1;
    legacyFly=flyUp=flyDown=flightCancel=false;maxFlightGesture.reset();
}
void advanceLegacyPlayer(float elapsed){
    if(advanceMaxNoClip(elapsed)){updateDeepFloorRespawn(std::clamp(elapsed,0.f,.05f),false);return;}
    float seconds=std::clamp(elapsed,0.f,.05f);PhVec3 move=player.side()*float(int(player.right)-int(player.left));
    move+=(legacyFly && settings.level==3?player.direction():PhVec3(sinf(player.yaw),0,-cosf(player.yaw)))*float(int(player.forward)-int(player.back));
    if(legacyFly)move.y+=float(int(flyUp)-int(flyDown));
    if(move.magnitudeSquared()>0)move.normalize();float length=seconds*(player.sprint?(legacyFly && settings.level==3?24.f:20.f):9.f);PhVec3 previous=player.position;
    unsigned steps=std::max(1u,unsigned(ceilf(length/.12f)));
    for(unsigned s=0;s<steps;++s){player.position+=move*(length/steps);
        for(int pass=0;pass<2;++pass)for(const auto& b:renderState.boxes){
            // Thin dominoes and small fragments react to the SDK player capsule;
            // walls, larger timber and room fixtures constrain walking here.
            if(b.kind==shooter::BodyKind::DemoRabbit)continue;
            // Sloped valley plates are ground only: the floor ray walks them.
            if(b.kind==shooter::BodyKind::Valley && waterfall::isPlate(b.half))continue;
            if((b.legacyObject<0 && b.demo<0 && b.kind!=shooter::BodyKind::Cover) || (b.dynamic && (b.legacyObject<0 || physics.legacy.objects[size_t(b.legacyObject)].group!=2)))continue;
            for(float level:{.42f,1.35f,2.45f}){
                PhMat34 collisionPose=b.renderPose;if(b.kind==shooter::BodyKind::GlassRabbit)collisionPose.t.y+=4.55f;
                PhVec3 center=player.position+PhVec3(0,level-watergun::eyeHeight,0),p=collisionPose%center;
                PhVec3 q(std::clamp(p.x,-b.half.x,b.half.x),std::clamp(p.y,-b.half.y,b.half.y),std::clamp(p.z,-b.half.z,b.half.z));
                PhVec3 delta=center-collisionPose*q;float reach=.38f*.38f-delta.y*delta.y;delta.y=0;float d=delta.magnitudeSquared();
                if(reach>0 && d>1e-10f && d<reach)player.position+=delta*(sqrtf(reach/d)-1);
            }
        }
        for(const auto& b:renderState.boxes)if(b.kind==shooter::BodyKind::DemoRabbit && (player.position-b.renderPose.t).magnitudeSquared()<144.f){
            player.position-=b.renderPose.t;player.collide(physics.rabbit);player.position+=b.renderPose.t;}
    }
    player.bob+=(player.position-previous).magnitude()*2;
    bool hitDeepFloor=false;
    if(!legacyFly){float floor=legacyFloor(player.position)+watergun::eyeHeight;
        player.vertical-=(zerog::inside(player.position)?zerog::gravity:worldGravity)*seconds;player.position.y+=player.vertical*seconds;
        if(player.position.y<floor){player.position.y=floor;player.vertical=0;
            hitDeepFloor=physics.deepFloorReady && fabsf(floor-watergun::eyeHeight-physics.deepFloorMax.y)<.5f;}}
    for(const auto& e:renderState.effects)if(e.kind==shooter::EffectKind::Implosion && e.age>=0)player.position+=shooter::pull(player.position,e.position,shooter::effectRadius(e),seconds*2*shooter::vacuumStrength(e));
    // Gravity bombs change gravity for the player as they do for everything else in the sphere.
    for(const auto& e:renderState.effects)if(e.kind==shooter::EffectKind::Gravity && e.age>=0 && (player.position-e.position).magnitudeSquared()<e.radius*e.radius){
        const float base=zerog::inside(player.position)?0.f:worldGravity;
        switch(e.bomb){
        case shooter::BombRepulsor:player.position+=shooter::pull(player.position,e.position,e.radius,-seconds*3);break;
        case shooter::BombZeroG:player.vertical+=(base+2.f)*seconds;break;
        case shooter::BombLift:player.vertical=std::min(player.vertical+(base+16.f)*seconds,12.f);break;
        case shooter::BombCrush:player.vertical-=worldGravity*2.5f*seconds;break;
        }}
    // Rescue a player who falls beyond the finite catch-floor bounds as well.
    if(physics.deepFloorReady && player.position.y<physics.deepFloorMax.y-20)hitDeepFloor=true;
    updateDeepFloorRespawn(seconds,hitDeepFloor);
}
