namespace shooter {
enum class BodyKind {Block,Debris,Grenade,Target,Cover,Ball,DemoBase,DemoGlass,DemoControl,DemoFrame,DemoRabbit,GlassShard,ZeroShell,ZeroCeiling,ZeroProp,HouseGround,Ice,GlassRabbit,GlassRabbitShard,OpenFloor,Valley,Workshop,ShelfPart,Crate,CrateChunk};
enum class EffectKind {Tracer,Explosion,Implosion,Snow,Gravity};
// bomb: which gravity bomb made a Gravity effect (see the Bomb list below).
struct Effect {EffectKind kind;PhVec3 position,from;float age=0,duration=.25f,radius=1,rise=0;unsigned bomb=0;};
// Five gravity bombs. Implosion is the original grenade (pull in, then blast); the others
// change what gravity does inside a sphere for a few seconds.
enum Bomb : unsigned {BombImplosion,BombRepulsor,BombZeroG,BombLift,BombCrush,BombCount};
inline const char* bombName(unsigned bomb){return bomb==BombRepulsor?"REPULSOR":bomb==BombZeroG?"ZERO-G":bomb==BombLift?"LIFT":bomb==BombCrush?"CRUSH":"IMPLOSION";}
inline const char* bombInfo(unsigned bomb){return bomb==BombRepulsor?"PUSHES THINGS AWAY":bomb==BombZeroG?"EVERYTHING FLOATS":bomb==BombLift?"REVERSES GRAVITY":bomb==BombCrush?"SLAMS THINGS DOWN":"PULL IN, THEN BLAST";}
// Glow colour of each bomb: purple implosion, orange repulsor, cyan zero-g, green lift, magenta crush.
inline void bombColor(unsigned bomb,float& r,float& g,float& b){
    if(bomb==BombRepulsor){r=1.f;g=.52f;b=.12f;}else if(bomb==BombZeroG){r=.30f;g=.88f;b=1.f;}else if(bomb==BombLift){r=.45f;g=1.f;b=.38f;}
    else if(bomb==BombCrush){r=1.f;g=.30f;b=.62f;}else{r=.67f;g=.34f;b=1.f;}
}
inline float bombDuration(unsigned bomb){return bomb==BombRepulsor?3.f:bomb==BombZeroG?8.f:bomb==BombLift||bomb==BombCrush?4.f:5.f;}
inline float bombRadius(unsigned bomb){return bomb==BombRepulsor?10.f:bomb==BombLift?8.f:9.f;}
constexpr float iceDuration=15.f;
constexpr float vacuumDuration=5.f,vacuumRadius=9.f;
inline float effectRadius(const Effect& e){return e.kind==EffectKind::Implosion?e.radius*(1+std::clamp(e.age/e.duration,0.f,1.f)):e.radius;}
inline float vacuumStrength(const Effect& e){return e.age<=2.f?1.f:1.f+.5f*sinf((e.age-2.f)*6.2831853f);}
struct Respawn {PhVec3 home;float seconds;};
struct Stats {unsigned shots=0,hits=0,destroyed=0,score=0,lastShot=0;float shotStrength=1;unsigned lastGrenade=0,blowBursts=0;float blowStrength=1;};
inline bool boxRay(PhVec3 origin,PhVec3 direction,const PhMat34& pose,PhVec3 half,float& distance){
    PhVec3 p=pose%origin,d;pose.M.multiplyByTranspose(direction,d);float lo=.02f,hi=distance;
    for(unsigned axis=0;axis<3;++axis){float x=p[axis],v=d[axis],h=half[axis];
        if(fabsf(v)<1e-7f){if(x<-h || x>h)return false;continue;}
        float a=(-h-x)/v,b=(h-x)/v;if(a>b)std::swap(a,b);lo=std::max(lo,a);hi=std::min(hi,b);if(lo>hi)return false;}
    distance=lo;return true;
}
inline PhVec3 pull(PhVec3 point,PhVec3 center,float radius,float strength){
    PhVec3 delta=center-point;float distance=delta.magnitude();if(distance>=radius || distance<.03f)return PhVec3(0,0,0);
    return delta*(strength*(1-distance/radius)/std::max(.65f,distance));
}
inline float random(uint32_t& state){state=state*1664525u+1013904223u;return float(state>>8)/16777216.f;}
}
