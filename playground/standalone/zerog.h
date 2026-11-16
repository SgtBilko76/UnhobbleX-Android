// Zero-G fluid arena: a sealed chamber east of the start area, reached by a
// walk bridge from the arena's open east edge. Shared by simulation, player
// movement, aiming and rendering so every system agrees on the same volume.
// Units are the imported world's (a 3-unit eye height is about 1.7 m).
namespace zerog {
// Box::demo tag for the chamber's solids and props (the switch stations use 0/1).
constexpr unsigned Station=2;
// Outer shell, world space. Floor top is y=0, matching the original arena.
constexpr float x0=22,x1=50,z0=-9,z1=19,top=15,wall=.5f;
constexpr float bridgeStart=10.4f,bridgeZ0=3,bridgeZ1=7,doorTop=4.8f;
// Floaty player gravity inside the chamber: roughly a fifth of the world's.
constexpr float gravity=3.2f,jumpSpeed=4.6f;
// Chamber interior; bodies and water inside it are weightless.
inline bool inside(PhVec3 p,float margin=0){
    return p.x>x0+wall+margin && p.x<x1-wall-margin && p.z>z0+wall+margin && p.z<z1-wall-margin && p.y>-.2f && p.y<top-wall;
}
inline bool overhead(PhVec3 p){return p.x>x0 && p.x<x1 && p.z>z0 && p.z<z1;}
inline PhVec3 center(){return {(x0+x1)*.5f,(top-wall)*.5f,(z0+z1)*.5f};}
}
