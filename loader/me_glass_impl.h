// A private package gives its debris system a fresh, correctly sized native
// allocation. Never resize a live fluid by writing its authored MaxParticles.
Obj meEnhancedGlass;
bool meEnhancedGlassTried;
void meEnhancedGlassReset() {meEnhancedGlass=0; meEnhancedGlassTried=false;}
Obj meGlassForBurst() {return live(meEnhancedGlass)?meEnhancedGlass:glass;}
void meEnhancedGlassTick(Obj pawn) {
    if(live(meEnhancedGlass) || meEnhancedGlassTried || !live(carpetLoad)) return;
    meEnhancedGlassTried=true;
    char opt[8]={};
    DWORD choice=GetEnvironmentVariableA("PXPAR_ME_PRIVATE_GLASS",opt,sizeof opt);
    if(choice) {if(atoi(opt)!=1) return;}
    else {
        char marker[MAX_PATH*2]; snprintf(marker,sizeof marker,"%spar_me_private_glass.txt",ctl->dir);
        if(GetFileAttributesA(marker)==INVALID_FILE_ATTRIBUTES) return;
    }
    static wchar_t asset[]=L"PXPar_ImpactEffects.Effects.PX_Impact_Glass_Heli_01";
    struct String {wchar_t* data; int count,capacity;};
    unsigned char args[64]={};
    *(String*)args=String{asset,(int)(sizeof(asset)/sizeof(wchar_t)),(int)(sizeof(asset)/sizeof(wchar_t))};
    *(Obj*)(args+12)=findClass("ParticleSystem"); *(unsigned*)(args+16)=1;
    carpetCall(pawn,carpetLoad,args); Obj candidate=*(Obj*)(args+20); refreshNames();
    if(!live(candidate) || !isA(candidate,"ParticleSystem") || path(candidate)!="PXPar_ImpactEffects.Effects.PX_Impact_Glass_Heli_01") {
        logf_("par/me/glass: private glass asset unavailable; using original glass"); return;
    }
    int link=property("ParticleModuleTypeDataMeshPhysX","PhysXParSys","ObjectProperty");
    int max=property("PhysXParticleSystem","MaxParticles","IntProperty");
    int reserve=property("PhysXParticleSystem","ParticleReserve","IntProperty");
    if(link<0 || max<0 || reserve<0) return;
    Array all=objects(); int modules=0;
    for(int i=0;i<all.count;++i) {
        Obj module=all.data[i];
        if(!live(module) || !isA(module,"ParticleModuleTypeDataMeshPhysX")) continue;
        Obj outer=read<Obj>(module,0x28);
        for(int depth=0;outer && outer!=candidate && depth<16;++depth) outer=read<Obj>(outer,0x28);
        if(outer!=candidate) continue;
        Obj system=read<Obj>(module,link);
        if(!live(system) || !isA(system,"PhysXParticleSystem") || path(system)!="PXPar_ImpactEffects.weapon_debris"
                || read<int>(system,max)!=3500 || read<int>(system,reserve)!=450) {
            logf_("par/me/glass: private debris capacity validation failed; using original glass"); return;
        }
        ++modules;
    }
    if(!modules) {logf_("par/me/glass: private PhysX mesh modules missing; using original glass"); return;}
    meEnhancedGlass=candidate;
    logf_("par/me/glass: private glass ready; max-particles=3500 reserve=450 PhysX mesh modules=%d; original asset unchanged",modules);
    meBudgetAuditGlass(candidate);
}
