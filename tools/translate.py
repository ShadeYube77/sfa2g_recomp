#!/usr/bin/env python3
"""Translate SFA2 Gold (Anthology, SLUS-21317) to C.
Translates the Gold module (zero6_usa.bin) plus the parts of the Anthology program it calls
(SLUS_213.17 main program and sub_usa.bin driver). Functions that use syscalls or PS2 hardware
registers become hand-written stubs (ext_XXXXXXXX).
Usage: translate.py zero6_usa.bin SLUS_213.17 sub_usa.bin outdir
"""
import struct, sys, os, collections, bisect
mod=open(sys.argv[1],'rb').read(); elf=open(sys.argv[2],'rb').read(); sub=open(sys.argv[3],'rb').read(); out=sys.argv[4]
# hand-made instruction patches (tools/code_patches.txt: "address new-word comment"), applied before translating
mod=bytearray(mod)
_pf=os.path.join(os.path.dirname(os.path.abspath(__file__)),'code_patches.txt')
if os.path.exists(_pf):
    for _ln in open(_pf):
        _t=_ln.split('#')[0].split()
        if len(_t)>=2: struct.pack_into('<I',mod,int(_t[0],16)-0x1f0000,int(_t[1],16))
mod=bytes(mod)
os.makedirs(out,exist_ok=True)
MOD_BASE=0x1f0000; MOD_TEXT=struct.unpack_from('<I',mod,12)[0]
MOD_LO=MOD_BASE+0x80; MOD_HI=MOD_BASE+MOD_TEXT
for _k in range(0,0x40,4):   # the last function's epilogue runs slightly past the header's text size
    if struct.unpack_from('<I',mod,MOD_TEXT+_k)[0]==0x03e00008: MOD_HI=MOD_BASE+MOD_TEXT+_k+8; break
# main program: first PT_LOAD segment; code range from the .text section header
phoff=struct.unpack_from('<I',elf,0x1c)[0]
_,eoff,eva,_,efs,_,_,_=struct.unpack_from('<8I',elf,phoff)
shoff=struct.unpack_from('<I',elf,0x20)[0]; shn=struct.unpack_from('<H',elf,0x30)[0]; shstr=struct.unpack_from('<H',elf,0x32)[0]
secs=[struct.unpack_from('<10I',elf,shoff+40*i) for i in range(shn)]
strtab=secs[shstr][4]
def secname(s): n=elf[strtab+s[0]:]; return n[:n.index(b'\0')].decode()
seg=elf[eoff:eoff+efs]
_last=max(i for i in range(0,len(seg)-4,4) if struct.unpack_from('<I',seg,i)[0]==0x03e00008)
ELF_LO,ELF_HI=eva+8,eva+_last+8   # names are stripped: code ends at the last 'jr ra'
SUB_BASE=0x1c8000; SUB_LO=SUB_BASE+0x80; SUB_HI=SUB_BASE+struct.unpack_from('<I',sub,12)[0]
IMAGES=[(MOD_BASE,mod),(eva,elf[eoff:eoff+efs]),(SUB_BASE,sub)]
def Wsafe(a):
    for b,d in IMAGES:
        if b<=a and a+4<=b+len(d): return struct.unpack_from('<I',d,a-b)[0]
    return None
def W(a):
    v=Wsafe(a); return 0 if v is None else v
def region(a):
    if MOD_LO<=a<MOD_HI: return 'mod'
    if ELF_LO<=a<ELF_HI or SUB_LO<=a<SUB_HI: return 'shell'
    return None
R=['zero','at','v0','v1','a0','a1','a2','a3','t0','t1','t2','t3','t4','t5','t6','t7','s0','s1','s2','s3','s4','s5','s6','s7','t8','t9','k0','k1','gp','sp','fp','ra']
def sx16(i): return i-0x10000 if i&0x8000 else i
def jtarget(a,w): return ((a+4)&0xf0000000)|((w&0x3ffffff)<<2)
def const_jalr(a):
    w=W(a); r=(w>>21)&31; p1=W(a-4); p2=W(a-8)
    if p1>>26==9 and (p1>>16)&31==r and p2>>26==15 and (p2>>16)&31==r: return ((p2&0xffff)<<16)+sx16(p1&0xffff)
    return None

# ---------- Gold module: function discovery ----------
entries=set([MOD_LO]); calls_out=set()
for a in range(MOD_LO,MOD_HI,4):
    w=W(a); op=w>>26; t=None
    if op==3: t=jtarget(a,w)
    if op==0 and (w&63)==9: t=const_jalr(a)
    if t is None: continue
    (entries if region(t)=='mod' else calls_out).add(t)
for a in range(MOD_LO,MOD_HI-8,4):
    if W(a)==0x03e00008:
        n=a+8
        while n<MOD_HI and W(n)==0: n+=4
        if n<MOD_HI and (W(n)>>16)==0x27bd: entries.add(n)
secondary=set()
def walk_table(t,keep):
    k=0
    while True:
        v=Wsafe(t+4*k)
        if v is None or not (keep(v) and v%4==0): break
        secondary.add(v); k+=1
for a in range(MOD_LO,MOD_HI,4):
    w=W(a)
    if w>>26==0 and (w&63)==9:
        r_=(w>>21)&31; p1=W(a-4)
        if p1>>26==35 and (p1>>16)&31==r_:
            for k in range(2,10):
                q=W(a-4*k)
                if q>>26==9:
                    h=W(a-4*k-4)
                    if h>>26==15: walk_table(((h&0xffff)<<16)+sx16(q&0xffff),lambda v: region(v)=='mod'); break
extra_path=os.path.join(os.path.dirname(os.path.abspath(sys.argv[0])),'extra_entries.txt')
if os.path.exists(extra_path):
    for l in open(extra_path):
        l=l.split('#')[0].strip()
        if l:
            v=int(l,16)
            if region(v)=='mod' and v%4==0: secondary.add(v)
            elif region(v)=='shell' and v%4==0: calls_out.add(v)

# ---------- Anthology program: functions reachable from the module ----------
shell_starts=set(calls_out)
for lo,hi in ((ELF_LO,ELF_HI),(SUB_LO,SUB_HI)):
    for a in range(lo,hi,4):
        w=W(a)
        if w>>26==3:
            t=jtarget(a,w)
            if region(t)=='shell': shell_starts.add(t)
        if w==0x03e00008:
            n=a+8
            while n<hi and W(n)==0: n+=4
            if n<hi and (W(n)>>16)==0x27bd: shell_starts.add(n)
shell_sorted=sorted(x for x in shell_starts if region(x)=='shell')
def shell_hi(a):
    i=bisect.bisect_right(shell_sorted,a)
    lim=ELF_HI if a<ELF_HI else SUB_HI
    return min(shell_sorted[i] if i<len(shell_sorted) else lim, lim)
HW_HI={0x1000,0x1001,0x1100,0x1200,0xb000,0x1f80,0xbf80,0x1c00,0xbc00}
force_hle=set()
hle_path=os.path.join(os.path.dirname(os.path.abspath(sys.argv[0])),'hle_entries.txt')
if os.path.exists(hle_path):
    for l in open(hle_path):
        l=l.split('#')[0].strip()
        if l: force_hle.add(int(l,16))
shell_fns=set(); hle=set(force_hle&set(calls_out)); stack=[t for t in calls_out]
while stack:
    a=stack.pop()
    if a in shell_fns or a in hle: continue
    if region(a)!='shell' or a in force_hle: hle.add(a); continue
    hi=shell_hi(a); bad=False; tg=[]
    for p in range(a,hi,4):
        w=W(p)
        if w==0x0000000c or (w>>26)==16 or (w>>26)==18 or (w>>26==15 and (w&0xffff) in HW_HI): bad=True; break
        if w>>26 in (2,3):
            t=jtarget(p,w)
            if not a<=t<hi: tg.append(t)
            if t in force_hle: hle.add(t)
        if w>>26==0 and (w&63)==9:
            t=const_jalr(p)
            if t: tg.append(t)
    if bad: hle.add(a); continue
    shell_fns.add(a); stack+=tg
def intext(a): return (region(a)=='mod') or (a in shell_fns)
externals=set(x for x in calls_out if not intext(x))|hle

entries=sorted(e for e in entries if region(e)=='mod')
bounds={e:(entries[i+1] if i+1<len(entries) else MOD_HI) for i,e in enumerate(entries)}
for a in shell_fns: bounds[a]=shell_hi(a)
delay=set()
for a_ in range(MOD_LO,MOD_HI,4):
    w_=W(a_); o_=w_>>26
    if o_ in (2,3,4,5,6,7,20,21,22,23) or (o_==17 and ((w_>>21)&31)==8) or (o_==1 and ((w_>>16)&31) in (0,1,2,3)) or (o_==0 and (w_&63) in (8,9)): delay.add(a_+4)
bad_sec=sorted(v for v in secondary if v in delay)
secondary-=set(bad_sec)
alts=collections.defaultdict(list)
for v in sorted(secondary):
    if v in bounds: continue
    i=bisect.bisect_right(entries,v)-1
    if i>=0: alts[entries[i]].append(v)
entries=sorted(set(entries)|shell_fns)
END=max(MOD_HI,ELF_HI,SUB_HI)

# ---------- instruction translation ----------
def mem(rs,imm): return f'(uint32_t)(r[{rs}]+({imm}))'
def emit(a,w,lines,fn_lo,fn_hi,labels):
    op=w>>26; rs=(w>>21)&31; rt=(w>>16)&31; rd=(w>>11)&31; sh=(w>>6)&31; fn=w&63
    imm=sx16(w&0xffff); uimm=w&0xffff
    def setr(reg,expr):
        if reg: lines.append(f'r[{reg}]={expr};')
    S32='(uint64_t)(int64_t)(int32_t)'
    if w==0: return
    if op==0:
        if fn==0: setr(rd,f'{S32}((uint32_t)r[{rt}]<<{sh})')
        elif fn==2: setr(rd,f'{S32}((uint32_t)r[{rt}]>>{sh})')
        elif fn==3: setr(rd,f'{S32}((int32_t)r[{rt}]>>{sh})')
        elif fn==4: setr(rd,f'{S32}((uint32_t)r[{rt}]<<(r[{rs}]&31))')
        elif fn==6: setr(rd,f'{S32}((uint32_t)r[{rt}]>>(r[{rs}]&31))')
        elif fn==7: setr(rd,f'{S32}((int32_t)r[{rt}]>>(r[{rs}]&31))')
        elif fn==10: lines.append(f'if(r[{rt}]==0) r[{rd}]=r[{rs}];') if rd else None
        elif fn==11: lines.append(f'if(r[{rt}]!=0) r[{rd}]=r[{rs}];') if rd else None
        elif fn==16: setr(rd,'cpu->hi')
        elif fn==18: setr(rd,'cpu->lo')
        elif fn==24: lines.append(f'{{int64_t p=(int64_t)(int32_t)r[{rs}]*(int32_t)r[{rt}]; cpu->lo={S32}(uint32_t)p; cpu->hi={S32}(uint32_t)(p>>32);{"r[%d]=cpu->lo;"%rd if rd else ""}}}')
        elif fn==25: lines.append(f'{{uint64_t p=(uint64_t)(uint32_t)r[{rs}]*(uint32_t)r[{rt}]; cpu->lo={S32}(uint32_t)p; cpu->hi={S32}(uint32_t)(p>>32);{"r[%d]=cpu->lo;"%rd if rd else ""}}}')
        elif fn==26: lines.append(f'if((int32_t)r[{rt}]){{cpu->lo={S32}((int32_t)r[{rs}]/(int32_t)r[{rt}]); cpu->hi={S32}((int32_t)r[{rs}]%(int32_t)r[{rt}]);}}')
        elif fn==27: lines.append(f'if((uint32_t)r[{rt}]){{cpu->lo={S32}((uint32_t)r[{rs}]/(uint32_t)r[{rt}]); cpu->hi={S32}((uint32_t)r[{rs}]%(uint32_t)r[{rt}]);}}')
        elif fn==33: setr(rd,f'{S32}((uint32_t)r[{rs}]+(uint32_t)r[{rt}])')
        elif fn==35: setr(rd,f'{S32}((uint32_t)r[{rs}]-(uint32_t)r[{rt}])')
        elif fn==36: setr(rd,f'r[{rs}]&r[{rt}]')
        elif fn==37: setr(rd,f'r[{rs}]|r[{rt}]')
        elif fn==38: setr(rd,f'r[{rs}]^r[{rt}]')
        elif fn==39: setr(rd,f'~(r[{rs}]|r[{rt}])')
        elif fn==42: setr(rd,f'(int64_t)r[{rs}]<(int64_t)r[{rt}]')
        elif fn==43: setr(rd,f'r[{rs}]<r[{rt}]')
        elif fn==45: setr(rd,f'r[{rs}]+r[{rt}]')
        elif fn==47: setr(rd,f'r[{rs}]-r[{rt}]')
        elif fn==56: setr(rd,f'r[{rt}]<<{sh}')
        elif fn==58: setr(rd,f'r[{rt}]>>{sh}')
        elif fn==59: setr(rd,f'(uint64_t)((int64_t)r[{rt}]>>{sh})')
        elif fn==60: setr(rd,f'r[{rt}]<<{sh+32}')
        elif fn==62: setr(rd,f'r[{rt}]>>{sh+32}')
        elif fn==63: setr(rd,f'(uint64_t)((int64_t)r[{rt}]>>{sh+32})')
        elif fn==15: pass  # sync
        elif fn==13: pass  # break (compiler trap) - ignored
        elif fn==20: setr(rd,f'r[{rt}]<<(r[{rs}]&63)')
        elif fn==22: setr(rd,f'r[{rt}]>>(r[{rs}]&63)')
        elif fn==23: setr(rd,f'(uint64_t)((int64_t)r[{rt}]>>(r[{rs}]&63))')
        else: lines.append(f'UNIMPL(0x{a:08x},0x{w:08x});')
        return
    if op==9: setr(rt,f'{S32}((uint32_t)r[{rs}]+{imm})')
    elif op==25: setr(rt,f'r[{rs}]+(int64_t){imm}')
    elif op==10: setr(rt,f'(int64_t)r[{rs}]<(int64_t){imm}')
    elif op==11: setr(rt,f'r[{rs}]<(uint64_t)(int64_t){imm}')
    elif op==12: setr(rt,f'r[{rs}]&0x{uimm:x}')
    elif op==13: setr(rt,f'r[{rs}]|0x{uimm:x}')
    elif op==14: setr(rt,f'r[{rs}]^0x{uimm:x}')
    elif op==15: setr(rt,f'{S32}0x{uimm<<16:x}u')
    elif op==32: setr(rt,f'(uint64_t)(int64_t)(int8_t)RB({mem(rs,imm)})')
    elif op==36: setr(rt,f'RB({mem(rs,imm)})')
    elif op==33: setr(rt,f'(uint64_t)(int64_t)(int16_t)RH({mem(rs,imm)})')
    elif op==37: setr(rt,f'RH({mem(rs,imm)})')
    elif op==35: setr(rt,f'{S32}RW({mem(rs,imm)})')
    elif op==55: setr(rt,f'RD({mem(rs,imm)})')
    elif op==30: lines.append(f'{{uint32_t ea={mem(rs,imm)}&~15u;{"r[%d]=RD(ea); cpu->rhi[%d]=RD(ea+8);"%(rt,rt) if rt else ""}}}')
    elif op==40: lines.append(f'WB({mem(rs,imm)},(uint8_t)r[{rt}]);')
    elif op==41: lines.append(f'WH({mem(rs,imm)},(uint16_t)r[{rt}]);')
    elif op==43: lines.append(f'WW({mem(rs,imm)},(uint32_t)r[{rt}]);')
    elif op==63: lines.append(f'WD({mem(rs,imm)},r[{rt}]);')
    elif op==31: lines.append(f'{{uint32_t ea={mem(rs,imm)}&~15u; WD(ea,r[{rt}]); WD(ea+8,cpu->rhi[{rt}]);}}')
    elif op==34: setr(rt,f'{S32}LWL((uint32_t)r[{rt}],{mem(rs,imm)})')
    elif op==38: setr(rt,f'{S32}LWR((uint32_t)r[{rt}],{mem(rs,imm)})')
    elif op==42: lines.append(f'SWL({mem(rs,imm)},(uint32_t)r[{rt}]);')
    elif op==46: lines.append(f'SWR({mem(rs,imm)},(uint32_t)r[{rt}]);')
    elif op==49: lines.append(f'cpu->f[{rt}]=RW({mem(rs,imm)});')
    elif op==57: lines.append(f'WW({mem(rs,imm)},cpu->f[{rt}]);')
    elif op==39: setr(rt,f'(uint64_t)RW({mem(rs,imm)})')
    elif op==47: pass  # cache
    elif op==26: setr(rt,f'LDL(r[{rt}],{mem(rs,imm)})')
    elif op==27: setr(rt,f'LDR(r[{rt}],{mem(rs,imm)})')
    elif op==44: lines.append(f'SDL({mem(rs,imm)},r[{rt}]);')
    elif op==45: lines.append(f'SDR({mem(rs,imm)},r[{rt}]);')
    elif op==17:   # COP1 (single precision subset)
        fmt=rs; ft=rt; fs_=rd; fd=sh
        if fmt==0: setr(rt,f'{S32}cpu->f[{fs_}]')
        elif fmt==4: lines.append(f'cpu->f[{fs_}]=(uint32_t)r[{rt}];')
        elif fmt==2: setr(rt,f'{S32}cpu->fcr31')
        elif fmt==6: lines.append(f'cpu->fcr31=(uint32_t)r[{rt}];')
        elif fmt==16:
            A=f'FF(cpu->f[{fs_}])'; Bv=f'FF(cpu->f[{ft}])'
            ops={0:f'FB({A}+{Bv})',1:f'FB({A}-{Bv})',2:f'FB({A}*{Bv})',3:f'FB(FDIV({A},{Bv}))',4:f'FB(sqrtf(fabsf({A})))',
                 5:f'FB(fabsf({A}))',6:f'cpu->f[{fs_}]',7:f'FB(-{A})',36:f'(uint32_t)F2I({A})',
                 40:f'FB(FMAX({A},{Bv}))',41:f'FB(FMIN({A},{Bv}))'}
            if fn in ops: lines.append(f'cpu->f[{fd}]={ops[fn]};')
            elif fn==24: lines.append(f'cpu->facc=FB({A}+{Bv});')               # adda.s
            elif fn==26: lines.append(f'cpu->facc=FB({A}*{Bv});')               # mula.s
            elif fn==28: lines.append(f'cpu->f[{fd}]=FB(FF(cpu->facc)+{A}*{Bv});')  # madd.s
            elif fn==29: lines.append(f'cpu->f[{fd}]=FB(FF(cpu->facc)-{A}*{Bv});')  # msub.s
            elif fn==48: lines.append('cpu->fcc=0;')
            elif fn==50: lines.append(f'cpu->fcc=({A}=={Bv});')
            elif fn==52: lines.append(f'cpu->fcc=({A}<{Bv});')
            elif fn==54: lines.append(f'cpu->fcc=({A}<={Bv});')
            else: lines.append(f'UNIMPL(0x{a:08x},0x{w:08x});')
        elif fmt==20 and fn==32: lines.append(f'cpu->f[{fd}]=FB((float)(int32_t)cpu->f[{fs_}]);')
        else: lines.append(f'UNIMPL(0x{a:08x},0x{w:08x});')
    elif op==28:   # MMI (PS2 128-bit) subset
        R_=lambda x: f'r[{x}]'; H_=lambda x: f'cpu->rhi[{x}]'
        def set128(lo,hi):
            if rd: lines.append(f'{{uint64_t lo_={lo},hi_={hi}; r[{rd}]=lo_; cpu->rhi[{rd}]=hi_;}}')
        if fn==9 and sh==18: set128(f'{R_(rs)}&{R_(rt)}',f'{H_(rs)}&{H_(rt)}')
        elif fn==9 and sh==19: set128(f'{R_(rs)}^{R_(rt)}',f'{H_(rs)}^{H_(rt)}')
        elif fn==9 and sh==14: set128(R_(rt),R_(rs))
        elif fn==41 and sh==14: set128(H_(rs),H_(rt))
        elif fn==41 and sh==18: set128(f'{R_(rs)}|{R_(rt)}',f'{H_(rs)}|{H_(rt)}')
        elif fn==41 and sh==19: set128(f'~({R_(rs)}|{R_(rt)})',f'~({H_(rs)}|{H_(rt)})')
        elif fn==41 and sh==27: set128(f'HREP({R_(rt)})',f'HREP({H_(rt)})')
        elif fn==8 and sh==9: set128(f'PSUBB({R_(rs)},{R_(rt)})',f'PSUBB({H_(rs)},{H_(rt)})')
        elif fn==8 and sh==1: set128(f'PSUBW({R_(rs)},{R_(rt)})',f'PSUBW({H_(rs)},{H_(rt)})')
        elif fn==40 and sh==24: set128(f'PADDUB({R_(rs)},{R_(rt)})',f'PADDUB({H_(rs)},{H_(rt)})')
        elif fn==24: lines.append(f'{{int64_t p=(int64_t)(int32_t)r[{rs}]*(int32_t)r[{rt}]; cpu->lo1={S32}(uint32_t)p; cpu->hi1={S32}(uint32_t)(p>>32);{"r[%d]=cpu->lo1;"%rd if rd else ""}}}')
        elif fn==16 and sh==0: setr(rd,'cpu->hi1')
        elif fn==18 and sh==0: setr(rd,'cpu->lo1')
        else: lines.append(f'UNIMPL(0x{a:08x},0x{w:08x});')
    else: lines.append(f'UNIMPL(0x{a:08x},0x{w:08x});')

def branch_cond(w):
    op=w>>26; rs=(w>>21)&31; rt=(w>>16)&31
    if op in (4,20): return f'r[{rs}]==r[{rt}]', op==20
    if op in (5,21): return f'r[{rs}]!=r[{rt}]', op==21
    if op in (6,22): return f'(int64_t)r[{rs}]<=0', op==22
    if op in (7,23): return f'(int64_t)r[{rs}]>0', op==23
    if op==17 and rs==8: return ('cpu->fcc' if rt&1 else '!cpu->fcc'), bool(rt&2)
    if op==1:
        k=rt
        if k in (0,2): return f'(int64_t)r[{rs}]<0', k==2
        if k in (1,3): return f'(int64_t)r[{rs}]>=0', k==3
    return None,False
def is_branch(w):
    op=w>>26
    return op in (4,5,6,7,20,21,22,23) or (op==1 and ((w>>16)&31) in (0,1,2,3)) or (op==17 and ((w>>21)&31)==8)

SETJMP=0x119f48; LONGJMP=0x119fa0   # libc setjmp/longjmp in SLUS_213.17
def call_expr(t):
    # The game uses setjmp/longjmp to abandon a 68000 routine and re-dispatch. A translated
    # longjmp must really unwind the host C stack, so pair each MIPS jmp_buf with a host one.
    if t==SETJMP: return 'f_00119f48(cpu); if(setjmp(*rt_jmpbuf((uint32_t)r[4]))){}'
    if t==LONGJMP: return 'f_00119fa0(cpu); rt_longjmp((uint32_t)r[4]);'
    if intext(t): return f'f_{t:08x}(cpu);'
    return f'ext_{t:08x}(cpu);'

unimpl=collections.Counter(); jrtables=[]
def jr_table_targets(a,lo,hi):
    # pattern: lui base / addiu base / ... addu / lw rX,0(..) / jr rX  (compiled switch)
    rx=(W(a)>>21)&31; base=None
    for k in range(1,12):
        q=W(a-4*k)
        if q>>26==9 and base is None:
            h=None
            for j in range(1,4):
                hh=W(a-4*k-4*j)
                if hh>>26==15 and (hh>>16)&31==(q>>21)&31: h=hh; break
            if h is not None: base=((h&0xffff)<<16)+sx16(q&0xffff); break
    if base is None:
        # variant: lui base / addu / lw rX,off(base) / jr rX  (offset folded into the load, e.g. libc vfprintf)
        for k in range(1,6):
            q=W(a-4*k)
            if q>>26==0x23 and (q>>16)&31==rx:
                rb=(q>>21)&31
                for j in range(1,6):
                    hh=W(a-4*k-4*j)
                    if hh>>26==15 and (hh>>16)&31==rb: base=((hh&0xffff)<<16)+sx16(q&0xffff); break
                break
    if base is None: return []
    out=[]; k=0
    while True:
        v=Wsafe(base+4*k)
        if v is None or not (lo<=v<hi and v%4==0): break
        out.append(v); k+=1
    return out
def translate_fn(lo,hi,alt=()):
    labels=set(alt)
    jrt={}
    for a_ in range(lo,hi,4):
        w_=W(a_)
        if w_>>26==0 and (w_&63)==8 and ((w_>>21)&31)!=31:
            t_=[x for x in jr_table_targets(a_,lo,hi)]
            jrt[a_]=t_; labels.update(t_)
    for a in range(lo,hi,4):
        w=W(a)
        if is_branch(w):
            t=a+4+sx16(w&0xffff)*4
            if lo<=t<hi: labels.add(t)
        if w>>26==2:
            t=((a+4)&0xf0000000)|((w&0x3ffffff)<<2)
            if lo<=t<hi: labels.add(t)
    if alt:
        L=[f'static void b_{lo:08x}(CPU *cpu,int e_){{ uint64_t *r=cpu->r; switch(e_){{']
        for k,x in enumerate(alt): L.append(f'case {k+1}: goto L_{x:08x};')
        L.append('default: break; }')
    else:
        L=[f'void f_{lo:08x}(CPU *cpu){{ uint64_t *r=cpu->r;']
    # which addresses are delay slots of the instruction stream as we walk it
    ds_slots=set(); a_=lo
    while a_<hi:
        w_=W(a_); o_=w_>>26
        if is_branch(w_) or o_ in (2,3) or (o_==0 and (w_&63) in (8,9)): ds_slots.add(a_+4); a_+=8
        else: a_+=4
    ds_labels=labels & ds_slots
    for x in ds_labels: labels.add(x+4)
    a=lo
    def ds_entry(at):
        # code for "jump straight to the delay slot at `at`": run it, then continue at at+4
        if at not in ds_labels: return ''
        t=[]; emit(at,W(at),t,lo,hi,labels)
        return f' if(0){{ L_{at:08x}:; {" ".join(t)} goto L_{at+4:08x}; }}'
    while a<hi:
        w=W(a)
        if a in labels and a not in ds_labels: L.append(f'L_{a:08x}:;')
        op=w>>26
        ds=[]; 
        if a+4<hi or True: emit(a+4,W(a+4),ds,lo,hi,labels) if a+4<END else None
        if is_branch(w):
            c,likely=branch_cond(w); t=a+4+sx16(w&0xffff)*4
            tgt=f'goto L_{t:08x};' if lo<=t<hi else f'{{{call_expr(t)} return;}}'
            if likely: L.append(f'if({c}){{ {" ".join(ds)} {tgt} }}')
            else: L.append(f'{{int c_=({c}); {" ".join(ds)} if(c_) {tgt} }}')
            L.append(ds_entry(a+4)); a+=8; continue
        if op==2:
            t=((a+4)&0xf0000000)|((w&0x3ffffff)<<2)
            L.append(' '.join(ds)); L.append(f'goto L_{t:08x};' if lo<=t<hi else f'{call_expr(t)} return;')
            L.append(ds_entry(a+4)); a+=8; continue
        if op==3:
            t=((a+4)&0xf0000000)|((w&0x3ffffff)<<2)
            L.append(' '.join(ds)); L.append(f'r[31]=0x{a+8:x}; {call_expr(t)}')
            L.append(ds_entry(a+4)); a+=8; continue
        if op==0 and (w&63)==8:
            rs=(w>>21)&31
            L.append(' '.join(ds))
            if rs==31: L.append('return;')
            else:
                cases=' '.join(f'case 0x{x:x}u: goto L_{x:08x};' for x in sorted(set(jrt.get(a,[]))))
                L.append(f'{{uint32_t t_=(uint32_t)r[{rs}]; switch(t_){{ {cases} default: JR_LOCAL(0x{a:08x},t_); }} }}'); jrtables.append((lo,a,len(jrt.get(a,[]))))
            a+=8; continue
        if op==0 and (w&63)==9:
            rs=(w>>21)&31; rd=(w>>11)&31
            L.append(f'{{uint32_t t_=(uint32_t)r[{rs}]; {" ".join(ds)} r[{rd}]=0x{a+8:x}; call_indirect(cpu,t_);}}')
            a+=8; continue
        tmp=[]; emit(a,w,tmp,lo,hi,labels); L+=tmp
        for x in tmp:
            if 'UNIMPL' in x or 'UNALIGNED' in x: unimpl[x.split('(')[0]]+=1
        a+=4
    e_=hi
    while e_-4>=lo and W(e_-4)==0: e_-=4
    # the last real instruction may itself be a delay slot: look at the word before it too
    last=W(e_-8) if e_-8>=lo else 0
    last1=W(e_-4) if e_-4>=lo else 0
    def _t(x): return (x>>26==2) or (x>>26==0 and (x&63)==8) or (x>>26==4 and ((x>>16)&31)==0 and ((x>>21)&31)==0)
    term = _t(last) or _t(last1) or e_<=lo
    if not term: L.append(f'{call_expr(hi)} return;  /* fall through */')
    L.append('}')
    if alt:
        L.append(f'void f_{lo:08x}(CPU *c){{ b_{lo:08x}(c,0); }}')
        for k,x in enumerate(alt): L.append(f'void f_{x:08x}(CPU *c){{ b_{lo:08x}(c,{k+1}); }}')
    return '\n'.join(L)

# ---------- write output ----------
H=open(f'{out}/funcs.h','w')
H.write('#pragma once\n#include "runtime.h"\n')
allfn=sorted(set(entries)|{x for v in alts.values() for x in v})
for e in allfn: H.write(f'void f_{e:08x}(CPU*);\n')
for x in sorted(externals): H.write(f'void ext_{x:08x}(CPU*);\n')
H.close()
CH=4000; n=0; part=None; written=0
for i,e in enumerate(entries):
    if i%CH==0:
        if part: part.close()
        part=open(f'{out}/funcs_{i//CH:02d}.c','w'); part.write('#include "funcs.h"\n'); n+=1
    part.write(translate_fn(e,bounds[e],tuple(alts.get(e,())))+'\n')
part.close()
D=open(f'{out}/dispatch.c','w')
D.write('#include "funcs.h"\ntypedef void(*fn_t)(CPU*);\nstatic const struct{uint32_t a; fn_t f;} tab[]={\n')
for e in allfn: D.write(f'{{0x{e:08x}u,f_{e:08x}}},\n')
D.write('};\nuint32_t lookup_addr(int i){return tab[i].a;}\nint lookup_count(void){return (int)(sizeof tab/sizeof tab[0]);}\nfn_t lookup_fn(uint32_t a){int lo=0,hi=(int)(sizeof tab/sizeof tab[0])-1; while(lo<=hi){int m=(lo+hi)/2; if(tab[m].a==a) return tab[m].f; if(tab[m].a<a) lo=m+1; else hi=m-1;} return 0;}\n')
D.close()
print('shell functions translated',len(shell_fns),'hand-written stubs',len(hle)); print('dropped delay-slot targets',len(bad_sec)); print('functions',len(entries),'alt entries',sum(len(v) for v in alts.values()),'externals',len(externals),'files',n,'local-jr',len(jrtables),'unimpl',dict(unimpl))
X=open(f'{out}/ext_stubs.c','w')
X.write('/* Functions that use syscalls or PS2 hardware: implemented by hand in the runtime. */\n#include "funcs.h"\n')
for x in sorted(externals): X.write(f'/* ext_{x:08x} */\n')
X.close()
