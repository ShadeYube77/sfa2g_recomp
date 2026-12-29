/* Q-Sound: two engines, fed the same register writes, either one can be heard (F4 / volume.txt).

   PS2:    a port of Capcom's own mixer in the PS2 Anthology (register handler 0x159530, mixer 0x159820 in
           SLUS_213.17). It renders straight to 48 kHz: 16 voices of 8-bit samples, sample-and-hold, a 33-step
           pan table, and no echo or 3D filter (the echo registers are stored but never used). Voices are
           summed in 32 bits and clipped once (the PS2 wraps on overflow), stereo follows the arcade chip.

   Arcade: the arcade board's Q-Sound DSP (DL-1425), following MAME's high-level emulation by superctr and
           Valley Bell (BSD-3-Clause, src/devices/sound/qsoundhle.cpp): per-voice dry/wet pan tables, the
           95-tap 3D filters, the output delay lines and the echo, all driven by the game's own register
           writes. The pan and filter tables live in the DSP's ROM, so this needs dl-1425.bin (from MAME's
           qsound.zip) next to the exe. It runs at the chip's 24038 Hz and is resampled to 48 kHz. */
#include "qsound.h"
#include <string.h>
#include <stdio.h>
#include <math.h>

int qsound_arcade=1;          /* wanted: arcade engine (used only when the DSP ROM is loaded) */
float qsound_arcade_gain=0.82f;  /* 0.93 matched the PS2 engine's median loudness; the 3D filter sounds fuller, so ~12% less by ear */
static int have_dsp;
static uint16_t dsp[0x1000];
static const uint8_t *rom; static uint32_t rom_mask;
long qsound_write_count;

/* ------------------------------------------------------------------------------------------------ PS2 */
typedef struct {
    uint32_t bank; int32_t addr, step, loop, end, vol, gl, gr; int on; int32_t held; uint32_t acc;
} PVoice;
static PVoice pv[16];
static const int16_t pan_tab[33]={0,45,63,78,90,101,110,119,127,135,143,150,156,163,169,175,181,
                                  186,191,197,202,207,212,217,221,226,230,235,239,243,247,251,255};
static const float RATE_K=8.03212833f;    /* 0x1A4EE0: chip rate (4.12) to a 16.16 step at 48 kHz */
static void ps2_pan(PVoice *p,int data){ int i=(data-0x10)&0x3f; if(i>32) i=32; p->gl=pan_tab[32-i]; p->gr=pan_tab[i]; }
static void ps2_reset(void){ memset(pv,0,sizeof pv); for(int i=0;i<16;i++) ps2_pan(&pv[i],0x120); }
static void ps2_write(int reg,uint16_t data){
    if(reg<0x80){
        PVoice *p=&pv[reg>>3];
        switch(reg&7){
        case 0: pv[((reg>>3)+1)&15].bank=(uint32_t)(data&0x7f)<<16; break;
        case 1: p->addr=data; break;
        case 2: p->step=(int32_t)((float)data*RATE_K); if(!data) p->on=0; break;
        case 4: p->loop=data; break;
        case 5: p->end=data; break;
        case 6: if(data){ if(!p->on){ p->on=1; p->acc=0; p->held=0; } } else p->on=0;
                p->vol=data; break;
        }
    } else if(reg<0x90) ps2_pan(&pv[reg-0x80],data);
}
static void ps2_render(int32_t *acc,int n){   /* adds into acc (stereo, 48 kHz) */
    for(int c=0;c<16;c++){
        PVoice *p=&pv[c]; if(!p->on||!rom) continue;
        int32_t gl=(p->gl*p->vol)>>8, gr=(p->gr*p->vol)>>8;
        for(int i=0;i<n;i++){
            uint32_t adv=p->acc>>16; p->acc&=0xffff;
            if(adv){
                p->addr+=(int32_t)adv;
                if(p->addr>=p->end){ if(!p->loop){ p->on=0; break; } p->addr=(p->end-p->loop)&0xffff; }
                p->held=(int8_t)rom[(p->bank+(uint32_t)p->addr)&rom_mask];
            }
            int32_t l=(p->held*gl)>>6, r=(p->held*gr)>>6;
            if(l>32767) l=32767; if(l<-32768) l=-32768;
            if(r>32767) r=32767; if(r<-32768) r=-32768;
            acc[2*i]+=l; acc[2*i+1]+=r;
            p->acc+=(uint32_t)p->step;
        }
    }
}

/* --------------------------------------------------------------------------------------------- Arcade */
enum { PAN_TAB=0x110, PAN_DRY=0, PAN_WET=98, PAN_CH=196, DELAY_BASE=0x554 };
typedef struct { uint16_t bank; int16_t addr; uint16_t phase, rate; int16_t loop, end, vol, echo; } AVoice;
typedef struct { int taps_n; int16_t taps[95]; int16_t line[95]; int pos; uint16_t table; } Fir;
typedef struct { int16_t delay, volume; int16_t line[51]; int wpos, rpos; } Dly;
static AVoice av[16];
static uint16_t a_pan[16];
static Fir a_fir[2];
static Dly a_wet[2], a_dry[2];
static int16_t e_fb, e_line[1024]; static uint16_t e_end; static int e_pos, e_len; static int32_t e_last;
static int a_delay_update;

static inline uint16_t dsp_rd(uint32_t a){ return dsp[a&0xfff]; }
static void fir_load(Fir *f){ f->taps_n=95; f->pos=0; memset(f->line,0,sizeof f->line);
    for(int i=0;i<95;i++) f->taps[i]=(int16_t)dsp_rd(f->table+i); }
static int32_t fir_apply(Fir *f,int16_t in){
    int32_t o=0; int t=0;
    for(;t<f->taps_n-1;t++){ o-=(f->taps[t]*f->line[f->pos++])<<2; if(f->pos>=f->taps_n-1) f->pos=0; }
    o-=(f->taps[t]*in)<<2;
    f->line[f->pos++]=in; if(f->pos>=f->taps_n-1) f->pos=0;
    return o;
}
static int32_t dly_apply(Dly *d,int32_t in){
    d->line[d->wpos++]=(int16_t)(in>>16); if(d->wpos>=51) d->wpos=0;
    int32_t o=d->line[d->rpos++]*d->volume; if(d->rpos>=51) d->rpos=0;
    return o;
}
static void dly_update(Dly *d){ int r=(d->wpos-d->delay)%51; d->rpos= r<0 ? r+51 : r; }
static int16_t echo_apply(int32_t in){
    if(e_pos>=e_len) e_pos=0;
    int32_t old=e_line[e_pos], last=e_last; e_last=old;
    old=(old+last)>>1;
    int32_t nw=in+((old*e_fb)<<2);
    e_line[e_pos++]=(int16_t)(nw>>16);
    if(e_pos>=e_len) e_pos=0;
    return (int16_t)old;
}
static void arc_reset(void){
    memset(av,0,sizeof av); for(int i=0;i<16;i++){ av[i].bank=0x8000; a_pan[i]=PAN_TAB+0x10; }
    memset(a_wet,0,sizeof a_wet); memset(a_dry,0,sizeof a_dry);
    a_wet[0].delay=0; a_dry[0].delay=46; a_wet[1].delay=0; a_dry[1].delay=48;       /* the chip's start-up mode */
    for(int c=0;c<2;c++){ a_wet[c].volume=a_dry[c].volume=0x3fff; }
    a_fir[0].table=0xd53+95; a_fir[1].table=0xd53+190;
    if(have_dsp){ fir_load(&a_fir[0]); fir_load(&a_fir[1]); }
    e_fb=0; memset(e_line,0,sizeof e_line); e_end=DELAY_BASE+6; e_pos=0; e_last=0;
    a_delay_update=1;
}
static void arc_write(int reg,uint16_t data){
    if(reg<0x80){
        int v=reg>>3;
        switch(reg&7){
        case 0: av[(v+1)&15].bank=data; break;                       /* bank applies to the next voice */
        case 1: av[v].addr=(int16_t)data; break;
        case 2: av[v].rate=data; break;
        case 3: av[v].phase=data; break;
        case 4: av[v].loop=(int16_t)data; break;
        case 5: av[v].end=(int16_t)data; break;
        case 6: av[v].vol=(int16_t)data; break;
        }
    }
    else if(reg<0x90) a_pan[reg-0x80]=data;
    else if(reg==0x93) e_fb=(int16_t)data;
    else if(reg>=0xba && reg<0xca) av[reg-0xba].echo=(int16_t)data;
    else if(reg==0xd9) e_end=data;
    else if(reg==0xda || reg==0xdc){ Fir *f=&a_fir[(reg-0xda)>>1]; if(f->table!=data){ f->table=data; if(have_dsp) fir_load(f); } }
    else if(reg==0xde) a_wet[0].delay=(int16_t)data;
    else if(reg==0xdf) a_dry[0].delay=(int16_t)data;
    else if(reg==0xe0) a_wet[1].delay=(int16_t)data;
    else if(reg==0xe1) a_dry[1].delay=(int16_t)data;
    else if(reg==0xe2) a_delay_update=data;
    else if(reg==0xe4) a_wet[0].volume=(int16_t)data;
    else if(reg==0xe5) a_dry[0].volume=(int16_t)data;
    else if(reg==0xe6) a_wet[1].volume=(int16_t)data;
    else if(reg==0xe7) a_dry[1].volume=(int16_t)data;
    /* 0xCA-0xD8: ADPCM voices, silent in this game (volume 0) */
}
static void arc_sample(int16_t out[2]){            /* one sample at the chip rate */
    e_len=(int16_t)(e_end-DELAY_BASE); if(e_len<1) e_len=1; if(e_len>1024) e_len=1024;
    int32_t vo[16], ein=0;
    for(int i=0;i<16;i++){
        AVoice *p=&av[i];
        int16_t s = rom ? (int16_t)(rom[(((uint32_t)(p->bank&0x7fff)<<16)|(uint16_t)p->addr)&rom_mask]<<8) : 0;
        int16_t o=(int16_t)((p->vol*s)>>14);
        ein+=(o*p->echo)<<2;
        int32_t np=p->rate+(((int32_t)p->addr<<12)|(p->phase>>4));
        if((np>>12)>=p->end) np-=((int32_t)p->loop<<12);
        if(np<-0x8000000) np=-0x8000000;
        if(np>0x7ffffff) np=0x7ffffff;
        p->addr=(int16_t)(np>>12); p->phase=(uint16_t)((np<<4)&0xffff);
        vo[i]=o;
    }
    int16_t eo=echo_apply(ein);
    for(int ch=0;ch<2;ch++){
        int32_t wet= ch==1 ? (int32_t)eo<<14 : 0;
        int32_t dry= ch==0 ? (int32_t)eo<<14 : 0;
        for(int i=0;i<16;i++){
            uint32_t pi=a_pan[i]+(uint32_t)(ch*PAN_CH);
            dry-=vo[i]*(int16_t)dsp_rd(pi+PAN_DRY);
            wet-=vo[i]*(int16_t)dsp_rd(pi+PAN_WET);
        }
        if(dry>0x1fffffff) dry=0x1fffffff;
        if(dry<-0x1fffffff) dry=-0x1fffffff;
        if(wet>0x1fffffff) wet=0x1fffffff;
        if(wet<-0x1fffffff) wet=-0x1fffffff;
        dry*=4; wet*=4;
        wet=fir_apply(&a_fir[ch],(int16_t)(wet>>16));
        int32_t o=dly_apply(&a_wet[ch],wet)+dly_apply(&a_dry[ch],dry);
        o=(o+0x2000)&~0x3fff; o>>=14;
        if(o>0x7fff) o=0x7fff;
        if(o<-0x7fff) o=-0x7fff;
        out[ch]=(int16_t)o;
        if(a_delay_update){ dly_update(&a_wet[ch]); dly_update(&a_dry[ch]); }
    }
    a_delay_update=0;
}

/* chip rate -> 48 kHz: windowed sinc, 32 taps, cut at ~10.8 kHz (the board's output filter) */
#define CHIP_RATE (60000000.0/2496.0)
#define NT 32
#define NPH 256
static float kern[NPH+1][NT];
static void kern_init(void){
    const double fc=0.45, PI=3.14159265358979323846;
    for(int p=0;p<=NPH;p++){
        double fr=(double)p/NPH, sum=0, k[NT];
        for(int t=0;t<NT;t++){
            double x=(t-(NT/2-1))-fr;
            double sn = fabs(x)<1e-9 ? 2*fc : sin(2*PI*fc*x)/(PI*x);
            double w = fabs(x)>=NT/2 ? 0 : 0.42+0.5*cos(PI*x/(NT/2))+0.08*cos(2*PI*x/(NT/2));
            k[t]=sn*w; sum+=k[t];
        }
        for(int t=0;t<NT;t++) kern[p][t]=(float)(k[t]/sum);
    }
}
static int16_t cin[2*4096]; static int chave; static double cpos;
static void arc_render(int32_t *acc,int n){        /* adds into acc (stereo, 48 kHz) */
    const double step=CHIP_RATE/48000.0;
    int need=(int)(cpos+n*step)+NT/2+2;
    while(chave<need){ arc_sample(cin+2*chave); chave++; }
    for(int i=0;i<n;i++){
        int k=(int)cpos; int ph=(int)((cpos-k)*NPH+0.5);
        const float *h=kern[ph]; const int16_t *q=cin+2*(k-(NT/2-1));
        float l=0,r=0; for(int t=0;t<NT;t++){ l+=q[2*t]*h[t]; r+=q[2*t+1]*h[t]; }
        acc[2*i]+=(int32_t)lrintf(l*qsound_arcade_gain); acc[2*i+1]+=(int32_t)lrintf(r*qsound_arcade_gain);
        cpos+=step;
    }
    int drop=(int)cpos-(NT/2-1);
    if(drop>0){ memmove(cin,cin+2*drop,(size_t)(chave-drop)*4); chave-=drop; cpos-=drop; }
}

/* ------------------------------------------------------------------------------------------------ API */
void qsound_reset(void){
    ps2_reset(); arc_reset();
    memset(cin,0,sizeof cin); chave=NT; cpos=NT/2-1;      /* filter history starts as silence */
}
void qsound_init(const uint8_t *r,uint32_t size){
    rom=r; uint32_t m=1; while(m<size) m<<=1; rom_mask=m-1;
    kern_init();
    qsound_reset();
}
int qsound_load_dsp(const char *path){
    FILE *f=fopen(path,"rb"); if(!f) return 0;
    uint8_t b[0x2000]; size_t n=fread(b,1,sizeof b,f); fclose(f);
    if(n!=sizeof b) return 0;
    uint16_t t[0x1000];
    for(int i=0;i<0x1000;i++) t[i]=(uint16_t)(b[2*i]|(b[2*i+1]<<8));
    if(t[PAN_TAB]!=0xc000) return 0;                      /* sanity check: start of the pan table */
    memcpy(dsp,t,sizeof dsp);
    have_dsp=1; fir_load(&a_fir[0]); fir_load(&a_fir[1]);
    return 1;
}
int qsound_arcade_available(void){ return have_dsp; }
void qsound_write(int reg,uint16_t data){ qsound_write_count++; ps2_write(reg,data); arc_write(reg,data); }
void qsound_render(int16_t *out,int n){
    static int32_t acc[2*4096], tmp[2*4096];
    if(n>4096) n=4096;
    /* both engines always run so switching is seamless; only one is heard */
    memset(acc,0,(size_t)n*8); memset(tmp,0,(size_t)n*8);
    int arcade = qsound_arcade && have_dsp;
    ps2_render(arcade?tmp:acc,n);
    if(have_dsp) arc_render(arcade?acc:tmp,n);
    for(int i=0;i<2*n;i++){ int32_t s=acc[i]; if(s>32767) s=32767; if(s<-32768) s=-32768; out[i]=(int16_t)s; }
}
