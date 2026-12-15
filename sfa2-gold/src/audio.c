#include "audio.h"
#include "qsound.h"
#include "adx.h"
#include "spu.h"
#include <string.h>
#include <stdio.h>
#include <math.h>

/* Balance, measured on a Cammy fight (median loudness of each source while it is sounding):
   Q-Sound voices/effects ~1000, ADX music ~3050, PS2 voice/menu bank ~4150 at unity. Tuned by ear
   against the PS2 version: arcade voices/effects lifted most, music a little under them, the PS2-side
   bank (spu_gain, spu.c) level with the arcade voices, everything ~30% louder than the first balance. */
float audio_music_gain=0.95f, audio_sfx_gain=2.1f;    /* arcade: same loudness as before the PS2-style Q-Sound mixer (which runs ~1.4x hotter) */

/* volume.txt next to the exe: "music=100", "arcade=100", "ps2=100" (percent of the defaults above),
   "arcade_sound=1" (arcade board Q-Sound with dl-1425.bin, 0 = the PS2 version's mixer). */
void audio_load_config(const char *path){
    FILE *f=fopen(path,"r"); if(!f) return;
    char line[256];
    while(fgets(line,sizeof line,f)){
        char key[64]; int pct;
        if(sscanf(line," %63[a-zA-Z0-9_] = %d",key,&pct)!=2) continue;
        if(pct<0) pct=0;
        if(pct>400) pct=400;
        float k=pct/100.0f;
        if(!strcmp(key,"music")) audio_music_gain*=k;
        else if(!strcmp(key,"arcade")) audio_sfx_gain*=k;
        else if(!strcmp(key,"ps2")) spu_gain*=k;
        else if(!strcmp(key,"arcade_sound")||!strcmp(key,"echo")) qsound_arcade = pct!=0;
    }
    fclose(f);
}

/* Look-ahead peak limiter: the output is delayed 1 ms so the gain comes down smoothly before a loud
   overlap arrives (no crackle), then recovers over ~80 ms. Anything under the threshold is untouched. */
#define LA 48
static float dl[2*LA]; static int dpos; static float rq[LA]={1}; static float lg=1.0f; static int lim_ok;
static void limit(const float *x,int16_t *out,int n){
    const float T=28000.f;
    if(!lim_ok){ for(int j=0;j<LA;j++) rq[j]=1.0f; lim_ok=1; }
    for(int i=0;i<n;i++){
        float a=fabsf(x[2*i]), b=fabsf(x[2*i+1]); if(b>a) a=b;
        rq[dpos]= a>T ? T/a : 1.0f;
        float gt=1.0f; for(int j=0;j<LA;j++) if(rq[j]<gt) gt=rq[j];
        lg += (gt-lg)*(gt<lg ? 0.15f : 0.0003f);
        float l=dl[2*dpos]*lg, r=dl[2*dpos+1]*lg;
        dl[2*dpos]=x[2*i]; dl[2*dpos+1]=x[2*i+1];
        dpos=(dpos+1)%LA;
        if(l>32767.f) l=32767.f;
        if(l<-32768.f) l=-32768.f;
        if(r>32767.f) r=32767.f;
        if(r<-32768.f) r=-32768.f;
        out[2*i]=(int16_t)l; out[2*i+1]=(int16_t)r;
    }
}

static double acc;
int audio_frame(int16_t *out, double fps){
    acc+=AUDIO_RATE/fps; int n=(int)acc; acc-=n; if(n>AUDIO_MAX_FRAMES) n=AUDIO_MAX_FRAMES;
    /* Q-Sound: rendered directly at 48 kHz (qsound.c) */
    static int16_t q[2*AUDIO_MAX_FRAMES]; qsound_render(q,n);
    static float mix[2*AUDIO_MAX_FRAMES];
    for(int i=0;i<2*n;i++) mix[i]=q[i]*audio_sfx_gain;
    /* music, already at 48 kHz */
    static float m[2*AUDIO_MAX_FRAMES]; memset(m,0,(size_t)n*8); adx_mix(m,n);
    static float e[2*AUDIO_MAX_FRAMES]; memset(e,0,(size_t)n*8); spu_mix(e,n);   /* PS2-side voices/menus */
    for(int i=0;i<2*n;i++) mix[i]+=m[i]*audio_music_gain+e[i];
    limit(mix,out,n);
    return n;
}
