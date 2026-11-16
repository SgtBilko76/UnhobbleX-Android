// Cosmetic cloth iteration budget; no PhysX or Windows dependency.
#pragma once
#include <math.h>
typedef struct MafiaClothPolicy { float fraction,frame_ms,bad,good; unsigned samples; } MafiaClothPolicy;
static void mafia_policy_reset(MafiaClothPolicy* p) { p->fraction=.7f; p->frame_ms=p->bad=p->good=0; p->samples=0; }
static void mafia_policy_discard(MafiaClothPolicy* p) { p->frame_ms=p->bad=p->good=0; p->samples=0; }
// target_ms: the frame time the budget aims for (16.67 = 60 FPS); it lowers effort above target_ms * 1.017 and raises it below target_ms * 1.008.
static void mafia_policy_observe_target(MafiaClothPolicy* p,float ms,float target_ms) {
    if(!(target_ms>=4 && target_ms<=34)) target_ms=1000.f/60;
    const float slow=target_ms*1.017f,fast=target_ms*1.008f;
    if(!(ms>=1 && ms<=250)) return;
    float dt=ms*.001f; if(dt>.1f) dt=.1f;
    float a=1-expf(-dt/.4f);
    p->frame_ms=p->frame_ms>0?p->frame_ms+(ms-p->frame_ms)*a:ms; ++p->samples;
    if(p->frame_ms>slow) {
        p->good=0; p->bad+=dt;
        if(p->samples>=10 && p->bad>.5f) { p->fraction-=dt*.15f; if(p->fraction<.4f)p->fraction=.4f; }
    } else if(p->frame_ms<fast) {
        p->bad=0; p->good+=dt;
        if(p->good>2) { p->fraction+=dt*.02f; if(p->fraction>.85f)p->fraction=.85f; }
    } else p->bad=p->good=0;
}
static void mafia_policy_observe(MafiaClothPolicy* p,float ms) { mafia_policy_observe_target(p,ms,1000.f/60); }
static unsigned mafia_policy_iterations(unsigned authored,float fraction) {
    if(authored<=4) return authored;
    if(!(fraction>=.4f && fraction<=1)) fraction=.7f;                 // adaptive: .4 .. .85; a fixed budget may ask for up to 1 (= authored)
    unsigned n=(unsigned)ceilf(authored*fraction);
    if(n<4)n=4; return n<authored?n:authored;
}
