#pragma once

// Render-side animation clock. It never affects physics timing or the benchmark.
struct WeaponAnimation {
    enum { InspectOne=0,InspectTwo=1,InspectThree=2 };
    double clock=0,lastFired=-1e9;
    float inspectTime=-1,recoilTime=-1,recoilAmount=1,sustainedAmount=0;
    int inspect=-1;
    int nextInspect=0;bool firstInspect=true;
    float inspectBlend=1;
    enum { AltOff=0,AltEnter=1,AltLoop=2,AltExit=3 };
    int alternate=AltOff;float alternateFrame=1,alternateBlend=1;
    std::vector<std::array<float,16>> alternateFrom;
    float recoilDuration=14.f/30.f;
    std::vector<std::array<float,16>> inspectFrom;
    uint32_t randomState=0x39c56a27u;
    void reset(){clock=0;lastFired=-1e9;inspectTime=recoilTime=-1;recoilAmount=1;sustainedAmount=0;inspect=-1;nextInspect=0;firstInspect=true;inspectBlend=1;inspectFrom.clear();alternate=AltOff;alternateFrame=1;alternateBlend=1;alternateFrom.clear();}
    static bool continuous(watergun::Ammo ammo){return ammo==watergun::Ammo::Water || ammo==watergun::Ammo::Ice || ammo==watergun::Ammo::Vacuum;}
    void fire(watergun::Ammo ammo=watergun::Ammo::Ball,float strength=1.f,bool grenade=false){
        lastFired=clock;
        if(!grenade && continuous(ammo))return;
        recoilTime=0;recoilDuration=grenade?14.f/30.f:ammo==watergun::Ammo::Explosive?.22f:.20f;
        recoilAmount=grenade?1.f:std::clamp(strength*(ammo==watergun::Ammo::Explosive?.9f:.55f),.1f,1.f);
    }
    void fireVacuum(float strength){lastFired=clock;if(recoilTime>=0 && recoilTime<.14f)return;
        recoilTime=0;recoilDuration=.22f;recoilAmount=std::clamp(.85f*strength,.3f,1.f);}
    void beginInspect(){
        randomState=randomState*1664525u+1013904223u;
        inspect=nextInspect;
        if(!firstInspect && ((randomState>>16)&3u)==0)inspect=(inspect+1+int((randomState>>18)&1u))%3;
        firstInspect=false;nextInspect=(inspect+1)%3;
        inspectTime=0;
    }
    void advance(float seconds,bool held,bool running,watergun::Ammo ammo=watergun::Ammo::Ball,float strength=1.f,bool blowing=false){
        if(!running)return;seconds=std::max(0.f,seconds);clock+=seconds;
        if(inspectBlend<1){inspectBlend=std::min(1.f,inspectBlend+seconds/.35f);if(inspectBlend>=1)inspectFrom.clear();}
        if(inspectTime>=0){inspectTime+=seconds;if(inspectTime>=199.f/30.f){inspectTime=-1;inspect=-1;}}
        if(alternateBlend<1){alternateBlend=std::min(1.f,alternateBlend+seconds/.18f);if(alternateBlend>=1)alternateFrom.clear();}
        if(alternate!=AltOff){alternateFrame+=seconds*30.f;
            if(alternate==AltEnter && alternateFrame>=15)alternate=AltLoop;
            if(alternate==AltLoop && alternateFrame>=105)alternateFrame=15+fmodf(alternateFrame-15,90.f);
            if(alternate==AltExit && alternateFrame>=143){alternate=AltOff;alternateFrame=1;alternateFrom.clear();alternateBlend=1;}}
        if(recoilTime>=0){recoilTime+=seconds;if(recoilTime>=recoilDuration)recoilTime=-1;}
        float response=ammo==watergun::Ammo::Water?.13f:ammo==watergun::Ammo::Ice?.19f:blowing?.17f:.10f;
        float target=held && continuous(ammo)?std::min(.5f,response*std::clamp(strength,.5f,2.f)):0.f;
        sustainedAmount+=(target-sustainedAmount)*(1.f-expf(-seconds*9.f));
        if(sustainedAmount<.0001f && target==0)sustainedAmount=0;
        if(held)lastFired=clock;
    }
};
