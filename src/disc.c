#ifndef _WIN32
#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L
#endif
#include "disc.h"
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define fseek64 _fseeki64
#else
#define fseek64 fseeko
#endif
static uint32_t le32(const uint8_t *p){ return p[0]|p[1]<<8|p[2]<<16|(uint32_t)p[3]<<24; }
int disc_open(Disc *d, const char *path){ d->f=fopen(path,"rb"); return d->f!=NULL; }
void disc_close(Disc *d){ if(d->f) fclose(d->f); d->f=NULL; }
/* One region of the ISO (X_DATA.BIN) can be kept in memory: the game asks for stage, character and sound
   files at the start of each fight, and reading them from the drive there could make the game miss a refresh.
   Only one ISO is ever open, so the copy serves every Disc handle. */
static uint8_t *mem_buf; static uint64_t mem_off, mem_len;
int disc_cache(Disc *d, uint64_t off, uint64_t len){
    if(mem_buf) return 1;
    uint8_t *b=malloc(len?len:1); if(!b) return 0;
    if(fseek64(d->f,(int64_t)off,SEEK_SET)||fread(b,1,len,d->f)!=len){ free(b); return 0; }
    mem_buf=b; mem_off=off; mem_len=len; return 1;
}
uint8_t *disc_read(Disc *d, uint64_t off, uint32_t size){
    uint8_t *b=malloc(size?size:1); if(!b) return NULL;
    if(mem_buf && off>=mem_off && off+size<=mem_off+mem_len){ memcpy(b,mem_buf+(off-mem_off),size); return b; }
    if(fseek64(d->f,(int64_t)off,SEEK_SET)||fread(b,1,size,d->f)!=size){ free(b); return NULL; }
    return b;
}
int disc_find(Disc *d, const char *name, uint64_t *off, uint32_t *size){
    uint8_t *pvd=disc_read(d,16*2048,2048); if(!pvd) return 0;
    uint32_t ext=le32(pvd+156+2), len=le32(pvd+156+10); free(pvd);
    uint8_t *dir=disc_read(d,(uint64_t)ext*2048,len); if(!dir) return 0;
    size_t nl=strlen(name); int ok=0;
    for(uint32_t i=0;i<len;){
        uint8_t l=dir[i]; if(!l){ i=(i/2048+1)*2048; continue; }
        uint8_t n=dir[i+32]; const char *nm=(const char*)dir+i+33;
        if(n>=nl && !memcmp(nm,name,nl) && (n==nl||nm[nl]==';')){
            *off=(uint64_t)le32(dir+i+2)*2048; *size=le32(dir+i+10); ok=1; break;
        }
        i+=l;
    }
    free(dir); return ok;
}
int afs_entry(Disc *d, uint64_t afs_off, int idx, uint64_t *off, uint32_t *size){
    uint8_t *h=disc_read(d,afs_off,8); if(!h) return 0;
    uint32_t cnt=le32(h+4); int magic=!memcmp(h,"AFS",3); free(h);
    if(!magic||idx<0||(uint32_t)idx>=cnt) return 0;
    uint8_t *e=disc_read(d,afs_off+8+8*(uint64_t)idx,8); if(!e) return 0;
    *off=afs_off+le32(e); *size=le32(e+4); free(e); return 1;
}
size_t unlz_words(const uint8_t *src, size_t n, uint8_t *dst, size_t cap){
    size_t i=0,o=0; n&=~(size_t)1; cap&=~(size_t)1;
#define RD16(k) ((uint16_t)(src[k]|src[(k)+1]<<8))
    while(i<n){
        uint16_t fl=RD16(i); i+=2;
        for(int b=15;b>=0;b--){
            if(i>=n||o>=cap) return o;
            if(fl>>b&1){
                uint16_t w=RD16(i); i+=2; uint32_t ln=w>>11, dist=w&0x7ff;
                if(!ln){ if(i>=n) return o; ln=RD16(i); i+=2; }
                if(!dist){ if(!ln) return o; for(uint32_t k=0;k<ln&&o<cap;k++){ dst[o]=dst[o+1]=0; o+=2; } continue; }
                for(uint32_t k=0;k<ln&&o<cap;k++){
                    size_t s=o>=dist*2?o-dist*2:(size_t)-1;
                    dst[o]  = s==(size_t)-1?0:dst[s];
                    dst[o+1]= s==(size_t)-1?0:dst[s+1];
                    o+=2;
                }
            } else { dst[o]=src[i]; dst[o+1]=src[i+1]; o+=2; i+=2; }
        }
    }
#undef RD16
    return o;
}
void untile(const uint8_t *src, size_t n, uint8_t *dst, int outn){
    size_t i=0; int o=0;
    while(o<outn && i<n){
        uint8_t fl=src[i++];
        for(int b=7;b>=0&&o<outn&&i<n;b--){
            if(fl>>b&1){
                uint8_t t=src[i++]; int dist=(t>>4)+1, ln=(t&15)+2;
                for(int k=0;k<ln&&o<outn;k++){ dst[o]= o>=dist?dst[o-dist]:0; o++; }
            } else dst[o++]=src[i++];
        }
    }
    while(o<outn) dst[o++]=0;
}
