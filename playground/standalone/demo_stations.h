// Positions and state shared by CPU simulation and immutable render snapshots.
namespace demos {
constexpr unsigned Tank=0,Rabbit=1,Waterfall=2,Count=3;
struct State {bool running=false;unsigned emitted=0,toggles=0;};
inline PhVec3 center(unsigned station){return station==Tank?PhVec3(-38,.4f,21):station==Rabbit?PhVec3(-38,0,1):PhVec3(33,0,100);}
inline PhVec3 control(unsigned station){PhVec3 p=center(station);return {p.x+8.0f,2.0f,p.z};}
// The switch (if any) a player standing at eye can press E on: close, and on the sign's side.
inline int nearest(PhVec3 eye,float range=5.5f){
    int best=-1;float closest=range*range;
    for(unsigned s=0;s<Count;++s){PhVec3 c=control(s),d=eye-c;if(eye.x<c.x-1.f)continue;float m=d.magnitudeSquared();if(m<closest){closest=m;best=int(s);}}
    return best;
}
inline const char* name(unsigned station){return station==Tank?"01 / GLASS TANK":station==Rabbit?"02 / RABBIT FALLS":"03 / WATERFALL";}
}
