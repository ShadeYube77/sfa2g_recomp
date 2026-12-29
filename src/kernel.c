#include <setjmp.h>
/* Minimal PS2 EE kernel: threads (as coroutines) and semaphores, enough for SFA2 Gold.
   Single core, priority scheduling: lower number = higher priority. */
#ifndef _WIN32
#define _GNU_SOURCE
#endif
#include "../gen/runtime.h"
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
typedef LPVOID ctx_t;
#else
#include <ucontext.h>
#include <execinfo.h>
typedef ucontext_t ctx_t;
#endif
typedef void(*fn_t)(CPU*); fn_t lookup_fn(uint32_t);
enum { T_FREE, T_DORMANT, T_READY, T_RUN, T_WAIT, T_DEAD };
typedef struct { int st, prio, wakeups, sema; uint32_t entry, stack, size, gp, arg; CPU cpu; ctx_t ctx; void *cstack; long seq; } Thread;
#define MAXT 64
static Thread T[MAXT]; static int cur=1; static long seqc=0;
/* setjmp/longjmp support: each MIPS jmp_buf address gets a host jmp_buf, owned by the
   game thread (and thread run) that set it. */
static unsigned tgen[MAXT];
static struct { uint32_t addr; int th; unsigned gen; jmp_buf jb; } JB[32]; static int njb;
jmp_buf *rt_jmpbuf(uint32_t addr){
    int i; for(i=0;i<njb;i++) if(JB[i].addr==addr) break;
    if(i==njb){ if(njb==32){ fprintf(stderr,"rt_jmpbuf: table full\n"); i=31; } else njb++; }
    JB[i].addr=addr; JB[i].th=cur; JB[i].gen=tgen[cur]; return &JB[i].jb;
}
void rt_longjmp(uint32_t addr){
    for(int i=0;i<njb;i++) if(JB[i].addr==addr){
        if(JB[i].th==cur && JB[i].gen==tgen[cur]) longjmp(JB[i].jb,1);
        fprintf(stderr,"rt_longjmp %08x: buffer set by thread %d, now in thread %d\n",addr,JB[i].th,cur); return;
    }
    fprintf(stderr,"rt_longjmp %08x: never set\n",addr);
}   /* thread 1 = main thread, as on the PS2 */
void k_schedule(void);
typedef struct { int used, count, max, init; } Sema;
static Sema S[64];
int g_ktrace=0;
#define KLOG(...) do{ if(g_ktrace) { fprintf(stderr,"[k] " __VA_ARGS__); fputc('\n',stderr);} }while(0)

void k_init(int host_prio){ cur=1; T[1].st=T_RUN; T[1].prio=host_prio;
#ifdef _WIN32
    if(!T[1].ctx) T[1].ctx=ConvertThreadToFiber(NULL);
#endif
}
CPU *k_cpu(void){ return &T[cur].cpu; }
int k_current(void){ return cur; }

#ifdef _WIN32
static void WINAPI trampoline(LPVOID unused){ (void)unused;
#else
static void trampoline(void){
#endif
    Thread *t=&T[cur]; fn_t f=lookup_fn(t->entry); tgen[cur]++;
    KLOG("thread %d start at %08x arg %x", cur, t->entry, t->arg);
    if(f) f(&t->cpu); else fprintf(stderr,"thread %d: unknown entry %08x\n",cur,t->entry);
    KLOG("thread %d returned", cur);
    t->st=T_DEAD;
    extern void k_schedule(void); k_schedule();
    fprintf(stderr,"dead thread resumed\n"); abort();
}
static int pick(void){
    int best=-1;
    for(int i=0;i<MAXT;i++) if(T[i].st==T_READY||T[i].st==T_RUN)
        if(best<0||T[i].prio<T[best].prio||(T[i].prio==T[best].prio&&T[i].seq<T[best].seq)) best=i;
    return best;
}
void k_schedule(void){
    int n=pick();
    if(n<0){ fprintf(stderr,"deadlock: no runnable thread\n"); exit(3); }
    if(n==cur){ T[cur].st=T_RUN; return; }
    int old=cur; if(T[old].st==T_RUN){ T[old].st=T_READY; T[old].seq=++seqc; }
    cur=n; T[n].st=T_RUN;
#ifdef _WIN32
    SwitchToFiber(T[n].ctx);
#else
    swapcontext(&T[old].ctx,&T[n].ctx);
#endif
}
static void make_ready(int id){ T[id].st=T_READY; T[id].seq=++seqc; }
static void maybe_preempt(int id){ if(T[id].prio<T[cur].prio) k_schedule(); }

/* ---- syscalls (args in a0.., result in v0) ---- */
#define A0 ((uint32_t)c->r[4])
#define A1 ((uint32_t)c->r[5])
#define RET(v) (c->r[2]=(uint64_t)(int64_t)(int32_t)(v))
void sys_CreateThread(CPU *c){
    uint32_t p=A0; int id=2; while(id<MAXT&&!(T[id].st==T_FREE||(T[id].st==T_DEAD&&id!=cur))) id++;  /* dead slots are reused, as on the PS2 */
    if(id>=MAXT){ RET(-1); return; }
    Thread *t=&T[id]; ctx_t keep=t->ctx; void *ks=t->cstack; memset(t,0,sizeof *t); t->ctx=keep; t->cstack=ks;
    t->entry=RW(p+4); t->stack=RW(p+8); t->size=RW(p+12); t->gp=RW(p+16); t->prio=(int)RW(p+20); t->st=T_DORMANT;
    KLOG("CreateThread %d entry %08x stack %08x+%x prio %d", id, t->entry, t->stack, t->size, t->prio);
    RET(id);
}
void sys_StartThread(CPU *c){
    int id=(int)A0; Thread *t=&T[id];
    if(id<=0||id>=MAXT||t->st!=T_DORMANT){ RET(-1); return; }
    t->arg=A1; memset(&t->cpu,0,sizeof t->cpu);
    t->cpu.r[4]=t->arg; t->cpu.r[28]=t->gp; t->cpu.r[29]=t->stack+t->size-16; t->cpu.r[31]=0xfffffff0u;
#ifdef _WIN32
    if(t->ctx) DeleteFiber(t->ctx);
    t->ctx=CreateFiberEx(0x10000,8<<20,FIBER_FLAG_FLOAT_SWITCH,trampoline,NULL);
#else
    if(!t->cstack) t->cstack=malloc(8<<20);
    getcontext(&t->ctx); t->ctx.uc_stack.ss_sp=t->cstack; t->ctx.uc_stack.ss_size=8<<20; t->ctx.uc_link=NULL;
    makecontext(&t->ctx,trampoline,0);
#endif
    KLOG("StartThread %d arg %x", id, t->arg);
    make_ready(id); RET(0); maybe_preempt(id);
}
void sys_DeleteThread(CPU *c){ int id=(int)A0; KLOG("DeleteThread %d",id); if(id>0&&id<MAXT&&id!=cur){ T[id].st=T_FREE; } RET(0); }
void sys_TerminateThread(CPU *c){ int id=(int)A0; KLOG("TerminateThread %d",id); if(id>0&&id<MAXT&&id!=cur) T[id].st=T_DORMANT; RET(0); }
void sys_ExitDeleteThread(CPU *c){ (void)c; KLOG("ExitDeleteThread %d",cur); T[cur].st=T_DEAD; k_schedule(); }
void sys_GetThreadId(CPU *c){ RET(cur); }
void sys_ReferThreadStatus(CPU *c){ int id=(int)A0; uint32_t p=A1;
    if(id==0) id=cur;
    if(p){ static const int map[]={0,0x10,2,1,4,0x10}; Thread *t=&T[id];
        WW(p,map[t->st]); WW(p+4,t->entry); WW(p+8,t->stack); WW(p+12,t->size); WW(p+16,t->gp);
        WW(p+20,t->prio); WW(p+24,t->prio); WW(p+28,0); WW(p+32,t->wakeups); }
    RET(id); }
void sys_SleepThread(CPU *c){
    Thread *t=&T[cur];
    if(t->wakeups>0){ t->wakeups--; RET(cur); return; }
    KLOG("SleepThread %d (ra %08x)",cur,(unsigned)c->r[31]); t->st=T_WAIT; t->sema=-1; k_schedule(); RET(cur);
}
void sys_WakeupThread(CPU *c){
    int id=(int)A0; Thread *t=&T[id];
    if(id<0||id>=MAXT){ RET(-1); return; }
    KLOG("WakeupThread %d by %d",id,cur);
    if(t->st==T_WAIT&&t->sema<0){ make_ready(id); RET(id); maybe_preempt(id); }
    else { t->wakeups++; RET(id); }
}
void sys_CreateSema(CPU *c){ uint32_t p=A0; int id=1; while(id<64&&S[id].used) id++;
    S[id].used=1; S[id].count=(int)RW(p+8); S[id].max=(int)RW(p+4); S[id].init=S[id].count;
    KLOG("CreateSema %d count %d max %d",id,S[id].count,S[id].max); RET(id); }
void sys_DeleteSema(CPU *c){ S[A0&63].used=0; RET(A0); }
void sys_SignalSema(CPU *c){ int id=(int)A0&63;
    for(int i=0;i<MAXT;i++){ if(T[i].st==T_WAIT&&T[i].sema==id){ make_ready(i); T[i].sema=-1; RET(id); maybe_preempt(i); return; } }
    S[id].count++; RET(id); }
void sys_WaitSema(CPU *c){ int id=(int)A0&63;
    if(S[id].count>0){ S[id].count--; RET(id); return; }
    KLOG("WaitSema %d by thread %d (ra %08x)",id,cur,(unsigned)c->r[31]);
#ifndef _WIN32
    if(g_ktrace){ void *bt[24]; int n=backtrace(bt,24); backtrace_symbols_fd(bt,n,2); }
#endif
    T[cur].st=T_WAIT; T[cur].sema=id; k_schedule(); RET(id); }
void sys_PollSema(CPU *c){ int id=(int)A0&63; if(S[id].count>0){ S[id].count--; RET(id);} else RET(-1); }
/* run every runnable game thread until all are waiting again (host calls this after waking them) */
void k_yield_host(void){ k_schedule(); }
void sys_ChangeThreadPriority(CPU *c){ int id=(int)A0; if(id==0) id=cur; int old=T[id].prio; T[id].prio=(int)A1;
    KLOG("ChangeThreadPriority %d -> %d", id, T[id].prio); RET(old);
    if(id==cur){ int n=pick(); if(n>=0&&n!=cur&&T[n].prio<T[cur].prio) k_schedule(); } else if(T[id].st==T_READY) maybe_preempt(id); }
void sys_SuspendThread(CPU *c){ int id=(int)A0; KLOG("SuspendThread %d",id);
    if(id>0&&id<MAXT&&(T[id].st==T_READY||T[id].st==T_RUN)){ T[id].st=T_WAIT; T[id].sema=-2; if(id==cur) k_schedule(); } RET(id); }
void sys_ResumeThread(CPU *c){ int id=(int)A0; KLOG("ResumeThread %d",id);
    if(id>0&&id<MAXT&&T[id].st==T_WAIT&&T[id].sema==-2){ make_ready(id); RET(id); maybe_preempt(id); return; } RET(id); }

/* Soft reset: throw away every game thread (host thread 1 must be the one running). */
void k_reset(void){
    for(int i=2;i<MAXT;i++){
#ifdef _WIN32
        if(T[i].ctx) DeleteFiber(T[i].ctx);
        T[i].ctx=NULL;
#endif
        void *ks=T[i].cstack; memset(&T[i],0,sizeof T[i]); T[i].cstack=ks;
    }
    ctx_t keep=T[1].ctx; memset(&T[1],0,sizeof T[1]); T[1].ctx=keep;
    memset(S,0,sizeof S); memset(tgen,0,sizeof tgen); njb=0; seqc=0; cur=1;
}
