// Included inside the ME bridge namespace: shares its verified reflection and
// game-thread dispatcher. No-clip belongs only to the flying player pawn.
#include "me_carpet_policy.h"
struct CarpetParam { const char* name; const char* type; int offset; };
Obj carpetController, carpetPawn, carpetWorld;
void flightFogStart(Obj pawn,Obj world);
void flightFogTick(Obj pawn,Obj world,DWORD now);
void flightFogEnd();
Obj carpetLocation, carpetRotation, carpetPhysics, carpetSetMove;
Obj carpetLoad, carpetCollision, carpetJumpFunction, carpetObservedInput;
int carpetInputOffset=-1, carpetForwardOffset=-1, carpetStrafeOffset=-1;
int carpetHealthOffset=-1, carpetAllowOffset=-1, carpetAccelerationOffset=-1;
unsigned carpetAllowMask, carpetSavedAllow;
bool carpetReady=false, carpetFlying=false, carpetJumpPending=false, carpetUnavailable=false;
bool carpetMountPending=false;
bool carpetNoclipOwned=false;
int carpetCollisionOffsets[4];
unsigned carpetCollisionMasks[4], carpetSavedCollision[4];
bool carpetTestConsumed=false;
bool carpetThisTest=false;
bool carpetTestCamera;
float carpetTestTime;
unsigned carpetFlights, carpetDismounts;
DWORD carpetLastLog;
MeCarpetPolicy carpetGesture;

Obj carpetFunction(const char* cls,const char* fn,const CarpetParam* expected,int count) {
    Obj f=field(findClass(cls),fn,"Function"); if(!f) return 0;
    Array a=objects(); int matched=0;
    for(int i=0;i<a.count;++i) {
        Obj p=a.data[i]; if(!p || read<Obj>(p,0x28)!=f || !strstr(kind(p),"Property") || !(read<unsigned>(p,0x4C)&0x80)) continue;
        bool ok=false;
        for(int j=0;j<count;++j) if(!strcmp(name(p),expected[j].name) && !strcmp(kind(p),expected[j].type) && read<int>(p,propOffset)==expected[j].offset) {ok=true; ++matched; break;}
        if(!ok) return 0;
    }
    if(matched!=count || read<unsigned char>(f,0xA1)!=count) return 0;
    if(read<unsigned>(f,0x90)&0x400) {
        Obj code=read<Obj>(f,0xAC);
        IMAGE_NT_HEADERS32* pe=(IMAGE_NT_HEADERS32*)(image+((IMAGE_DOS_HEADER*)image)->e_lfanew);
        if(code<image || code>=image+pe->OptionalHeader.SizeOfImage) return 0;
    }
    return f;
}
bool carpetPrepare() {
    const CarpetParam loc[]={{"NewLocation","StructProperty",0},{"ReturnValue","BoolProperty",12}};
    const CarpetParam rot[]={{"NewRotation","StructProperty",0},{"ReturnValue","BoolProperty",12}};
    const CarpetParam phys[]={{"newPhysics","ByteProperty",0}};
    const CarpetParam sm[]={{"NewMove","ByteProperty",0},{"bViaReplication","BoolProperty",4},{"bCheckCanDo","BoolProperty",8},{"ReturnValue","BoolProperty",12}};
    const CarpetParam load[]={{"ObjectName","StrProperty",0},{"ObjectClass","ClassProperty",12},{"MayFail","BoolProperty",16},{"ReturnValue","ObjectProperty",20}};
    const CarpetParam collision[]={{"bNewColActors","BoolProperty",0},{"bNewBlockActors","BoolProperty",4},{"bNewIgnoreEncroachers","BoolProperty",8}};
    carpetLocation=carpetFunction("Actor","SetLocation",loc,2);
    carpetRotation=carpetFunction("Actor","SetRotation",rot,2);
    carpetPhysics=carpetFunction("Actor","SetPhysics",phys,1);
    carpetSetMove=carpetFunction("TdPawn","SetMove",sm,4);
    carpetLoad=carpetFunction("Object","DynamicLoadObject",load,4);
    carpetCollision=carpetFunction("Actor","SetCollision",collision,3);
    carpetJumpFunction=carpetFunction("TdPlayerInput","Jump",0,0);
    carpetInputOffset=property("PlayerController","PlayerInput","ObjectProperty");
    carpetForwardOffset=property("PlayerInput","aForward","FloatProperty");
    carpetStrafeOffset=property("PlayerInput","aStrafe","FloatProperty");
    carpetHealthOffset=property("Pawn","Health","IntProperty");
    carpetAllowOffset=property("TdPawn","bAllowMoveChange","BoolProperty");
    carpetAccelerationOffset=property("Actor","Acceleration","StructProperty");
    Obj allow=field(findClass("TdPawn"),"bAllowMoveChange","BoolProperty");
    Obj jumpBit=field(findClass("PlayerController"),"bPressedJump","BoolProperty");
    if(allow && jumpBit && read<unsigned>(allow,0x84)==0x1000 && read<unsigned>(jumpBit,0x84)==2) carpetAllowMask=0x1000;
    const char* flags[]={"bCollideWorld","bCollideActors","bBlockActors","bIgnoreEncroachers"};
    bool collisionReady=true;
    for(int i=0;i<4;++i) {
        Obj flag=field(findClass("Actor"),flags[i],"BoolProperty");
        carpetCollisionOffsets[i]=property("Actor",flags[i],"BoolProperty");
        unsigned mask=flag?read<unsigned>(flag,0x84):0;
        carpetCollisionMasks[i]=mask;
        if(carpetCollisionOffsets[i]<0 || !mask || (mask&(mask-1))) collisionReady=false;
    }
    bool ok=carpetLocation && carpetRotation && carpetPhysics && carpetSetMove && carpetLoad && carpetCollision && carpetJumpFunction && carpetInputOffset>=0 && carpetForwardOffset>=0 && carpetStrafeOffset>=0 && carpetHealthOffset>=0 && carpetAllowOffset>=0 && carpetAccelerationOffset>=0 && carpetAllowMask && rotationOffset>=0 && collisionReady;
    logf_("par/me/carpet: reflected flight/no-clip schemas %s; cloths disabled",ok?"ready":"unsupported; flight disabled");
    return ok;
}
void carpetCall(Obj self,Obj fn,unsigned char* parms) {
    if(!live(self) || !live(fn)) return;
    // UE3 ProcessEvent deliberately skips indexed intrinsic natives. SDK
    // wrappers temporarily clear iNative so it uses the checked exec pointer.
    // Restore even on SEH; all calls stay on the observed game thread.
    unsigned short saved=read<unsigned short>(fn,0x94);
    if(saved) *(unsigned short*)(fn+0x94)=0;
    __try {original(self,fn,parms,0);}
    __finally {if(saved) *(unsigned short*)(fn+0x94)=saved;}
}
void carpetSetPhysics(Obj p,int physics) {unsigned char args[64]={}; args[0]=(unsigned char)physics; carpetCall(p,carpetPhysics,args);}
void carpetRestoreCollision(bool native=true) {
    if(!carpetNoclipOwned) return;
    if(live(carpetPawn)) {
        if(native) {
            unsigned char args[64]={};
            for(int i=1;i<4;++i) *(unsigned*)(args+(i-1)*4)=carpetSavedCollision[i]?1:0;
            carpetCall(carpetPawn,carpetCollision,args);
        }
        for(int i=0;i<4;++i) {
            unsigned& word=*(unsigned*)(carpetPawn+carpetCollisionOffsets[i]);
            word=(word&~carpetCollisionMasks[i])|carpetSavedCollision[i];
        }
    }
    carpetNoclipOwned=false;
}
void carpetEnd(const char* reason) {
    flightFogEnd();
    carpetMountPending=false; carpetObservedInput=0;
    if(!carpetFlying) {carpetGesture.reset(true); carpetPawn=carpetWorld=carpetController=0; return;}
    bool wasFlying=carpetFlying;
    carpetFlying=false; carpetJumpPending=false; carpetGesture.reset(true);
    carpetRestoreCollision();
    if(wasFlying && live(carpetPawn)) {
        unsigned& flags=*(unsigned*)(carpetPawn+carpetAllowOffset);
        flags=(flags&~carpetAllowMask)|carpetSavedAllow;
    }
    if(wasFlying && live(carpetPawn) && live(carpetWorld) && read<Obj>(carpetPawn,worldOffset)==carpetWorld && read<int>(carpetPawn,carpetHealthOffset)>0) {
        unsigned char args[64]={}; args[0]=2; carpetCall(carpetPawn,carpetSetMove,args);
        carpetSetPhysics(carpetPawn,2); // fall normally, then let the game land
        *(Vec*)(carpetPawn+velocityOffset)=Vec{0,0,0};
    }
    carpetPawn=carpetWorld=carpetController=0; ++carpetDismounts;
    logf_("par/me/carpet: dismounted (%s); flights=%u dismounts=%u",reason,carpetFlights,carpetDismounts);

}
void carpetStart(Obj controller,Obj pawn,Obj world,bool smoke=false) {
    if(!live(pawn) || !live(world) || read<int>(pawn,carpetHealthOffset)<=0) return;
    unsigned char args[128]={};
    carpetPawn=pawn; carpetWorld=world; carpetController=controller;
    carpetSavedAllow=read<unsigned>(pawn,carpetAllowOffset)&carpetAllowMask;
    Array moves=read<Array>(pawn,movesOffset);
    if(moves.count<=2 || !moves.data || !live(moves.data[2]) || strcmp(kind(moves.data[2]),"TdMove_Falling")) {carpetEnd("falling move unavailable"); return;}
    // Movement state zero has no move object. Keep a real TdMove_Falling
    // object for the native update, and use PHYS_Flying (4), not PHYS_None.
    carpetFlying=true; // transaction cleanup owns movement from here onwards
    for(int i=0;i<4;++i) carpetSavedCollision[i]=read<unsigned>(pawn,carpetCollisionOffsets[i])&carpetCollisionMasks[i];
    carpetNoclipOwned=true;
    *(unsigned*)(pawn+carpetCollisionOffsets[0])&=~carpetCollisionMasks[0];
    memset(args,0,sizeof args); *(unsigned*)(args+8)=1; carpetCall(pawn,carpetCollision,args);
    memset(args,0,sizeof args); args[0]=2; carpetCall(pawn,carpetSetMove,args);
    *(unsigned*)(pawn+carpetAllowOffset)&=~carpetAllowMask;
    carpetSetPhysics(pawn,4); *(Vec*)(pawn+velocityOffset)=Vec{0,0,0};
    if(read<unsigned char>(pawn,physicsOffset)!=4) {carpetEnd("flight setter rejected mode"); return;}
    *(Vec*)(pawn+carpetAccelerationOffset)=Vec{0,0,0};
    carpetFlying=true; carpetJumpPending=false; ++carpetFlights;
    carpetMountPending=false; carpetGesture.mounted(GetTickCount(),par_shortcut_down(PK_CANCEL)!=0);
    carpetThisTest=smoke; carpetTestTime=0; carpetTestCamera=false;
    flightFogStart(pawn,world);
    logf_("par/me/carpet: mounted gas-only flight; flights=%u physics=%u state=%u; player no-clip, WASD steer, Space rise, C descend, Shift 4x speed; Ctrl cancel unlocked after 2 seconds",carpetFlights,read<unsigned char>(pawn,physicsOffset),read<unsigned char>(pawn,stateOffset));

}
bool carpetJump(Obj self,Obj fn) {
    if(!carpetReady || carpetUnavailable || busy || !thread || GetCurrentThreadId()!=thread || fn!=carpetJumpFunction || self!=carpetObservedInput || !live(self)) return false;
    return carpetFlying; // Space rises in flight; do not run a parkour jump
}
bool carpetTick(Obj controller,Obj pawn,Obj world,DWORD now,float dt) {
    if(!carpetReady && !carpetUnavailable) {carpetReady=carpetPrepare(); carpetUnavailable=!carpetReady;}
    if(carpetReady) carpetObservedInput=read<Obj>(controller,carpetInputOffset);
    DWORD foregroundPid=0; GetWindowThreadProcessId(GetForegroundWindow(),&foregroundPid);
    bool controlsActive=foregroundPid==GetCurrentProcessId() && _finite(dt) && dt>0;
    char shortcutSmoke[8];
    bool smokeControls=GetEnvironmentVariableA("PXPAR_ME_CARPET_TEST",shortcutSmoke,sizeof shortcutSmoke) && atoi(shortcutSmoke)==1;
    bool enabled=par_shortcut_enabled(PK_RISE) || smokeControls;
    bool spaceHeld=controlsActive && par_shortcut_down(PK_RISE);
    bool cancelHeld=controlsActive && par_shortcut_down(PK_CANCEL);
    if(!enabled || !controlsActive) {carpetGesture.reset(true); carpetMountPending=false;}
    if(carpetFlying) {
        if(carpetGesture.observeCancel(cancelHeld,now)) carpetJumpPending=true;
        if(!enabled || pawn!=carpetPawn || world!=carpetWorld || read<int>(pawn,carpetHealthOffset)<=0 || carpetJumpPending || read<unsigned char>(pawn,physicsOffset)!=4) {
            carpetEnd(carpetJumpPending?"Ctrl cancel":!enabled?"mode disabled":"pawn/world/movement changed"); return true;
        }
        DWORD pid=0; GetWindowThreadProcessId(GetForegroundWindow(),&pid);
        Obj input=read<Obj>(controller,carpetInputOffset);
        float forward=0,strafe=0,up=0;
        if(pid==GetCurrentProcessId() && live(input)) {
            forward=(par_shortcut_down(PK_FORWARD)?1.f:0.f)-(par_shortcut_down(PK_BACK)?1.f:0.f);
            strafe=(par_shortcut_down(PK_RIGHT)?1.f:0.f)-(par_shortcut_down(PK_LEFT)?1.f:0.f);
            if(!_finite(forward) || !_finite(strafe)) {carpetEnd("invalid input"); return true;}
            // UE3 axis values are scaled; preserve direction and diagonals.
            float length=(float)sqrt(forward*forward+strafe*strafe);
            if(length>0.001f) {forward/=length; strafe/=length;}
            up=(spaceHeld?1.f:0.f)-((controlsActive && par_shortcut_down(PK_DESCEND))?1.f:0.f);
        }
        if(!_finite(dt) || dt<=0 || dt>0.1f) dt=0; // no teleport after a pause
        if(carpetThisTest && carpetTestTime<1.f) {
            // Explicit test-only gentle flight segment through the same flight
            // path, proving horizontal/vertical movement without UI key holds.
            forward=0.5f; strafe=0; up=0.25f; carpetTestTime+=dt;
        }
        Rot rot=read<Rot>(controller,rotationOffset); double yaw=rot.yaw*(6.283185307179586/65536.0);
        float boost=controlsActive && par_shortcut_down(PK_BOOST)?4.f:1.f;
        Vec delta={(float)(cos(yaw)*forward-sin(yaw)*strafe)*650*dt*boost,(float)(sin(yaw)*forward+cos(yaw)*strafe)*650*dt*boost,up*400*dt*boost};
        Vec before=read<Vec>(pawn,locationOffset);
        float distance=(float)sqrt(delta.x*delta.x+delta.y*delta.y+delta.z*delta.z);
        // Scale the movement bound too, preserving a true 4x boost even when
        // normal movement is capped at low frame rates. Pause protection stays.
        float maxStep=20.f*boost;
        if(distance>maxStep) {float scale=maxStep/distance; delta.x*=scale; delta.y*=scale; delta.z*=scale;}
        Vec target={before.x+delta.x,before.y+delta.y,before.z+delta.z};
        unsigned char args[128]={};
        if(distance>0.001f) {
            *(Vec*)args=target; carpetCall(pawn,carpetLocation,args);
        }
        *(Vec*)(pawn+velocityOffset)=Vec{0,0,0};
        *(Vec*)(pawn+carpetAccelerationOffset)=Vec{0,0,0};
        flightFogTick(pawn,world,now);
        if(carpetThisTest && carpetTestTime>=1 && !carpetTestCamera) {
            carpetTestCamera=true;
            Rot view=read<Rot>(controller,rotationOffset); view.pitch=-12000; view.roll=0;
            memset(args,0,sizeof args); *(Rot*)args=view; carpetCall(controller,carpetRotation,args);
        }
        if(unsigned(now-carpetLastLog)>2000) {
            carpetLastLog=now;
            Vec rider=read<Vec>(pawn,locationOffset);
            logf_("par/me/carpet: flying physics=%u state=%u dt=%.4f input=%.2f %.2f %.2f position=%.1f %.1f %.1f",read<unsigned char>(pawn,physicsOffset),read<unsigned char>(pawn,stateOffset),dt,forward,strafe,up,rider.x,rider.y,rider.z);
        }
        return true;
    }
    if(!carpetReady || carpetUnavailable) return false;
    // Explicit smoke-test launch: ordinary previews require a one-second hold.
    char test[8]={};
    if(!carpetTestConsumed && GetEnvironmentVariableA("PXPAR_ME_CARPET_TEST",test,sizeof test) && atoi(test)==1) {
        carpetTestConsumed=true;
        if(enabled) {carpetStart(controller,pawn,world,true); return carpetFlying;}
    }
    if(carpetGesture.observeHold(enabled && controlsActive,spaceHeld,now)) {carpetStart(controller,pawn,world); return carpetFlying;}
    return false;
}
