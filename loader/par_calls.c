#include "par_calls.h"
#include "par_ctl.h"
#include <stdio.h>
#include <string.h>
extern void logf_(const char*,...);
#define CALL_CAPACITY 65536u
typedef struct CallHeader {
    unsigned magic,version,event_bytes,capacity;
    volatile LONG head,tail;
    __declspec(align(8)) volatile LONG64 dropped;
    LONGLONG frequency,epoch;
    unsigned pid;volatile LONG installed;
    unsigned char reserved[128-56];
} CallHeader;
typedef struct CallEvent {
    volatile LONG ready;unsigned kind,tid,owner;
    LONGLONG start,duration;
    unsigned a,b,c,frame;
} CallEvent;
C_ASSERT(sizeof(CallHeader)==128);
C_ASSERT(offsetof(CallHeader,dropped)==24);
C_ASSERT(offsetof(CallHeader,frequency)==32);
C_ASSERT(sizeof(CallEvent)==48);
volatile int g_call_trace_on;
static CallHeader* calls;
void par_calls_init(void) {
    char flag[8],name[64];LARGE_INTEGER f,t;
    if(!GetEnvironmentVariableA("PXPAR_CALL_TRACE",flag,sizeof flag)||flag[0]!='1')return;
    snprintf(name,sizeof name,"PhysXParCalls_%lu",GetCurrentProcessId());
    HANDLE h=CreateFileMappingA(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE,0,sizeof(CallHeader)+CALL_CAPACITY*sizeof(CallEvent),name);
    CallHeader* p=h?(CallHeader*)MapViewOfFile(h,FILE_MAP_ALL_ACCESS,0,0,0):NULL;
    if(!p){if(h)CloseHandle(h);logf_("calls: mapping creation failed (%lu)",GetLastError());return;}
    memset(p,0,sizeof(CallHeader)+CALL_CAPACITY*sizeof(CallEvent));QueryPerformanceFrequency(&f);QueryPerformanceCounter(&t);
    p->version=1;p->event_bytes=sizeof(CallEvent);p->capacity=CALL_CAPACITY;p->frequency=f.QuadPart;p->epoch=t.QuadPart;p->pid=GetCurrentProcessId();
    MemoryBarrier();p->magic=0x54435850u;calls=p;g_call_trace_on=1;
    logf_("calls: per-call wall timing enabled (%s, %u slots); uninstrumented internal/API calls are not recorded; external collector required",name,CALL_CAPACITY);
}
void par_calls_register(unsigned mask){if(calls)InterlockedOr(&calls->installed,(LONG)mask);}
LONGLONG par_call_clock(void){LARGE_INTEGER t;QueryPerformanceCounter(&t);return t.QuadPart;}
void par_call_end(LONGLONG start,unsigned kind,void* owner,unsigned a,unsigned b,unsigned c) {
    if(!start||!calls||!g_ctl||(g_ctl->game!=PC_GAME_MAFIA && g_ctl->game!=PC_GAME_METRO))return;
    LONGLONG end=par_call_clock();LONG head;
    for(;;) {
        head=InterlockedCompareExchange(&calls->head,0,0);
        if((unsigned)(head-InterlockedCompareExchange(&calls->tail,0,0))>=CALL_CAPACITY){InterlockedIncrement64(&calls->dropped);return;}
        if(InterlockedCompareExchange(&calls->head,head+1,head)==head)break;
    }
    CallEvent* e=(CallEvent*)(calls+1)+((unsigned)head&(CALL_CAPACITY-1));
    e->kind=kind;e->tid=GetCurrentThreadId();e->owner=(unsigned)(ULONG_PTR)owner;
    e->start=start;e->duration=end-start;e->a=a;e->b=b;e->c=c;e->frame=g_ctl->frames_total;
    MemoryBarrier();InterlockedExchange(&e->ready,1);
}
