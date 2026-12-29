/* Arranged music: CRI ADX streams from Y_DATA.BIN, played in place of the game's ADX library.
   The game asks for music with ADXT_StartAfs(handle, partition 1 = Y_DATA, file index); we decode
   that file to PCM (48 kHz) and mix it with the Q-Sound output. */
#include "adx.h"
#include "disc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static Disc ydisc; static uint64_t y_off; static int y_ok;

typedef struct {
    uint32_t handle;      /* game's ADXT handle (address), 0 = free slot */
    int fid;              /* Y_DATA index loaded (or being loaded) */
    int16_t *pcm;         /* decoded so far, interleaved stereo */
    uint32_t nsmp, dec, pos;   /* total / decoded / play position, in sample frames */
    int loop; uint32_t lstart, lend;
    int playing, paused;
    float gain;
    /* decoder state (decoding runs a little ahead of playback, so starting a track never stalls) */
    uint64_t fpos, fend; int ch, c1, c2, h1[2], h2[2];
} Stream;
#define NSTREAM 4
#define AHEAD 48000            /* decode this many samples ahead of playback */
static Stream S[NSTREAM];

int adx_init(const char *iso){
    if(!disc_open(&ydisc,iso)) return 0;
    uint32_t ys; y_ok=disc_find(&ydisc,"Y_DATA.BIN",&y_off,&ys);
    if(!y_ok) fprintf(stderr,"adx: Y_DATA.BIN not found, no arranged music\n");
    return y_ok;
}

static uint32_t be32(const uint8_t *p){ return (uint32_t)p[0]<<24|p[1]<<16|p[2]<<8|p[3]; }
static uint16_t be16(const uint8_t *p){ return (uint16_t)(p[0]<<8|p[1]); }

/* Parse the header of a standard (type 3) ADX file and set up streaming decode. */
static int open_track(const uint8_t *f, uint32_t avail, uint64_t foff, uint32_t size, Stream *s){
    if(avail<0x40 || be16(f)!=0x8000) return 0;
    uint32_t data=be16(f+2)+4; if(data>avail) return 0;
    int enc=f[4], bs=f[5], bits=f[6], ch=f[7]; uint32_t rate=be32(f+8), total=be32(f+12);
    int hp=be16(f+16), ver=f[0x12];
    if(enc!=3 || bits!=4 || bs!=18 || (ch!=1&&ch!=2) || f[0x13]!=0){ fprintf(stderr,"adx: unsupported file (enc %d bits %d bs %d ch %d flags %d)\n",enc,bits,bs,ch,f[0x13]); return 0; }
    if(rate!=48000) fprintf(stderr,"adx: rate %u (expected 48000)\n",rate);
    s->loop=0;
    if(ver==4 && data>=0x38 && be32(f+0x24)){ s->loop=1; s->lstart=be32(f+0x28); s->lend=be32(f+0x30); }
    else if(ver==3 && data>=0x2c && be32(f+0x18)){ s->loop=1; s->lstart=be32(f+0x1c); s->lend=be32(f+0x24); }
    /* fixed predictor from the high-pass cutoff, as in CRI's encoder */
    double a=sqrt(2.0)-cos(2.0*3.14159265358979323846*hp/rate), b=sqrt(2.0)-1.0, c=(a-sqrt((a+b)*(a-b)))/b;
    s->c1=(int)floor(c*2.0*4096.0); s->c2=(int)floor(-(c*c)*4096.0);
    free(s->pcm); s->pcm=(int16_t*)malloc((size_t)total*4); if(!s->pcm) return 0;
    s->nsmp=total; s->dec=0; s->ch=ch; s->h1[0]=s->h1[1]=s->h2[0]=s->h2[1]=0;
    s->fpos=foff+data; s->fend=foff+size;
    if(s->loop && (s->lend>total || s->lstart>=s->lend)) s->loop=0;
    return 1;
}

/* Decode until at least 'want' sample frames are available (reads the disc in small pieces). */
static void decode_to(Stream *s, uint32_t want){
    if(want>s->nsmp) want=s->nsmp;
    while(s->dec<want){
        uint32_t frames=(want-s->dec+31)/32; if(frames>2048) frames=2048;      /* up to 64K samples per read */
        uint32_t fb=18u*s->ch, bytes=frames*fb;
        if(s->fpos+bytes>s->fend) bytes=(uint32_t)((s->fend-s->fpos)/fb*fb);
        if(!bytes){ s->nsmp=s->dec; break; }
        uint8_t *buf=disc_read(&ydisc,s->fpos,bytes); if(!buf){ s->nsmp=s->dec; break; }
        s->fpos+=bytes;
        for(const uint8_t *p=buf; p<buf+bytes && s->dec<s->nsmp; p+=fb){
            for(int k=0;k<s->ch;k++){
                const uint8_t *blk=p+18*k;
                if(be16(blk)&0x8000){ s->nsmp=s->dec; break; }                 /* end-of-stream marker */
                int scale=be16(blk)&0x1fff;
                for(int i=0;i<32 && s->dec+i<s->nsmp;i++){
                    int nib=(blk[2+i/2]>>((i&1)?0:4))&15; if(nib&8) nib-=16;
                    int v=nib*scale+((s->c1*s->h1[k]+s->c2*s->h2[k])>>12);
                    if(v>32767) v=32767; if(v<-32768) v=-32768;
                    s->h2[k]=s->h1[k]; s->h1[k]=v;
                    s->pcm[2*(s->dec+i)+k]=(int16_t)v; if(s->ch==1) s->pcm[2*(s->dec+i)+1]=(int16_t)v;
                }
            }
            if(s->dec<s->nsmp) s->dec = s->dec+32<s->nsmp ? s->dec+32 : s->nsmp;
        }
        free(buf);
    }
}

static Stream *find(uint32_t h, int create){
    for(int i=0;i<NSTREAM;i++) if(S[i].handle==h) return &S[i];
    if(!create) return NULL;
    for(int i=0;i<NSTREAM;i++) if(!S[i].handle){ S[i].handle=h; S[i].gain=1.0f; S[i].fid=-1; return &S[i]; }
    return NULL;
}

void adx_start(uint32_t h, int fid){
    Stream *s=find(h,1); if(!s||!y_ok) return;
    if(s->fid!=fid){
        uint64_t o; uint32_t sz;
        if(!afs_entry(&ydisc,y_off,fid,&o,&sz)){ fprintf(stderr,"adx: no Y_DATA entry %d\n",fid); s->playing=0; return; }
        uint32_t hn=sz<4096?sz:4096; uint8_t *hd=disc_read(&ydisc,o,hn); if(!hd){ s->playing=0; return; }
        s->fid=-1; int ok=open_track(hd,hn,o,sz,s); free(hd);
        if(!ok){ s->playing=0; return; }
        s->fid=fid;
    }
    decode_to(s,AHEAD/4);                     /* a quarter second now, the rest while it plays */
    s->pos=0; s->playing=1; s->paused=0;
    fprintf(stderr,"adx: play Y_DATA %d on handle %08x (%u samples%s)\n",fid,h,s->nsmp,s->loop?", looped":"");
}
void adx_stop(uint32_t h){ Stream *s=find(h,0); if(s){ s->playing=0; } }
void adx_pause(uint32_t h,int on){ Stream *s=find(h,0); if(s) s->paused=on; }
void adx_set_vol(uint32_t h,int vol){   /* 0.1 dB units, 0 = full */
    Stream *s=find(h,1); if(!s) return;
    if(vol<-960) vol=-960; if(vol>0) vol=0;
    s->gain = vol<=-960 ? 0.0f : powf(10.0f,(float)vol/200.0f);
}

void adx_mix(float *out, int n){
    for(int k=0;k<NSTREAM;k++){
        Stream *s=&S[k]; if(!s->pcm) continue;
        if(s->dec<s->nsmp && s->fid>=0) decode_to(s,(s->playing?s->pos:0)+AHEAD);   /* keep ~1 s decoded ahead */
        if(!s->playing||s->paused||s->gain<=0.0f) continue;
        for(int i=0;i<n;i++){
            if(s->loop && s->pos>=s->lend) s->pos=s->lstart;
            if(s->pos>=s->nsmp){ s->playing=0; break; }
            if(s->pos>=s->dec) break;                /* decoder behind (should not happen) */
            out[2*i]  +=s->pcm[2*s->pos]  *s->gain;
            out[2*i+1]+=s->pcm[2*s->pos+1]*s->gain;
            s->pos++;
        }
    }
}
void adx_reset(void){ for(int i=0;i<NSTREAM;i++){ S[i].playing=0; S[i].paused=0; S[i].gain=1.0f; S[i].handle=0; } }
