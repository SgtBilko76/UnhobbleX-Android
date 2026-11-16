// FPS-driven quality policy, aware of the goo's own cost. Native collision/movement frequency is unchanged.
#pragma once
#include <algorithm>
#include <cmath>
namespace bl2_adaptive {
static const float minimum_lifetime=2.f; // adaptive pressure may only retire older goo
// The measured game-thread sync is not the goo's whole cost (native NPI stepping, drawing). In the Fridge replay the
// full pool added ~5.6 ms to the median frame while its sync measured ~3.5 ms.
static const float unmeasured_scale=1.6f;
class Controller {
    float bad=0,good=0; unsigned samples=0;
public:
    float quality=1,frame_ms=0,liquid_ms=-1; // liquid_ms: the goo's own measured cost per frame, -1 while unknown
    float target_ms=1000.f/60;               // the frame time aimed for (ParCtl.budget_fps); slow above target_ms * 1.017, fast below * 1.008
    void reset() { quality=1; frame_ms=bad=good=0; samples=0; liquid_ms=-1; }
    void discard_timing() { frame_ms=bad=good=0; samples=0; liquid_ms=-1; }
    // A frame that would stay over budget without any goo, where the goo is only a modest part of it: shedding
    // cannot reach 60 FPS and would only delete the effect, so quality holds instead.
    bool game_bound() const {
        if(liquid_ms<0) return false;
        const float own=liquid_ms*unmeasured_scale;
        return frame_ms-own>target_ms*1.017f && own<.25f*frame_ms;
    }
    void observe(float ms,float liquid=-1) {
        // Ignore pauses/loading/out-of-focus gaps rather than deleting a scene
        // because its window stopped presenting normally.
        if(!std::isfinite(ms)||ms<1||ms>250) return;
        float dt=std::min(.1f,ms*.001f),a=1-std::exp(-dt/.4f);
        frame_ms=frame_ms>0?frame_ms+(ms-frame_ms)*a:ms; ++samples;
        if(std::isfinite(liquid) && liquid>=0) liquid_ms=liquid_ms>=0?liquid_ms+(liquid-liquid_ms)*a:liquid;
        if(frame_ms>target_ms*1.017f && game_bound()) { bad=good=0; return; }
        if(frame_ms>target_ms*1.017f) {
            good=0; bad+=dt;
            if(samples>=10 && bad>.4f) {
                float severity=std::min(2.f,std::max(.5f,frame_ms/(target_ms*.96f)));
                // Shed optional richer detail quickly before reducing the
                // ordinary Mode 3 budget or deleting additional particles.
                float rate=quality>1?.8f:.25f;
                quality=std::max(0.f,quality-dt*rate*severity);
            }
        } else if(frame_ms<target_ms*1.008f) {
            bad=0; good+=dt;
            if(good>2) quality=std::min(2.f,quality+dt*(quality<1?.025f:.04f));
        } else { bad=good=0; }
    }
    unsigned limit(unsigned capacity) const {
        const unsigned floor=std::min(1024u,capacity);
        float fraction=std::min(1.f,quality/.7f); // cut interactions before population
        return floor+unsigned((capacity-floor)*fraction);
    }
};
inline unsigned headroom(unsigned limit) { return std::min(512u,std::max(1u,limit/8)); }
}
