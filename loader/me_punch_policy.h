#ifndef ME_PUNCH_POLICY_H
#define ME_PUNCH_POLICY_H
// Exactly ten ordinary punch emissions, then one five-burst sweep.
struct MePunchPattern {
    unsigned normalCount;
    MePunchPattern():normalCount(0){}
    void reset() {normalCount=0;}
    int repetitions() {
        if(normalCount<10) {++normalCount; return 1;}
        normalCount=0; return 5;
    }
    static int sweepYawDegrees(int group) {
        const int angles[]={-60,-25,0,25,60};
        return angles[group];
    }
    static float sweepSide(int group) {
        const float offsets[]={-65,-25,0,25,65};
        return offsets[group];
    }
};
#endif
