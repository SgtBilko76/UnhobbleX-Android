// Included in the ME namespace after the checked engine-call helpers.
#include "me_punch_policy.h"
MePunchPattern punchPattern;
bool punchPrepared=false;
void punchPrepare() {
    if(punchPrepared) return;
    punchPrepared=true;
    logf_("par/me: original fist glass; repeating ten normal punches then one five-burst 120-degree front sweep");
}
Obj emitOne(Obj pool,Obj effect,Vec pos,Rot rot) {
    if(!live(effect) || !live(spawnFunction)) return 0;
    __declspec(align(16)) unsigned char parms[512]={};
    *(Obj*)(parms+templateParam)=effect; *(Vec*)(parms+locationParam)=pos; *(Rot*)(parms+rotationParam)=rot;
    original(pool,spawnFunction,parms,0);
    Obj component=*(Obj*)(parms+returnParam);
    if(live(component) && isA(component,"ParticleSystemComponent")) {
        ++spawned; return component;
    }
    ++errors; return 0;
}
void emit(Obj pool,Obj effect,int count,Vec pos,Rot rot,unsigned& components) {
    for(int i=0;i<count;++i) {
        Vec at=pos; at.x+=float((i%3)-1)*35; at.y+=float((i/3)-1)*35;
        if(emitOne(pool,effect,at,rot)) ++components;
    }
}
void punchGlass(Obj pool,Vec pos,Rot view) {
    punchPrepare();
    int repeats=punchPattern.repetitions(),total=copies*repeats;
    double yaw=(view.yaw&65535)*(6.283185307179586/65536.0);
    Vec right={(float)-sin(yaw),(float)cos(yaw),0};
    Vec groupPos=pos; Rot groupRot=view;
    for(int i=0;i<total;++i) {
        // Every eleventh punch fans five unscaled original bursts across the front:
        // left, middle-left, straight, middle-right, right.
        if(repeats==5 && i%copies==0) {
            groupPos=pos; groupRot=view;
            int group=i/copies;
            float side=MePunchPattern::sweepSide(group);
            groupPos.x+=right.x*side; groupPos.y+=right.y*side;
            groupRot.yaw+=int(MePunchPattern::sweepYawDegrees(group)*(65536.0/360.0));
        }
        int shard=i%copies;
        Vec at=groupPos; at.x+=float((shard%3)-1)*35; at.y+=float((shard/3)-1)*35;
        Obj component=emitOne(pool,meGlassForBurst(),at,groupRot);
        if(!component) continue;
        ++glassComponents;
    }
    logf_("par/me: scheduled punch glass=%d baseline=%d repeats=%d big-fan=%d normal-count=%u original-template=%s",total,copies,repeats,repeats==5,punchPattern.normalCount,path(meGlassForBurst()).c_str());
}
void burst(Obj pool,Vec pos,Rot rot,const char* action,bool punch) {
    if(punch) {
        punchGlass(pool,pos,rot);
        emit(pool,concrete,copies>1?copies/2:1,pos,rot,concreteComponents);
        emit(pool,sparks,2,pos,rot,sparkComponents);
    } else emit(pool,meGlassForBurst(),copies,pos,rot,glassComponents);
    logf_("par/me: %s burst; jumps=%u doors=%u emitter-components=%u errors=%u punches=%u glass-components=%u concrete-components=%u spark-components=%u position %.1f %.1f %.1f",action,jumps,doors,spawned,errors,punches,glassComponents,concreteComponents,sparkComponents,pos.x,pos.y,pos.z);
}
