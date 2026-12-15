/* Independent reference MIPS (R5900 subset) interpreter. Written separately from the translator on purpose. */
#include "runtime.h"
#include <stdio.h>
#define TEXT_LO 0x1f0080u
#define TEXT_HI (0x1f0000u+0x2f5340u)
#define RET_SENTINEL 0xfffffff0u
static inline int64_t s32(uint32_t x){ return (int32_t)x; }
static inline uint64_t SE(uint32_t x){ return (uint64_t)(int64_t)(int32_t)x; }
long g_steps;
/* returns 0 ok, 1 step limit, 2 unknown op */
int interp_run(CPU *c, uint32_t entry, long limit){
    uint64_t *r=c->r; uint32_t pc=entry, npc=entry+4;
    r[31]=RET_SENTINEL; g_steps=0;
    for(;;){
        if(pc==RET_SENTINEL) return 0;
        if(pc<TEXT_LO||pc>=TEXT_HI){ if(++g_steps>limit) return 1; if(pc==(uint32_t)r[31]) return 3; /* external routine: treated as a no-op that returns */ pc=(uint32_t)r[31]; npc=pc+4; continue; }
        if(++g_steps>limit) return 1;
        uint32_t w=RW(pc); uint32_t op=w>>26, rs=(w>>21)&31, rt=(w>>16)&31, rd=(w>>11)&31, sh=(w>>6)&31, fn=w&63;
        int32_t imm=(int16_t)(w&0xffff); uint32_t uimm=w&0xffff;
        uint32_t ea=(uint32_t)(r[rs]+(int64_t)imm);
        uint32_t nnpc=npc+4; uint64_t res=0; int wr=-1;
        switch(op){
        case 0: switch(fn){
            case 0: res=SE((uint32_t)r[rt]<<sh); wr=rd; break;
            case 2: res=SE((uint32_t)r[rt]>>sh); wr=rd; break;
            case 3: res=SE((uint32_t)((int32_t)r[rt]>>sh)); wr=rd; break;
            case 4: res=SE((uint32_t)r[rt]<<(r[rs]&31)); wr=rd; break;
            case 6: res=SE((uint32_t)r[rt]>>(r[rs]&31)); wr=rd; break;
            case 7: res=SE((uint32_t)((int32_t)r[rt]>>(r[rs]&31))); wr=rd; break;
            case 8: nnpc=(uint32_t)r[rs]; break;
            case 9: nnpc=(uint32_t)r[rs]; res=pc+8; wr=rd; break;
            case 10: if(r[rt]==0){res=r[rs]; wr=rd;} break;
            case 11: if(r[rt]!=0){res=r[rs]; wr=rd;} break;
            case 15: break;
            case 16: res=c->hi; wr=rd; break;
            case 18: res=c->lo; wr=rd; break;
            case 24: { int64_t p=(int64_t)(int32_t)r[rs]*(int32_t)r[rt]; c->lo=SE((uint32_t)p); c->hi=SE((uint32_t)((uint64_t)p>>32)); res=c->lo; wr=rd; } break;
            case 25: { uint64_t p=(uint64_t)(uint32_t)r[rs]*(uint32_t)r[rt]; c->lo=SE((uint32_t)p); c->hi=SE((uint32_t)(p>>32)); res=c->lo; wr=rd; } break;
            case 26: if((int32_t)r[rt]){ c->lo=SE((uint32_t)((int32_t)r[rs]/(int32_t)r[rt])); c->hi=SE((uint32_t)((int32_t)r[rs]%(int32_t)r[rt])); } break;
            case 27: if((uint32_t)r[rt]){ c->lo=SE((uint32_t)r[rs]/(uint32_t)r[rt]); c->hi=SE((uint32_t)r[rs]%(uint32_t)r[rt]); } break;
            case 33: res=SE((uint32_t)(r[rs]+r[rt])); wr=rd; break;
            case 35: res=SE((uint32_t)(r[rs]-r[rt])); wr=rd; break;
            case 36: res=r[rs]&r[rt]; wr=rd; break;
            case 37: res=r[rs]|r[rt]; wr=rd; break;
            case 38: res=r[rs]^r[rt]; wr=rd; break;
            case 39: res=~(r[rs]|r[rt]); wr=rd; break;
            case 42: res=(int64_t)r[rs]<(int64_t)r[rt]; wr=rd; break;
            case 43: res=r[rs]<r[rt]; wr=rd; break;
            case 45: res=r[rs]+r[rt]; wr=rd; break;
            case 47: res=r[rs]-r[rt]; wr=rd; break;
            case 56: res=r[rt]<<sh; wr=rd; break;
            case 58: res=r[rt]>>sh; wr=rd; break;
            case 59: res=(uint64_t)((int64_t)r[rt]>>sh); wr=rd; break;
            case 60: res=r[rt]<<(sh+32); wr=rd; break;
            case 62: res=r[rt]>>(sh+32); wr=rd; break;
            case 63: res=(uint64_t)((int64_t)r[rt]>>(sh+32)); wr=rd; break;
            default: fprintf(stderr,"interp: special %d at %08x\n",fn,pc); return 2; } break;
        case 1: { int64_t v=(int64_t)r[rs]; int take = (rt==0||rt==2)? v<0 : (rt==1||rt==3)? v>=0 : -1;
                  if(take<0){ fprintf(stderr,"interp: regimm %d\n",rt); return 2; }
                  if(take) nnpc=npc+(imm<<2);
                  else if(rt>=2){ pc=npc+4; npc=pc+4; continue; } } break; /* likely: skip delay slot */
        case 2: nnpc=(pc&0xf0000000u)|((w&0x3ffffff)<<2); break;
        case 3: nnpc=(pc&0xf0000000u)|((w&0x3ffffff)<<2); r[31]=pc+8; break;
        case 4: case 5: case 6: case 7: case 20: case 21: {
            int take = op==4||op==20 ? r[rs]==r[rt] : op==5||op==21 ? r[rs]!=r[rt] : op==6 ? (int64_t)r[rs]<=0 : (int64_t)r[rs]>0;
            if(take) nnpc=npc+(imm<<2);
            else if(op>=20){ pc=npc+4; npc=pc+4; continue; } } break;
        case 8: case 9: res=SE((uint32_t)(r[rs]+imm)); wr=rt; break;
        case 10: res=(int64_t)r[rs]<(int64_t)imm; wr=rt; break;
        case 11: res=r[rs]<(uint64_t)(int64_t)imm; wr=rt; break;
        case 12: res=r[rs]&uimm; wr=rt; break;
        case 13: res=r[rs]|uimm; wr=rt; break;
        case 14: res=r[rs]^uimm; wr=rt; break;
        case 15: res=SE(uimm<<16); wr=rt; break;
        case 24: case 25: res=r[rs]+(int64_t)imm; wr=rt; break;
        case 30: if(rt){ r[rt]=RD(ea&~15u); c->rhi[rt]=RD((ea&~15u)+8);} break;
        case 31: WD(ea&~15u,r[rt]); WD((ea&~15u)+8,c->rhi[rt]); break;
        case 32: res=(uint64_t)(int64_t)(int8_t)RB(ea); wr=rt; break;
        case 33: res=(uint64_t)(int64_t)(int16_t)RH(ea); wr=rt; break;
        case 34: { uint32_t w0=RW(ea&~3u); int b=ea&3; uint32_t o=(uint32_t)r[rt]; uint32_t v=b==3?w0:((o&(0xffffffffu>>((b+1)*8)))|(w0<<((3-b)*8))); res=SE(v); wr=rt; } break;
        case 35: res=SE(RW(ea)); wr=rt; break;
        case 36: res=RB(ea); wr=rt; break;
        case 37: res=RH(ea); wr=rt; break;
        case 38: { uint32_t w0=RW(ea&~3u); int b=ea&3; uint32_t o=(uint32_t)r[rt]; uint32_t v=b==0?w0:((o&~(0xffffffffu>>(b*8)))|(w0>>(b*8))); res=SE(v); wr=rt; } break;
        case 40: WB(ea,(uint8_t)r[rt]); break;
        case 41: WH(ea,(uint16_t)r[rt]); break;
        case 42: { uint32_t al=ea&~3u; int b=ea&3; uint32_t m=RW(al), v=(uint32_t)r[rt]; uint32_t nv = b==3? v : ((m&~(0xffffffffu>>((3-b)*8)))|(v>>((3-b)*8))); WW(al,nv);} break;
        case 43: WW(ea,(uint32_t)r[rt]); break;
        case 46: { uint32_t al=ea&~3u; int b=ea&3; uint32_t m=RW(al), v=(uint32_t)r[rt]; uint32_t nv = b==0? v : ((m&((1u<<(b*8))-1))|(v<<(b*8))); WW(al,nv);} break;
        case 49: c->f[rt]=RW(ea); break;
        case 55: res=RD(ea); wr=rt; break;
        case 57: WW(ea,c->f[rt]); break;
        case 63: WD(ea,r[rt]); break;
        default: fprintf(stderr,"interp: op %d at %08x\n",op,pc); return 2;
        }
        if(wr>0) r[wr]=res;
        pc=npc; npc=nnpc;
    }
}
