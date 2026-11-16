void revisionTest(){
    if(!physics.rabbitAvailable)return;Settings saved=settings;selectExecutionLevel(1);
    physics.reset(12000,SceneKind::Rabbit,true,false);physics.spawnBody({40,20,0},{.1f,.1f,.1f},shooter::BodyKind::Debris,{0,0,0});
    auto* falling=physics.boxes.back().actor;falling->setLinearDamping(0);
    for(int i=0;i<30;++i)physics.step(false);
    require(fabsf(falling->getLinearVelocity().y+worldGravity*.5f)<.12f && fabsf((20-falling->getGlobalPosition().y)-worldGravity*.125f)<.15f,"SDK free fall does not match the player-scaled Earth gravity.");
    watergun::Player jumper;jumper.reset(physics.rabbit);jumper.jump();float peak=jumper.position.y;
    for(int i=0;i<16;++i){jumper.advance(.05f,physics.rabbit);peak=std::max(peak,jumper.position.y);}
    require(peak>watergun::eyeHeight+.5f && peak<watergun::eyeHeight+1.2f && jumper.position.y==watergun::eyeHeight,"Player jump still has excessive hang time.");
    physics.reset(12000,SceneKind::Rabbit,true,true);watergun::Shot ball;ball.firing=true;ball.ammo=watergun::Ammo::Ball;ball.origin=PhVec3(40,4,0);
    for(int i=0;i<20;++i)physics.step(false,ball);
    unsigned balls=unsigned(std::count_if(physics.boxes.begin(),physics.boxes.end(),[](const Box& b){return b.kind==shooter::BodyKind::Ball;}));
    require(balls>=2 && physics.combat.shots==balls && physics.effects.empty(),"Ammo 1 did not fire repeatable, non-explosive green balls.");
    physics.reset(12000,SceneKind::Rabbit,true,false);physics.combatEnabled=true;
    physics.spawnBody({40,5,0},{.18f,.18f,.18f},shooter::BodyKind::Grenade,{0,0,0},1.6f);
    for(int i=0;i<110 && physics.effects.empty();++i)physics.step(false);
    require(!physics.effects.empty() && physics.effects[0].kind==shooter::EffectKind::Implosion,"Physical grenade did not enter its vacuum phase.");
    auto initial=physics.effects[0];require(initial.rise>=3.f/1.7f && initial.rise<6.f/1.7f,"Implosion rise must be between one and two physical metres.");require(initial.duration==5.f && shooter::effectRadius(initial)==9,"Vacuum did not start at its original radius with five-second duration.");
    shooter::Effect probe=initial;probe.age=2.25f;require(fabsf(shooter::vacuumStrength(probe)-1.5f)<.001f,"Vacuum peak is not 150 percent.");probe.age=2.75f;require(fabsf(shooter::vacuumStrength(probe)-.5f)<.001f,"Vacuum minimum is not 50 percent.");probe.age=1.75f;require(shooter::vacuumStrength(probe)==1.f,"Vacuum varied before two seconds.");
    Particle outer{};outer.position=initial.position+PhVec3(12,.5f,0);float startX=outer.position.x;require(physics.addWater(&outer,1)==1,"Cannot add expanding-vacuum probe.");
    float previous=9;
    for(int i=1;i<=294;++i){physics.step(false);require(!physics.implosionBlasts && !physics.effects.empty(),"Vacuum exploded before five seconds.");
        float radius=shooter::effectRadius(physics.effects[0]);require(radius>=previous && radius<=18.001f,"Vacuum radius did not expand monotonically.");previous=radius;
        if(i==150){require(fabsf(radius-13.5f)<.1f,"Vacuum did not reach 1.5x radius halfway through.");require(fabsf(physics.effects[0].position.y-initial.position.y-initial.rise*.5f)<.03f,"Vacuum did not rise halfway during its pull.");}}
    require(previous>17.7f && physics.particles[0].position.x<startX-.1f,"Expanded vacuum did not pull actual water beyond the original radius.");
    unsigned tail=0;while(!physics.implosionBlasts && tail++<12)physics.step(false);
    require(physics.implosionBlasts==1 && tail>=5 && tail<=9,"Vacuum did not complete its five-second pull and final explosion.");
    auto blast=std::find_if(physics.effects.begin(),physics.effects.end(),[](const shooter::Effect& e){return e.kind==shooter::EffectKind::Explosion;});require(blast!=physics.effects.end() && fabsf(blast->position.y-initial.position.y-initial.rise)<.03f,"Final explosion did not occur at the raised vacuum position.");
    for(int i=0;i<60;++i)physics.step(false);require(physics.implosionBlasts==1,"Vacuum generated repeated final explosions.");
    settings=saved;selectExecutionLevel(saved.level);physics.reset(saved.capacity,saved.scene);renderState.capture(true);
    if(logFile){fprintf(logFile,"Revision checks passed: scaled Earth free fall and jump airtime, ammo-1 physical balls, full grenade fuse, five-second expanding 9-to-18 vacuum, real SPH pull outside the old radius, and single delayed detonation.\n");fflush(logFile);}
}
