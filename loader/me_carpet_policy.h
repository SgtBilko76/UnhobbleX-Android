#ifndef ME_CARPET_POLICY_H
#define ME_CARPET_POLICY_H
// SDK-free hold-to-mount and cancel timing, including Windows tick wrap.
struct MeCarpetPolicy {
    unsigned holdAt, mountedAt;
    bool holding, consumed, cancelDown;
    MeCarpetPolicy():holdAt(0),mountedAt(0),holding(false),consumed(false),cancelDown(false){}
    void reset(bool requireRelease=false) {holding=false; consumed=requireRelease;}
    void mounted(unsigned now,bool cancelHeld=false) {reset(true); mountedAt=now; cancelDown=cancelHeld;}
    bool canDismount(unsigned now) const {return unsigned(now-mountedAt)>=2000;}
    bool observeHold(bool enabled,bool held,unsigned now) {
        if(!enabled) {reset(true); return false;}
        if(!held) {reset(); return false;}
        if(consumed) return false;
        if(!holding) {holding=true; holdAt=now;}
        if(unsigned(now-holdAt)<1000) return false;
        reset(true); return true;
    }
    bool observeCancel(bool held,unsigned now) {
        bool pressed=held && !cancelDown; cancelDown=held;
        return pressed && canDismount(now);
    }
};
#endif
