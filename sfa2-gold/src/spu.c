/* PS2 sound-chip effects (Gold's Cammy voices, front-end menu sounds).
   The Anthology plays these through Sony's sound banks (HD header + BD sample data, "MOMO" packs in
   X_DATA) on the IOP. The game queues commands (port, effect, key, volume, pan) with 0x147570; we take
   them there and play the samples ourselves.
   Banks per port as loaded for SFA2 Gold: port 0 = pack 345 (common), port 1 = 346 (menus),
   ports 2-4 = 344 (Cammy's voices). Ports 0/1: effect N plays sample set N; Cammy: see cammy_set(). */
#include "spu.h"
#include "disc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { int16_t *pcm; uint32_t len; int rate; } Smp;
typedef struct { uint8_t *hd; uint32_t hdlen; uint8_t *bd; uint32_t bdlen; int nset; Smp *cache; } Bank;
static Bank banks[3];                       /* 0 = pack 345, 1 = pack 346, 2 = pack 344 */
static const int port_bank[8]={0,1,2,2,2,-1,-1,-1};
static const int bank_pack[3]={345,346,344};

typedef struct { const Smp *s; double pos, step; float gl, gr; int on; } Voice;
#define NVOICE 24
static Voice vo[NVOICE];
float spu_gain=0.67f;  /* PS2 voice/menu bank, level with the (lifted) Q-Sound voices; see audio.c */

static uint32_t le32(const uint8_t *p){ return (uint32_t)p[0]|p[1]<<8|p[2]<<16|(uint32_t)p[3]<<24; }
static uint16_t le16(const uint8_t *p){ return (uint16_t)(p[0]|p[1]<<8); }

int spu_init(const char *iso){
    Disc d; if(!disc_open(&d,iso)) return 0;
    uint64_t xo; uint32_t xs; if(!disc_find(&d,"X_DATA.BIN",&xo,&xs)){ disc_close(&d); return 0; }
    for(int b=0;b<3;b++){
        uint64_t o; uint32_t s; if(!afs_entry(&d,xo,bank_pack[b],&o,&s)) continue;
        uint8_t *m=disc_read(&d,o,s); if(!m) continue;
        if(memcmp(m,"MOMO",4)||le32(m+4)<3){ free(m); continue; }
        uint32_t h0=le32(m+8), h1=le32(m+12), b0=le32(m+16), b1=le32(m+20);
        if(le32(m+4)<4) b1=s;
        if(h1<=h0||b1<=b0||b1>s){ free(m); continue; }
        Bank *k=&banks[b];
        k->hdlen=h1-h0; k->hd=malloc(k->hdlen); memcpy(k->hd,m+h0,k->hdlen);
        k->bdlen=b1-b0; k->bd=malloc(k->bdlen); memcpy(k->bd,m+b0,k->bdlen);
        free(m);
        uint32_t sset=le32(k->hd+0x28);
        k->nset = (sset+16<=k->hdlen) ? (int)le32(k->hd+sset+12)+1 : 0;
        k->cache=calloc(k->nset>0?k->nset:1,sizeof(Smp));
    }
    disc_close(&d);
    return 1;
}

/* PS-ADPCM (VAG) decode from 'off' until the end flag */
static void decode_vag(const uint8_t *bd, uint32_t bdlen, uint32_t off, Smp *out){
    static const int f0[5]={0,60,115,98,122}, f1[5]={0,0,-52,-55,-60};
    uint32_t nb=0; while(off+16*(nb+1)<=bdlen){ uint8_t fl=bd[off+16*nb+1]; nb++; if(fl&1) break; if(nb>200000) break; }
    out->pcm=malloc((size_t)nb*28*2); out->len=0;
    int s1=0,s2=0;
    for(uint32_t b=0;b<nb;b++){
        const uint8_t *p=bd+off+16*b; int sh=p[0]&15, fi=(p[0]>>4)&7; if(fi>4) fi=0; if(sh>12) sh=9;
        for(int i=0;i<28;i++){
            int n=(p[2+i/2]>>((i&1)*4))&15; if(n&8) n-=16;
            int v=((n<<12)>>sh) + ((s1*f0[fi]+s2*f1[fi]+32)>>6);
            if(v>32767) v=32767; if(v<-32768) v=-32768;
            s2=s1; s1=v; out->pcm[out->len++]=(int16_t)v;
        }
        if(p[1]&1) break;
    }
}

static const Smp *get_sample(int b, int set){
    Bank *k=&banks[b]; if(!k->hd||set<0||set>=k->nset) return NULL;
    Smp *c=&k->cache[set]; if(c->pcm) return c;
    const uint8_t *hd=k->hd; uint32_t L=k->hdlen;
    uint32_t sset=le32(hd+0x28), smpl=le32(hd+0x2c), vagi=le32(hd+0x30);
    uint32_t so=le32(hd+sset+16+4*set); if(so==0xffffffffu||sset+so+6>L) return NULL;
    const uint8_t *ss=hd+sset+so; if(ss[3]==0) return NULL;
    int sidx=le16(ss+4);
    if(smpl+16+4*sidx+4>L) return NULL;
    uint32_t mo=le32(hd+smpl+16+4*sidx); if(mo==0xffffffffu||smpl+mo+2>L) return NULL;
    int vidx=le16(hd+smpl+mo);
    if(vagi+16+4*vidx+4>L) return NULL;
    uint32_t vo_=le32(hd+vagi+16+4*vidx); if(vo_==0xffffffffu||vagi+vo_+6>L) return NULL;
    uint32_t boff=le32(hd+vagi+vo_); int rate=le16(hd+vagi+vo_+4);
    if(boff>=k->bdlen) return NULL;
    decode_vag(k->bd,k->bdlen,boff,c); c->rate=rate>0?rate:24000;
    return c;
}

/* Cammy's voice bank (344): requests 9 and up play key (request + 7) of the bank's program, whose key ranges
   start at key 12 and skip the empty set 23 (so line = request - 5, request 28 = line 24, dizzy). The low
   requests are fixed: 0 = KO, 1 = light hit, 3 = heavy hit. Matched by ear against the game (NOTES.md). */
static int cammy_set(int e){
    if(e==0) return 0; if(e==1) return 2; if(e==3) return 3;
    if(e<9) return -1;
    int key=e+7; if(key<12||key>36) return -1;
    int set=key-12; if(set>=23) set++;           /* key 35 -> set 24, key 36 -> set 25 */
    return set;
}

void spu_key_on(int port, int effect, int vol, int pan){
    if(port<0||port>7||port_bank[port]<0) return;
    int set = port_bank[port]==2 ? cammy_set(effect) : effect;
    const Smp *s=get_sample(port_bank[port],set);
    if(!s||!s->len) return;
    int v=0; for(int i=0;i<NVOICE;i++) if(!vo[i].on){ v=i; break; } else if(vo[i].pos>vo[v].pos) v=i;
    float g=(vol<0?0:vol>127?127:vol)/127.0f;
    float p=(pan<0?0:pan>127?127:pan)/127.0f;               /* 0 = left, 64 = centre, 127 = right */
    vo[v].s=s; vo[v].pos=0; vo[v].step=(double)s->rate/48000.0;
    vo[v].gl=g*(p<0.5f?1.0f:2.0f*(1.0f-p)); vo[v].gr=g*(p>0.5f?1.0f:2.0f*p); vo[v].on=1;
}

void spu_mix(float *out, int n){
    for(int k=0;k<NVOICE;k++){ Voice *v=&vo[k]; if(!v->on) continue;
        for(int i=0;i<n;i++){
            uint32_t ip=(uint32_t)v->pos; if(ip+1>=v->s->len){ v->on=0; break; }
            float t=(float)(v->pos-ip), x=v->s->pcm[ip]+(v->s->pcm[ip+1]-v->s->pcm[ip])*t;
            out[2*i]+=x*v->gl*spu_gain; out[2*i+1]+=x*v->gr*spu_gain; v->pos+=v->step;
        }
    }
}
void spu_reset(void){ memset(vo,0,sizeof vo); }
