// Explosive debris: small round rocks with no rigid body. Each one flies on a
// ray against the world, stops for good when it lands, and never touches another
// rock, so a resting rock costs a re-check twice a second and nothing else.
struct DebrisRock {
    PhVec3 position{0,0,0},velocity{0,0,0};
    float radius=0,life=0,angle=0,spin=0;
    unsigned short shape=0,bounces=0;bool resting=false;
    unsigned stamp=0; // the step this rock last changed; rendering rewrites only those
};
