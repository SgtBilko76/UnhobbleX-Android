// Verified 2010 Mafia core only. Cache triangle candidates within one joined
// collision dispatch; never carry mesh results into another simulation dispatch.
#pragma once
#include <stdint.h>

enum { MQ_SETS=256, MQ_WAYS=2, MQ_TRIANGLES=512 };
typedef int (__fastcall *MafiaQueryFn)(void*,void*,void*,const float*,void*,void*,void*);
typedef char (__fastcall *MafiaResizeFn)(void*,void*,unsigned);
typedef struct MafiaQueryKey {
    unsigned box[15],model,mesh,model_flags,tri_count,triangles,vertices,flags,option;
} MafiaQueryKey;
typedef struct MafiaQueryEntry {
    volatile LONG busy;volatile unsigned hash;volatile uint64_t epoch;
    MafiaQueryKey key;unsigned count,own,flags,boxes,tests,result[MQ_TRIANGLES];
} MafiaQueryEntry;
typedef struct MafiaQueryStats {
    unsigned long long hit,miss,stored,verify,bad,bypass,large,busy,allocation;
    unsigned tick;unsigned scratch[MQ_TRIANGLES];struct MafiaQueryStats* next;
} MafiaQueryStats;
static MafiaQueryEntry* g_mq_entries;
static MafiaQueryFn g_mq_original;
static MafiaResizeFn g_mq_resize;
static unsigned char* g_mq_return;
static int g_mq_mode;
static volatile LONG g_mq_disabled;
__declspec(align(8)) static volatile LONG64 g_mq_epoch_counter;
static __declspec(thread) uint64_t t_mq_epoch;
static __declspec(thread) MafiaQueryStats* t_mq_stats;
static MafiaQueryStats* volatile g_mq_stats;

static MafiaQueryStats* mq_stats(void) {
    if(!t_mq_stats) {
        MafiaQueryStats* p=(MafiaQueryStats*)_aligned_malloc(sizeof(*p),64);
        if(!p)return NULL;memset(p,0,sizeof(*p));
        for(;;){MafiaQueryStats* old=g_mq_stats;p->next=old;
            if(_InterlockedCompareExchangePointer((void* volatile*)&g_mq_stats,p,old)==old)break;}
        t_mq_stats=p;
    }
    return t_mq_stats;
}
static unsigned mq_hash(const MafiaQueryKey* key) {
    const unsigned* p=(const unsigned*)key;unsigned h=0x811c9dc5u;
    for(unsigned i=0;i<sizeof(*key)/4;++i){h^=p[i];h*=16777619u;}
    h^=h>>16;h*=0x85ebca6bu;return h^(h>>13);
}
static int mq_run(void* self,void* edx,void* a1,const float* obb,void* model,void* a4,void* a5) {
    if(!g_mq_entries || g_mq_disabled || !t_mq_epoch || !g_ctl || !g_ctl->enabled ||
       g_ctl->game!=PC_GAME_MAFIA || g_ctl->effects_mode!=1 || !self || !a1 || !obb || !model || a4 || a5)
        return g_mq_original(self,edx,a1,obb,model,a4,a5);
    MafiaQueryStats* st=mq_stats();if(!st)return g_mq_original(self,edx,a1,obb,model,a4,a5);
    unsigned char* s=(unsigned char*)self;unsigned char* m=(unsigned char*)model;
    unsigned char* mesh=*(unsigned char**)(m+4);unsigned flags=*(unsigned*)(s+4);
    if((flags&3) || !mesh || s[0x130]){++st->bypass;return g_mq_original(self,edx,a1,obb,model,a4,a5);}
    // Native traversal of a tiny mesh costs less than hashing/copying a list.
    if(*(unsigned*)(mesh+8)<32){++st->bypass;return g_mq_original(self,edx,a1,obb,model,a4,a5);}
    MafiaQueryKey key;memcpy(key.box,obb,60);key.model=(unsigned)(size_t)m;
    key.mesh=(unsigned)(size_t)mesh;key.model_flags=*(unsigned*)(m+8);
    key.tri_count=*(unsigned*)(mesh+8);key.triangles=*(unsigned*)(mesh+0x10);
    key.vertices=*(unsigned*)(mesh+0x14);key.flags=flags;key.option=s[0x130];
    unsigned h=mq_hash(&key);MafiaQueryEntry* set=g_mq_entries+(h&(MQ_SETS-1))*MQ_WAYS;
    uint64_t generation=t_mq_epoch;
    for(unsigned way=0;way<MQ_WAYS;++way) {
        MafiaQueryEntry* e=set+way;
        // Cheap unlocked rejection; all data is rechecked under the lock.
        if(e->hash!=h || e->epoch!=generation)continue;
        if(_InterlockedCompareExchange(&e->busy,1,0)){++st->busy;continue;}
        if(e->hash!=h || e->epoch!=generation || memcmp(&e->key,&key,sizeof key)){
            _InterlockedExchange(&e->busy,0);continue;
        }
        unsigned n=e->count,own=e->own,fo=e->flags,boxes=e->boxes,tests=e->tests;
        unsigned char* cont=own?s+0x134:*(unsigned char**)a1;
        int verify=g_mq_mode==2 || (++st->tick&63)==0;
        if(!cont || n>MQ_TRIANGLES){_InterlockedExchange(&e->busy,0);break;}
        if(verify) {
            memcpy(st->scratch,e->result,n*4);_InterlockedExchange(&e->busy,0);
            int r=g_mq_original(self,edx,a1,obb,model,a4,a5);++st->verify;
            unsigned char* actual=*(unsigned char**)(s+0x10);
            int same=(unsigned char)r==1 && actual==cont && *(unsigned*)(actual+4)==n &&
                     (!n || !memcmp(*(void**)(actual+8),st->scratch,n*4)) &&
                     *(unsigned*)(s+4)==fo && *(void**)(s+8)==model && *(void**)(s+0xc)==mesh &&
                     *(unsigned*)(s+0x2c)==boxes && *(unsigned*)(s+0x30)==tests;
            if(!same){++st->bad;if(!_InterlockedExchange(&g_mq_disabled,1))logf_("par/mafia/query: native verification mismatch; cache disabled for this process");}
            return r;
        }
        // Native Container::Resize takes the number of additional indices.
        // Clear count before resizing, just as the native preparation does.
        *(unsigned*)(cont+4)=0;
        if(*(unsigned*)cont<n && !g_mq_resize(cont,NULL,n)) {
            ++st->allocation;_InterlockedExchange(&e->busy,0);break;
        }
        void* dst=*(void**)(cont+8);
        if(n && !dst){++st->allocation;_InterlockedExchange(&e->busy,0);break;}
        if(n)memcpy(dst,e->result,n*4);*(unsigned*)(cont+4)=n;
        *(unsigned*)(s+4)=fo;*(void**)(s+8)=model;*(void**)(s+0xc)=mesh;*(void**)(s+0x10)=cont;
        *(unsigned*)(s+0x2c)=boxes;*(unsigned*)(s+0x30)=tests;
        _InterlockedExchange(&e->busy,0);++st->hit;return 1;
    }
    int r=g_mq_original(self,edx,a1,obb,model,a4,a5);++st->miss;
    unsigned char* cont=*(unsigned char**)(s+0x10);
    unsigned own=cont==s+0x134?1:cont==*(unsigned char**)a1?0:2;
    unsigned n=cont?*(unsigned*)(cont+4):0;
    if((unsigned char)r!=1 || own>1 || n>MQ_TRIANGLES || (n&&!*(void**)(cont+8))){++st->large;return r;}
    MafiaQueryEntry* e=set+((unsigned)st->miss&1);
    for(unsigned way=0;way<MQ_WAYS;++way)if(set[way].epoch!=generation){e=set+way;break;}
    if(_InterlockedCompareExchange(&e->busy,1,0)){++st->busy;return r;}
    e->epoch=0;e->key=key;e->count=n;e->own=own;e->flags=*(unsigned*)(s+4);
    e->boxes=*(unsigned*)(s+0x2c);e->tests=*(unsigned*)(s+0x30);
    if(n)memcpy(e->result,*(void**)(cont+8),n*4);
    e->hash=h;e->epoch=generation;_InterlockedExchange(&e->busy,0);++st->stored;return r;
}
static __declspec(noinline) int __fastcall mq_hook(void* self,void* edx,void* a1,const float* obb,void* model,void* a4,void* a5) {
    if((unsigned char*)_ReturnAddress()!=g_mq_return)return g_mq_original(self,edx,a1,obb,model,a4,a5);
    return mq_run(self,edx,a1,obb,model,a4,a5);
}
static void mafia_query_install(unsigned char* base,int mode) {
    if(mode<1 || mode>2)return;
    const unsigned char query[]={0x81,0xec,0x88,0,0,0,0x53,0x55,0x56,0x8b,0xf1,0x8b,0x46,4};
    const unsigned char resize[]={0xd9,0xee,0x83,0xec,0xc,0x56,0x8b,0xf1,0xd8,0x5e,0xc};
    unsigned char* target=base+0x10a9c0;unsigned char* site=base+0x1b69c2;
    if(memcmp(target,query,sizeof query) || memcmp(base+0x106d20,resize,sizeof resize) ||
       site[0]!=0xe8 || site+5+*(int*)(site+1)!=target || memcmp(site+5,"\x8b\x46\x10",3)){
        logf_("par/mafia/query: query/caller/resize signature mismatch; native retained");return;
    }
    g_mq_entries=(MafiaQueryEntry*)VirtualAlloc(NULL,sizeof(MafiaQueryEntry)*MQ_SETS*MQ_WAYS,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);
    unsigned char* tramp=(unsigned char*)VirtualAlloc(NULL,16,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE);
    if(!g_mq_entries || !tramp){logf_("par/mafia/query: allocation failed; native retained");return;}
    memcpy(tramp,target,6);tramp[6]=0xe9;*(int*)(tramp+7)=(int)(target+6-(tramp+11));
    DWORD protection;if(!VirtualProtect(target,6,PAGE_EXECUTE_READWRITE,&protection))return;
    g_mq_original=(MafiaQueryFn)tramp;g_mq_resize=(MafiaResizeFn)(base+0x106d20);g_mq_return=site+5;g_mq_mode=mode;
    target[0]=0xe9;*(int*)(target+1)=(int)((unsigned char*)mq_hook-(target+5));target[5]=0x90;
    VirtualProtect(target,6,protection,&protection);FlushInstructionCache(GetCurrentProcess(),target,6);
    logf_("par/mafia/query: exact within-dispatch cache ready, mode %d, %u entries, %u triangles/list, %u bytes; Mode 3 only",mode,MQ_SETS*MQ_WAYS,MQ_TRIANGLES,(unsigned)(sizeof(MafiaQueryEntry)*MQ_SETS*MQ_WAYS));
}
static void mafia_query_report(void) {
    if(!g_mq_mode)return;
    unsigned long long hit=0,miss=0,stored=0,verify=0,bad=0,bypass=0,large=0,busy=0,allocation=0;
    for(MafiaQueryStats* s=g_mq_stats;s;s=s->next){hit+=s->hit;miss+=s->miss;stored+=s->stored;verify+=s->verify;bad+=s->bad;bypass+=s->bypass;large+=s->large;busy+=s->busy;allocation+=s->allocation;}
    logf_("par/mafia/query: hits %I64u, misses %I64u, stores %I64u, checks %I64u, mismatches %I64u, bypass %I64u, uncacheable %I64u, busy %I64u, allocation %I64u; disabled %ld",hit,miss,stored,verify,bad,bypass,large,busy,allocation,g_mq_disabled);
}
