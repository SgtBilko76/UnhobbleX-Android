// Pro Max owns only the current emitter pool's reflected component limit.
// This is separate from PhysXParticleSystem.MaxParticles and particle lifetime.
Obj meBudgetPool;
int meBudgetLimitOffset=-1,meBudgetActiveOffset=-1,meBudgetSavedLimit;
bool meBudgetPrepared=false,meBudgetOwned=false;
DWORD meBudgetLastLog;
unsigned meBudgetHighWater;
const int meBudgetComponentLimit=512;

void meBudgetEnd() {
    if(meBudgetOwned && live(meBudgetPool) && meBudgetLimitOffset>=0
            && read<int>(meBudgetPool,meBudgetLimitOffset)==meBudgetComponentLimit) {
        *(int*)(meBudgetPool+meBudgetLimitOffset)=meBudgetSavedLimit;
        logf_("par/me/budget: restored emitter component limit=%d",meBudgetSavedLimit);
    }
    meBudgetPool=0; meBudgetOwned=false; meBudgetHighWater=0;
}
void meBudgetTick(Obj pool,DWORD now) {
    if(meBudgetPool!=pool || !live(pool)) meBudgetEnd();
    if(!live(pool)) return;
    if(!meBudgetPrepared) {
        meBudgetPrepared=true;
        meBudgetLimitOffset=property("EmitterPool","MaxActiveEffects","IntProperty");
        meBudgetActiveOffset=property("EmitterPool","ActiveComponents","ArrayProperty");
    }
    if(meBudgetLimitOffset<0 || meBudgetActiveOffset<0) return;
    if(!meBudgetPool) {
        int old=read<int>(pool,meBudgetLimitOffset);
        // Preserve zero and higher custom settings. Reject invalid values
        // rather than inventing a replacement for their existing behavior.
        if(old<0 || old>65535) return;
        meBudgetPool=pool; meBudgetSavedLimit=old;
        if(old>0 && old<meBudgetComponentLimit) {
            *(int*)(pool+meBudgetLimitOffset)=meBudgetComponentLimit;
            meBudgetOwned=true;
        }
        logf_("par/me/budget: emitter component limit %d -> %d; PhysX particle caps and authored lifetimes unchanged",old,read<int>(pool,meBudgetLimitOffset));
    }
    Array active=read<Array>(pool,meBudgetActiveOffset);
    if(active.count<0 || active.count>active.capacity || active.capacity>65535) return;
    if((unsigned)active.count>meBudgetHighWater) meBudgetHighWater=active.count;
    if(unsigned(now-meBudgetLastLog)>=2000) {
        meBudgetLastLog=now;
        logf_("par/me/budget: active-components=%d limit=%d high-water=%u; components are not particle counts",active.count,read<int>(pool,meBudgetLimitOffset),meBudgetHighWater);
    }
}
void meBudgetAuditGlass(Obj asset) {
    int meshSystemOffset=property("ParticleModuleTypeDataMeshPhysX","PhysXParSys","ObjectProperty");
    int maxOffset=property("PhysXParticleSystem","MaxParticles","IntProperty");
    int reserveOffset=property("PhysXParticleSystem","ParticleReserve","IntProperty");
    if(meshSystemOffset<0 || maxOffset<0 || reserveOffset<0) return;
    Array all=objects(); Obj seen[16]={}; int count=0;
    for(int i=0;i<all.count;++i) {
        Obj module=all.data[i];
        if(!live(module) || !isA(module,"ParticleModuleTypeDataMeshPhysX")) continue;
        Obj outer=read<Obj>(module,0x28);
        for(int depth=0;outer && outer!=asset && depth<16;++depth) outer=read<Obj>(outer,0x28);
        if(outer!=asset) continue;
        Obj system=read<Obj>(module,meshSystemOffset);
        if(!live(system) || !isA(system,"PhysXParticleSystem")) continue;
        bool duplicate=false;
        for(int j=0;j<count;++j) if(seen[j]==system) duplicate=true;
        if(duplicate || count==16) continue;
        seen[count++]=system;
        logf_("par/me/budget: glass PhysX system %s max-particles=%d reserve=%d shared native pool",path(system).c_str(),read<int>(system,maxOffset),read<int>(system,reserveOffset));
    }
}
