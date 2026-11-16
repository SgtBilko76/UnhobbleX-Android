// Cosmetic Mode 3 work budgets. Movement/integration cadence is never changed.
#pragma once
#include <math.h>
typedef struct MafiaCollisionRate { float age,hold; unsigned skipped_last; } MafiaCollisionRate;
static void mafia_collision_reset(MafiaCollisionRate* p) { p->age=p->hold=0; p->skipped_last=0; }
static int mafia_collision_skip(MafiaCollisionRate* p,float dt,int stable,int disturbed) {
    if(!(dt>0 && dt<=.05f)){mafia_collision_reset(p);return 0;}
    p->age+=dt;if(p->age>2)p->age=2;
    if(disturbed)p->hold=.5f;
    else {p->hold-=dt;if(p->hold<0)p->hold=0;}
    // At most every other collision, and never reduce an already slow step.
    if(p->age<1.f || p->hold>0 || !stable || dt>1.f/60.f+.000001f){p->skipped_last=0;return 0;}
    if(p->skipped_last){p->skipped_last=0;return 0;}
    p->skipped_last=1;return 1;
}
typedef struct MafiaClothMotion { float age,quiet; } MafiaClothMotion;
static void mafia_motion_reset(MafiaClothMotion* p) { p->age=p->quiet=0; }
static int mafia_motion_observe(MafiaClothMotion* p,float dt,float displacement2,int valid) {
    if(!valid || !(dt>0 && dt<=.05f) || !(displacement2>=0)) {mafia_motion_reset(p);return 0;}
    p->age+=dt;if(p->age>2)p->age=2;
    // Every sampled point must remain below 5 cm/s for one simulation second.
    // Hysteresis avoids toggling quality due to a few millimetres of extra
    // flexibility after reducing iterations. Clear motion still restores now.
    float speed2=p->quiet>=1.f?.0625f:.0025f;
    if(displacement2<=speed2*dt*dt)p->quiet+=dt;else p->quiet=0;
    if(p->quiet>2)p->quiet=2;
    return p->age>=1.f && p->quiet>=1.f;
}
static unsigned mafia_quiet_iterations(unsigned current,int quiet) {
    if(!quiet || current<=4)return current;
    unsigned n=(current+1)/2;return n<4?4:n;
}
