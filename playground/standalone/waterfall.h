// The waterfall valley south of the Hurricane island. One table of solids feeds
// collision, walking, rays and rendering, so what is drawn is what water hits.
// The river falls into a shallow pool, leaves through a stream and is removed at
// the cave, so the flow can run forever inside the shared particle budget.
namespace waterfall {
constexpr int Station=18; // Box::demo tag for the valley's solids
constexpr float x0=24,x1=72,z0=80,z1=142;
constexpr float bridgeX=42,bridgeHalf=2.5f,islandRail=73.1f;
constexpr float riverX=48,riverHalf=1.6f,cliffZ=112,bankY=9,plankZ=116;
constexpr float poolY=-.35f,lipY=-.2f;
constexpr float rampAngle=-.31118f,riverAngle=-.04996f; // atan(9/28), atan(1.5/30)
enum class Look {Grass,Rock,Wet,Pool,Stone,Wood};
struct Solid {float x0,x1,y0,y1,z0,z1;Look look;};
inline PhVec3 middle(const Solid& s){return {(s.x0+s.x1)*.5f,(s.y0+s.y1)*.5f,(s.z0+s.z1)*.5f};}
inline PhVec3 half(const Solid& s){return {(s.x1-s.x0)*.5f,(s.y1-s.y0)*.5f,(s.z1-s.z0)*.5f};}
inline const std::vector<Solid>& solids(){
    using L=Look;
    static const std::vector<Solid> list={
        // Valley floor, leaving holes for the pool and its stream.
        {24,72,-.8f,0,80,104,L::Grass},{24,44,-.8f,0,104,112,L::Grass},{52,68,-.8f,0,109,112,L::Grass},{52,72,-.8f,0,104,107,L::Grass},
        {44,52,-1.2f,poolY,104,112,L::Pool},{52,68,-1.2f,lipY,107,109,L::Wet},
        // Cliff, river trench and the rock behind the spring.
        {24,46.4f,-.8f,bankY,112,z1,L::Grass},{49.6f,72,-.8f,bankY,112,z1,L::Grass},{46.4f,49.6f,-.8f,6.6f,112,z1,L::Wet},{24,72,-.8f,13,z1,z1+5,L::Grass},
        // Terraces.
        {32,44,0,3,105,112,L::Grass},{56,68,0,3,98,106,L::Grass},{62,72,0,2,88,98,L::Grass},{68,72,-.8f,3,106,112,L::Rock},
        {56,72,bankY,11.5f,124,z1,L::Grass},{24,38,bankY,11,126,z1,L::Grass},{36,60,13,15.5f,z1+1,z1+5,L::Grass},
        // Under the ramp, always below its surface.
        {26,30,0,.9f,87,95,L::Rock},{26,30,0,3.2f,95,102,L::Rock},{26,30,0,5.4f,102,108,L::Rock},{26,30,0,7.2f,108,112,L::Rock},
        // Low walls around the valley, with the entrance left open.
        {23.8f,24,0,1.5f,80,z1,L::Stone},{72,72.2f,0,1.5f,80,z1,L::Stone},{24,bridgeX-bridgeHalf,0,1.5f,79.9f,80.1f,L::Stone},{bridgeX+bridgeHalf,72,0,1.5f,79.9f,80.1f,L::Stone},
        {23.8f,24,bankY,bankY+1.5f,112,z1,L::Stone},{72,72.2f,bankY,bankY+1.5f,112,z1,L::Stone},
        // Plank bridge across the river.
        {45.9f,50.1f,8.78f,9,plankZ-1.8f,plankZ+1.8f,L::Wood},{45.9f,50.1f,9,10,plankZ-1.9f,plankZ-1.8f,L::Wood},{45.9f,50.1f,9,10,plankZ+1.8f,plankZ+1.9f,L::Wood},
        {46.6f,46.84f,6.9f,8.8f,plankZ-1.7f,plankZ-1.46f,L::Wood},{49.16f,49.4f,6.9f,8.8f,plankZ-1.7f,plankZ-1.46f,L::Wood},{46.6f,46.84f,6.9f,8.8f,plankZ+1.46f,plankZ+1.7f,L::Wood},{49.16f,49.4f,6.9f,8.8f,plankZ+1.46f,plankZ+1.7f,L::Wood},
    };
    return list;
}
// The two tilted plates: the walking ramp and the river bed. Both rise to the south.
struct Plate {PhVec3 surface,half;float angle;Look look;};
inline const Plate* plates(){static const Plate list[2]={{{28,4.5f,98},{2,.2f,14.7171f},rampAngle,Look::Grass},{{riverX,7.7f,127},{riverHalf,.2f,15.0187f},riverAngle,Look::Wet}};return list;}
inline bool isPlate(PhVec3 half){return half.z>9 && fabsf(half.y-.2f)<.001f;}
inline PhVec3 plateCenter(const Plate& p){return p.surface-PhVec3(0,cosf(p.angle),sinf(p.angle))*p.half.y;}
// Boulders and trees. Boulders are drawn rough over a smaller solid box.
struct Boulder {float x,y,z,radius;};
inline const std::vector<Boulder>& boulders(){
    static const std::vector<Boulder> list={{45.6f,poolY,105.4f,.95f},{50.6f,poolY,110.4f,.85f},{51,poolY,105,.6f},{47.3f,7.5f,123.5f,.36f},{49,7.85f,130,.3f},{47.4f,8.2f,136.5f,.34f},{46.9f,6.95f,112.7f,.4f},
        {49.1f,6.95f,112.8f,.42f},{43,0,102.5f,1.1f},{53.5f,0,102.7f,1.25f},{55,0,100.5f,.7f},{34,3,108,1.3f},{60,3,102,1.2f},{44,bankY,113.5f,1.1f},{52,bankY,113.5f,1.25f},{40,bankY,127,1.4f},{66,0,110.6f,.8f},{58,0,110.5f,.7f}};
    return list;
}
struct Tree {float x,y,z,height;bool round;};
inline const std::vector<Tree>& trees(){
    static const std::vector<Tree> list={{36,0,90,7,false},{33,0,84,5.5f,true},{52,0,86,6.5f,false},{58,0,92,5,true},{66,0,84,7.5f,false},{68,2,93,5,false},{37,3,110,5,true},{41.5f,3,107,5.5f,false},
        {63,3,101,6,false},{59,3,104,4.5f,true},{34,bankY,116,7,false},{39,bankY,120,6,true},{42,bankY,116,5.5f,false},{55,bankY,115,7,false},{60,bankY,121,5.5f,true},{66,bankY,114,6.5f,false},{53,bankY,126,6,false},{29,bankY,114,5,true},{43,bankY,136,6.5f,false},{54,bankY,133,6,true},{52,bankY,139,7,false}};
    return list;
}
// Water spring at the head of the river, flowing north towards the cliff.
inline PhVec3 spring(){return {riverX,8.55f,140};}
constexpr float springSpeed=3.f,riverSpeed=8.5f,streamSpeed=10.f,poolDrift=4.f;
// The stream's end: water reaching the cave leaves the world here.
inline bool draining(PhVec3 p){return p.x>66.5f && p.x<68.5f && p.z>106.5f && p.z<109.5f && p.y<1.5f;}
inline bool inPool(PhVec3 p){return p.x>43.9f && p.x<52.1f && p.z>103.9f && p.z<112.1f && p.y<1.5f;}
inline bool inRiver(PhVec3 p){return fabsf(p.x-riverX)<1.7f && p.z>cliffZ && p.y>6.5f;}
inline bool inStream(PhVec3 p){return p.x>52 && p.x<68 && p.z>106.9f && p.z<109.1f && p.y<1.2f;}
// The bridge from the island's south side; its long rail is opened where it leaves.
inline bool opensRail(const EditedBox& b){return fabsf(b.center.z-islandRail)<.05f && b.half.x>20;}
inline int splitRail(const EditedBox& b,EditedBox out[2]){
    float a=b.center.x-b.half.x,c=b.center.x+b.half.x,g0=bridgeX-bridgeHalf,g1=bridgeX+bridgeHalf;
    out[0]={{(a+g0)*.5f,b.center.y,b.center.z},{(g0-a)*.5f,b.half.y,b.half.z}};
    out[1]={{(g1+c)*.5f,b.center.y,b.center.z},{(c-g1)*.5f,b.half.y,b.half.z}};
    return 2;
}
}
