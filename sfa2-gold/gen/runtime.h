#pragma once
#include <stdint.h>
#include <setjmp.h>
#include <string.h>
#include <math.h>
typedef struct CPU { uint64_t r[32]; uint64_t rhi[32]; uint64_t hi, lo, hi1, lo1; uint32_t f[32]; uint32_t facc, fcr31; int fcc; } CPU;
extern uint8_t *g_ram;      /* 32 MB EE RAM image */
extern uint8_t  g_spr[0x4000]; /* scratchpad at 0x70000000 */
static inline uint8_t *MP(uint32_t a){ return (a>>28)==7 ? g_spr+(a&0x3fff) : g_ram+(a&0x1ffffff); }
static inline uint8_t  RB(uint32_t a){ return *MP(a); }
static inline uint16_t RH(uint32_t a){ uint16_t v; memcpy(&v,MP(a),2); return v; }
static inline uint32_t RW(uint32_t a){ uint32_t v; memcpy(&v,MP(a),4); return v; }
static inline uint64_t RD(uint32_t a){ uint64_t v; memcpy(&v,MP(a),8); return v; }
static inline void WB(uint32_t a,uint8_t v){ *MP(a)=v; }
static inline void WH(uint32_t a,uint16_t v){ memcpy(MP(a),&v,2); }
static inline void WW(uint32_t a,uint32_t v){ memcpy(MP(a),&v,4); }
static inline void WD(uint32_t a,uint64_t v){ memcpy(MP(a),&v,8); }
void call_indirect(CPU*,uint32_t);
void rt_unimpl(uint32_t pc,uint32_t w);
#define UNIMPL(pc,w) rt_unimpl(pc,w)
#define UNALIGNED_OR_FPU(pc,w) rt_unimpl(pc,w)
#define JR_LOCAL(pc,t) do{ call_indirect(cpu,t); return; }while(0)

/* little-endian MIPS LWL/LWR/SWL/SWR, b = address & 3 */
static inline uint32_t LWL(uint32_t old,uint32_t a){ uint32_t w=RW(a&~3u); int b=a&3; return (old&(0x00ffffffu>>(b*8)))|(w<<((3-b)*8)); }
static inline uint32_t LWR(uint32_t old,uint32_t a){ uint32_t w=RW(a&~3u); int b=a&3; return (old&(0xffffff00u<<((3-b)*8)))|(w>>(b*8)); }
static inline void SWL(uint32_t a,uint32_t v){ uint32_t al=a&~3u; int b=a&3; WW(al,(RW(al)&(0xffffff00u<<(b*8)))|(v>>((3-b)*8))); }
static inline void SWR(uint32_t a,uint32_t v){ uint32_t al=a&~3u; int b=a&3; WW(al,(RW(al)&(0x00ffffffu>>((3-b)*8)))|(v<<(b*8))); }

/* 64-bit unaligned (LDL/LDR/SDL/SDR), b = address & 7 */
static inline uint64_t LDL(uint64_t old,uint32_t a){ uint64_t m=RD(a&~7u); int b=a&7; return (old&(0x00ffffffffffffffull>>(b*8)))|(m<<((7-b)*8)); }
static inline uint64_t LDR(uint64_t old,uint32_t a){ uint64_t m=RD(a&~7u); int b=a&7; return (old&(0xffffffffffffff00ull<<((7-b)*8)))|(m>>(b*8)); }
static inline void SDL(uint32_t a,uint64_t v){ uint32_t al=a&~7u; int b=a&7; WD(al,(RD(al)&(0xffffffffffffff00ull<<(b*8)))|(v>>((7-b)*8))); }
static inline void SDR(uint32_t a,uint64_t v){ uint32_t al=a&~7u; int b=a&7; WD(al,(RD(al)&(0x00ffffffffffffffull>>((7-b)*8)))|(v<<(b*8))); }
/* float bit helpers (PS2 FPU has no NaN/Inf; clamp like hardware) */
static inline float FF(uint32_t b){ float f; memcpy(&f,&b,4); return f; }
static inline uint32_t FB(float f){ uint32_t b; memcpy(&b,&f,4); if(((b>>23)&0xff)==0xff) b=(b&0x80000000u)|0x7f7fffffu; if(((b>>23)&0xff)==0) b&=0x80000000u; return b; }
static inline float FDIV(float a,float b){ if(b==0.0f) return (a<0)!=(signbit(b)!=0) ? -3.4028235e38f : 3.4028235e38f; return a/b; }
static inline float FMAX(float a,float b){ return a>b?a:b; }
static inline float FMIN(float a,float b){ return a<b?a:b; }
static inline int32_t F2I(float f){ if(f>=2147483520.0f) return 0x7fffffff; if(f<=-2147483648.0f) return (int32_t)0x80000000; return (int32_t)f; }
/* MMI helpers on 64-bit halves */
static inline uint64_t HREP(uint64_t x){ uint64_t h=x&0xffff; return h|(h<<16)|(h<<32)|(h<<48); }
static inline uint64_t PSUBB(uint64_t a,uint64_t b){ uint64_t r=0; for(int i=0;i<8;i++) r|=(uint64_t)(uint8_t)((a>>(8*i))-(b>>(8*i)))<<(8*i); return r; }
static inline uint64_t PSUBW(uint64_t a,uint64_t b){ return (uint64_t)(uint32_t)(a-b) | ((uint64_t)(uint32_t)((a>>32)-(b>>32))<<32); }
static inline uint64_t PADDUB(uint64_t a,uint64_t b){ uint64_t r=0; for(int i=0;i<8;i++){ unsigned s=((a>>(8*i))&0xff)+((b>>(8*i))&0xff); if(s>255) s=255; r|=(uint64_t)s<<(8*i);} return r; }
jmp_buf *rt_jmpbuf(uint32_t addr);
void rt_longjmp(uint32_t addr);
