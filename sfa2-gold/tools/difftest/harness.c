#define _GNU_SOURCE
#include "runtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <setjmp.h>
#include <sys/time.h>
uint8_t *g_ram; uint8_t g_spr[0x4000];
WLog *g_log; int g_nlog, g_logcap=1<<20, g_logover;
typedef void(*fn_t)(CPU*); fn_t lookup_fn(uint32_t); int lookup_count(void); uint32_t lookup_addr(int);
int interp_run(CPU*,uint32_t,long); extern long g_steps;
static sigjmp_buf jb; static volatile int depth;
void rt_unimpl(uint32_t pc,uint32_t w){ fprintf(stderr,"unimpl %08x %08x\n",pc,w); }
void call_indirect(CPU *c,uint32_t a){ fn_t f=lookup_fn(a); if(f){ f(c); } else if(a>=0x1f0080u&&a<0x4e5340u) fprintf(stderr,"MISSING %08x\n",a); /* outside text: no-op like interpreter */ }
static void onalarm(int s){ (void)s; siglongjmp(jb,1); }
static void undo(void){ for(int i=g_nlog-1;i>=0;i--) memcpy(MP(g_log[i].a),&g_log[i].old,g_log[i].n); }
static void init(CPU *c){ memset(c,0,sizeof *c); c->r[29]=0x01ff0000; c->r[31]=0xfffffff0u; }
static uint8_t *load(const char *p,size_t n){ FILE*f=fopen(p,"rb"); uint8_t*b=calloc(1,n); fread(b,1,n,f); fclose(f); return b; }
int main(int argc,char**argv){
    g_ram=load("../../work/ss/eeMemory.bin",0x2000000);
    uint8_t *sp=load("../../work/ss/Scratchpad.bin",0x4000); memcpy(g_spr,sp,0x4000);
    g_log=malloc(sizeof(WLog)*g_logcap); WLog *la=malloc(sizeof(WLog)*g_logcap);
    signal(SIGALRM,onalarm);
    int n=lookup_count(), ok=0, skip=0, bad=0, hang=0, first=argc>1?atoi(argv[1]):0, last=argc>2?atoi(argv[2]):n;
    setvbuf(stdout,NULL,_IONBF,0);
    for(int i=first;i<last&&i<n;i++){ struct timeval t0,t1; gettimeofday(&t0,NULL);
        uint32_t a=lookup_addr(i); CPU A,B; int na;
        init(&A); g_nlog=0; g_logover=0;
        int st=interp_run(&A,a,3000000);
        if(st||g_logover){ undo(); skip++; continue; }
        na=g_nlog; memcpy(la,g_log,sizeof(WLog)*na); undo();
        init(&B); g_nlog=0; g_logover=0;
        struct itimerval t={{0,0},{2,0}};
        if(sigsetjmp(jb,1)){ undo(); hang++; printf("HANG %08x\n",a); continue; }
        setitimer(ITIMER_REAL,&t,NULL); lookup_fn(a)(&B); struct itimerval z={{0,0},{0,0}}; setitimer(ITIMER_REAL,&z,NULL);
        int diff=0; const char *why="";
        if(g_nlog!=na){ diff=1; why="write count"; }
        else for(int k=0;k<na;k++) if(la[k].a!=g_log[k].a||la[k].n!=g_log[k].n||la[k].val!=g_log[k].val){ diff=1; why="write"; break; }
        if(!diff) for(int k=1;k<32;k++) if(A.r[k]!=B.r[k]){ diff=1; why="reg"; fprintf(stderr,"  reg %d interp=%llx recomp=%llx\n",k,(unsigned long long)A.r[k],(unsigned long long)B.r[k]); break; }
        if(!diff && (A.hi!=B.hi||A.lo!=B.lo)){ diff=1; why="hilo"; }
        undo();
        if(diff){ bad++; if(bad<=40) printf("DIFF %08x (%s) steps=%ld writes %d/%d\n",a,why,g_steps,na,g_nlog); }
        else ok++;
        gettimeofday(&t1,NULL); double ms=(t1.tv_sec-t0.tv_sec)*1e3+(t1.tv_usec-t0.tv_usec)/1e3; if(ms>200) printf("slow %08x %.0fms steps=%ld\n",a,ms,g_steps);
    }
    printf("functions %d..%d: match %d, differ %d, skipped (interp limit/unknown) %d, hang %d\n",first,last,ok,bad,skip,hang);
    return 0;
}
