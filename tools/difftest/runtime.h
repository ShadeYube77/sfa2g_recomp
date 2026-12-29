/* Test version of runtime.h: logs every memory write (with old value) so runs can be compared and undone. */
#pragma once
#include <stdint.h>
#include <string.h>
typedef struct CPU { uint64_t r[32]; uint64_t rhi[32]; uint64_t hi, lo; uint32_t f[32]; } CPU;
extern uint8_t *g_ram; extern uint8_t g_spr[0x4000];
typedef struct { uint32_t a; uint8_t n; uint64_t old, val; } WLog;
extern WLog *g_log; extern int g_nlog, g_logcap, g_logover;
static inline uint8_t *MP(uint32_t a){ return (a>>28)==7 ? g_spr+(a&0x3fff) : g_ram+(a&0x1ffffff); }
static inline void LOGW(uint32_t a,int n,uint64_t v){ if(g_nlog<g_logcap){ WLog *l=&g_log[g_nlog++]; l->a=a; l->n=(uint8_t)n; l->old=0; memcpy(&l->old,MP(a),n); l->val=v; } else g_logover=1; }
static inline uint8_t  RB(uint32_t a){ return *MP(a); }
static inline uint16_t RH(uint32_t a){ uint16_t v; memcpy(&v,MP(a),2); return v; }
static inline uint32_t RW(uint32_t a){ uint32_t v; memcpy(&v,MP(a),4); return v; }
static inline uint64_t RD(uint32_t a){ uint64_t v; memcpy(&v,MP(a),8); return v; }
static inline void WB(uint32_t a,uint8_t v){ LOGW(a,1,v); *MP(a)=v; }
static inline void WH(uint32_t a,uint16_t v){ LOGW(a,2,v); memcpy(MP(a),&v,2); }
static inline void WW(uint32_t a,uint32_t v){ LOGW(a,4,v); memcpy(MP(a),&v,4); }
static inline void WD(uint32_t a,uint64_t v){ LOGW(a,8,v); memcpy(MP(a),&v,8); }
void call_indirect(CPU*,uint32_t);
void rt_unimpl(uint32_t pc,uint32_t w);
#define UNIMPL(pc,w) rt_unimpl(pc,w)
#define JR_LOCAL(pc,t) do{ call_indirect(cpu,t); return; }while(0)
static inline uint32_t LWL(uint32_t old,uint32_t a){ uint32_t w=RW(a&~3u); int b=a&3; return (old&(0x00ffffffu>>(b*8)))|(w<<((3-b)*8)); }
static inline uint32_t LWR(uint32_t old,uint32_t a){ uint32_t w=RW(a&~3u); int b=a&3; return (old&(0xffffff00u<<((3-b)*8)))|(w>>(b*8)); }
static inline void SWL(uint32_t a,uint32_t v){ uint32_t al=a&~3u; int b=a&3; WW(al,(RW(al)&(0xffffff00u<<(b*8)))|(v>>((3-b)*8))); }
static inline void SWR(uint32_t a,uint32_t v){ uint32_t al=a&~3u; int b=a&3; WW(al,(RW(al)&(0x00ffffffu>>((3-b)*8)))|(v<<(b*8))); }
