// Included after the checked engine helpers and emitter spawn wrapper.
Obj flightFogAsset,flightFogComponent,flightFogWorld;
Obj flightFogTranslation,flightFogAbsolute,flightFogDeactivate;
int flightFogTemplateOffset=-1,flightFogActiveOffset=-1;
unsigned flightFogActiveMask;
bool flightFogSchemasPrepared=false,flightFogSchemasReady=false;
DWORD flightFogNextSpawn,flightFogRestartAt;
unsigned flightFogSpawns;

bool flightFogStaticCollision(Obj asset) {
    int systemOffset=property("ParticleModuleTypeDataPhysX","PhysXParSys","ObjectProperty");
    int collisionOffset=property("PhysXParticleSystem","bStaticCollision","BoolProperty");
    Obj flag=field(findClass("PhysXParticleSystem"),"bStaticCollision","BoolProperty");
    unsigned mask=flag?read<unsigned>(flag,0x84):0;
    if(systemOffset<0 || collisionOffset<0 || !mask || (mask&(mask-1))) {
        logf_("par/me/fog: static-collision schema unavailable; system-offset=%d collision-offset=%d mask=%x",systemOffset,collisionOffset,mask);
        return false;
    }
    Array all=objects(); int count=0;
    for(int i=0;i<all.count;++i) {
        Obj module=all.data[i];
        if(!live(module) || !isA(module,"ParticleModuleTypeDataPhysX")) continue;
        Obj outer=read<Obj>(module,0x28);
        for(int depth=0;outer && outer!=asset && depth<16;++depth) outer=read<Obj>(outer,0x28);
        if(outer!=asset) continue;
        Obj system=read<Obj>(module,systemOffset);
        if(!live(system) || !isA(system,"PhysXParticleSystem") || !(read<unsigned>(system,collisionOffset)&mask)) {
            logf_("par/me/fog: rejected PhysX system for %s; static collision missing or disabled",path(module).c_str());
            return false;
        }
        ++count;
    }
    logf_("par/me/fog: PhysX modules=%d static-collision=%s",count,count?"enabled":"unsupported");
    return count>0;
}
bool flightFogPrepare() {
    if(!flightFogSchemasPrepared) {
        flightFogSchemasPrepared=true;
        const CarpetParam translation[]={{"NewTranslation","StructProperty",0}};
        // Engine.u uses NewAbsolute*, without a leading 'b'. The old names
        // rejected this native schema, disabling fog before it could spawn.
        const CarpetParam absolute[]={{"NewAbsoluteTranslation","BoolProperty",0},{"NewAbsoluteRotation","BoolProperty",4},{"NewAbsoluteScale","BoolProperty",8}};
        flightFogTranslation=carpetFunction("PrimitiveComponent","SetTranslation",translation,1);
        flightFogAbsolute=carpetFunction("ActorComponent","SetAbsolute",absolute,3);
        if(!flightFogAbsolute) flightFogAbsolute=carpetFunction("PrimitiveComponent","SetAbsolute",absolute,3);
        flightFogDeactivate=carpetFunction("ParticleSystemComponent","DeactivateSystem",0,0);
        flightFogTemplateOffset=property("ParticleSystemComponent","Template","ObjectProperty");
        flightFogActiveOffset=property("ParticleSystemComponent","bIsActive","BoolProperty");
        Obj active=field(findClass("ParticleSystemComponent"),"bIsActive","BoolProperty");
        flightFogActiveMask=active?read<unsigned>(active,0x84):0;
        flightFogSchemasReady=flightFogTranslation && flightFogAbsolute && flightFogDeactivate && flightFogTemplateOffset>=0
            && flightFogActiveOffset>=0 && flightFogActiveMask && !(flightFogActiveMask&(flightFogActiveMask-1));
        logf_("par/me/fog: follow/deactivate schemas %s; translation=%s absolute=%s deactivate=%s template-offset=%d active-offset=%d active-mask=%x",flightFogSchemasReady?"ready":"unsupported; fog disabled",flightFogTranslation?"ok":"missing",flightFogAbsolute?"ok":"missing",flightFogDeactivate?"ok":"missing",flightFogTemplateOffset,flightFogActiveOffset,flightFogActiveMask);
    }
    return flightFogSchemasReady;
}
bool flightFogOwned() {
    return live(flightFogComponent) && isA(flightFogComponent,"ParticleSystemComponent")
        && flightFogTemplateOffset>=0 && read<Obj>(flightFogComponent,flightFogTemplateOffset)==flightFogAsset;
}
void flightFogEnd() {
    // Fog shutdown must never prevent restoring the rider.
    __try {
        if(flightFogOwned() && live(flightFogDeactivate)) {
            unsigned char args[64]={}; carpetCall(flightFogComponent,flightFogDeactivate,args);
            logf_("par/me/fog: emission stopped; existing gas drains naturally");
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {logf_("par/me/fog: shutdown fault; rider cleanup continues");}
    flightFogComponent=flightFogWorld=0;
}
void flightFogTick(Obj pawn,Obj world,DWORD now) {
    if(!flightFogSchemasReady || !live(flightFogAsset) || world!=flightFogWorld) return;
    Vec pos=read<Vec>(pawn,locationOffset); pos.z-=115.f;
    // Both authored emitters run once for two seconds (second delay 0.25s).
    // bIsActive can remain set while old particles drain. Restart emission
    // after that window rather than waiting for every old particle to die.
    // The pool retains retired components; never move or modify their gas.
    if(flightFogOwned() && (int)(now-flightFogRestartAt)>=0) {
        unsigned char stop[64]={}; carpetCall(flightFogComponent,flightFogDeactivate,stop);
        flightFogComponent=0;
    }
    if(!flightFogOwned() || !(read<unsigned>(flightFogComponent,flightFogActiveOffset)&flightFogActiveMask)) {
        if((int)(now-flightFogNextSpawn)<0) return;
        flightFogNextSpawn=now+500;
        Obj pool=read<Obj>(world,poolOffset);
        if(!live(pool) || !live(spawnFunction)) {
            logf_("par/me/fog: emission waiting for verified emitter pool/spawn function");
            return;
        }
        flightFogComponent=emitOne(pool,flightFogAsset,pos,Rot{0,0,0});
        if(!flightFogOwned()) {flightFogComponent=0; logf_("par/me/fog: emitter spawn failed or returned an unexpected template"); return;}
        unsigned char args[64]={}; *(unsigned*)args=1; *(unsigned*)(args+4)=1; *(unsigned*)(args+8)=1;
        carpetCall(flightFogComponent,flightFogAbsolute,args);
        flightFogRestartAt=now+2250;
        logf_("par/me/fog: continuous emitter started #%u %s",++flightFogSpawns,path(flightFogAsset).c_str());
    }
    unsigned char args[64]={}; *(Vec*)args=pos;
    carpetCall(flightFogComponent,flightFogTranslation,args);
}
void flightFogStart(Obj pawn,Obj world) {
    flightFogEnd();
    if(!flightFogPrepare()) return;
    if(!live(flightFogAsset)) {
        static wchar_t asset[]=L"PX_LevelEffects.Effects.PX_Smoke_Sp09_Mill_ServerHalonGas_01";
        struct String {wchar_t* data; int count,capacity;};
        unsigned char args[64]={};
        *(String*)args=String{asset,(int)(sizeof(asset)/sizeof(wchar_t)),(int)(sizeof(asset)/sizeof(wchar_t))};
        *(Obj*)(args+12)=findClass("ParticleSystem"); *(unsigned*)(args+16)=1;
        carpetCall(pawn,carpetLoad,args); flightFogAsset=*(Obj*)(args+20); refreshNames();
    }
    if(!live(flightFogAsset) || !isA(flightFogAsset,"ParticleSystem") || !flightFogStaticCollision(flightFogAsset)) {
        logf_("par/me/fog: collision-capable halon gas unavailable; no visual-only smoke fallback");
        return;
    }
    flightFogWorld=world; flightFogNextSpawn=GetTickCount();
    flightFogTick(pawn,world,GetTickCount());
}
