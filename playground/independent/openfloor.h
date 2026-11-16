// The open-floor area: the Rabbit scene's flat floor, rabbit and target range as a
// platform east of the Hurricane island, reached over a bridge through its east rail.
namespace openfloor {
constexpr int Station=17;
constexpr float half=24,bridgeZ=51,bridgeHalf=2.5f,bridgeX0=58,eastRail=57.95f;
inline NxVec3 center(){return {92,-.4f,51};}      // platform centre; the top surface is y=0
inline NxVec3 rabbitBase(){return {92,-.05f,51};} // the rabbit's feet, as in the Rabbit scene (origin)
inline float west(){return center().x-half;}
// The island's east rail runs its whole length; it is opened where the bridge leaves.
inline bool opensRail(const EditedBox& b){return fabsf(b.center.x-eastRail)<.05f && b.half.z>20 && b.center.z-b.half.z<bridgeZ-bridgeHalf && b.center.z+b.half.z>bridgeZ+bridgeHalf;}
// A rail along z between two ends, with the bridge opening cut out of it.
inline int splitRail(const EditedBox& b,EditedBox out[2]){
    float z0=b.center.z-b.half.z,z1=b.center.z+b.half.z,g0=bridgeZ-bridgeHalf,g1=bridgeZ+bridgeHalf;
    out[0]={{b.center.x,b.center.y,(z0+g0)*.5f},{b.half.x,b.half.y,(g0-z0)*.5f}};
    out[1]={{b.center.x,b.center.y,(g1+z1)*.5f},{b.half.x,b.half.y,(z1-g1)*.5f}};
    return 2;
}
// Where the targets stand, relative to the rabbit (the Rabbit scene's range).
inline const NxVec3* targetHomes(){static const NxVec3 homes[6]={{-5,1.45f,2},{5,1.45f,2},{-5,1.45f,-5},{5,1.45f,-5},{0,1.45f,-8},{-8,1.45f,-1}};return homes;}
}
