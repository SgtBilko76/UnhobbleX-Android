#ifndef ME_ACTION_POLICY_H
#define ME_ACTION_POLICY_H
// SDK-free action policy: observe even while disabled, so enabling cannot replay
// an old takeoff. Unsigned elapsed time also handles the Windows tick wrap.
struct MeActionPolicy {
    int physics;
    unsigned lastBurst;
    bool emitted;
    MeActionPolicy():physics(-1),lastBurst(0),emitted(false){}
    static bool modeEnabled(int hookEnabled,unsigned effectsMode,unsigned proMax) {
        return hookEnabled && effectsMode==1 && proMax==1;
    }
    bool observe(bool enabled,int current,float verticalVelocity,bool doorStarted,unsigned now,bool punchStarted=false) {
        bool jump=physics==1 && current==2 && verticalVelocity>80;
        physics=current;
        if(!enabled || (!jump && !doorStarted && !punchStarted)) return false;
        if(emitted && unsigned(now-lastBurst)<350u) return false;
        emitted=true; lastBurst=now; return true;
    }
};
#endif
