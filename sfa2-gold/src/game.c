#include "game.h"
#include "../gen/runtime.h"
#include "disc.h"
#include "qsound.h"
#include "adx.h"
#include "video.h"
#include "overlay.h"
#include "spu.h"
int game_quit_requested;
void game_reset(void); static void settings_tick(void); static void settings_reload(void);
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
uint8_t *g_ram; uint8_t g_spr[0x4000];
static uint8_t *boot_ram, boot_spr[0x4000];
typedef void(*fn_t)(CPU*); fn_t lookup_fn(uint32_t);
void k_init(int); CPU *k_cpu(void); int k_current(void);
static int unknown_calls=0;
void rt_unimpl(uint32_t pc,uint32_t w){ fprintf(stderr,"unimplemented %08x at %08x\n",w,pc); }
void call_indirect(CPU *c,uint32_t a){
    fn_t f=lookup_fn(a);
    if(f){ f(c); return; }
    if(unknown_calls++<50){ fprintf(stderr,"UNKNOWN CALL TARGET %08x (thread %d, ra %08x) - please report\n",a,k_current(),(unsigned)c->r[31]);
        if((uint32_t)c->r[31]==0x2e27e8){ uint32_t a6; memcpy(&a6,g_spr+0x1118,4); fprintf(stderr,"   A6=%08x byte[A6+520]=%d  A6 struct: ",a6,(int8_t)g_ram[(a6+520)&0x1ffffff]);
            for(int i=0;i<16;i++) fprintf(stderr,"%02x ",g_ram[(a6+512+i)&0x1ffffff]); fprintf(stderr,"\n"); } }
}
static int afs_raw(Disc *d,uint64_t xo,int idx,uint32_t addr){ uint64_t o; uint32_t s; if(!afs_entry(d,xo,idx,&o,&s)) return 0; uint8_t*b=disc_read(d,o,s); if(!b) return 0; memcpy(g_ram+addr,b,s); free(b); return 1; }
static size_t afs_lz(Disc *d,uint64_t xo,int idx,uint32_t addr,size_t cap){ uint64_t o; uint32_t s; if(!afs_entry(d,xo,idx,&o,&s)) return 0; uint8_t*b=disc_read(d,o,s); if(!b) return 0; size_t n=unlz_words(b,s,g_ram+addr,cap); free(b); return n; }
void boot_state_apply(void);
int game_load(const char *iso,char *err,int el){
    g_ram=calloc(1,0x2000000); if(!g_ram){ snprintf(err,el,"out of memory"); return 0; }
    Disc d; if(!disc_open(&d,iso)){ snprintf(err,el,"Could not open the ISO:\n%s",iso); return 0; }
    uint64_t eo; uint32_t es; if(!disc_find(&d,"SLUS_213.17",&eo,&es)){ snprintf(err,el,"SLUS_213.17 not found - is this the USA Anthology ISO?"); return 0; }
    uint8_t *elf=disc_read(&d,eo,es); uint32_t phoff,off,va,fs; memcpy(&phoff,elf+0x1c,4);
    memcpy(&off,elf+phoff+4,4); memcpy(&va,elf+phoff+8,4); memcpy(&fs,elf+phoff+16,4);
    memcpy(g_ram+va,elf+off,fs); free(elf);
    uint64_t xo; uint32_t xs; if(!disc_find(&d,"X_DATA.BIN",&xo,&xs)){ snprintf(err,el,"X_DATA.BIN not found"); return 0; }
    disc_cache(&d,xo,xs);                               /* X_DATA in memory: no drive reads mid-game */
    afs_lz(&d,xo,203,0x1c8000,0x40000);                 /* Anthology driver (sub_usa.bin) */
    /* The Anthology's menu font (SYSDATA.BIZ) and button icons (X_DATA 193), used by the option and pause menus */
    { uint64_t so; uint32_t ss; if(!disc_find(&d,"SYSDATA.BIZ",&so,&ss)){ snprintf(err,el,"SYSDATA.BIZ not found"); return 0; }
      uint8_t *sb=disc_read(&d,so,ss); size_t fn=unlz_words(sb,ss,g_ram+0x1a51000,0xbea00); free(sb);
      if(fn!=0xbea00){ snprintf(err,el,"SYSDATA.BIZ did not unpack as expected"); return 0; } }
    afs_lz(&d,xo,193,0x1b9a000,0x2d0c0);
    /* The Anthology start-up state the game expects (normally set up by the Anthology menu program):
       boot_state.c (see NOTES.md). */
    boot_state_apply();
    size_t mn=afs_lz(&d,xo,526,0x1f0000,0x600000);      /* Gold module */
    if(mn!=0x592b80){ snprintf(err,el,"Gold module did not decompress as expected (%u bytes)",(unsigned)mn); return 0; }
    memset(g_ram+0x1f0000+mn,0,0xb00);
    afs_raw(&d,xo,527,0x904000); afs_lz(&d,xo,529,0xce5800,0x400000);
    afs_raw(&d,xo,530,0x1065800); afs_raw(&d,xo,531,0x121ac00); afs_raw(&d,xo,535,0x1391800);
    /* Gold's sound files are X_DATA 250 (Z80 program) and 251 (Q-Sound samples). 532/533 belong to another game. */
    afs_raw(&d,xo,250,0x140cc00); afs_raw(&d,xo,251,0x145cc00);
    { uint64_t o; uint32_t s; afs_entry(&d,xo,251,&o,&s); static uint8_t *qrom; qrom=disc_read(&d,o,s); qsound_init(qrom,s); }
    adx_init(iso);                                      /* arranged music from Y_DATA.BIN */
    spu_init(iso);                                      /* PS2 sound-chip effects (Cammy, menus) */
    disc_close(&d);
    /* snapshot of the freshly loaded machine, for soft reset */
    boot_ram=malloc(0x2000000); if(boot_ram) memcpy(boot_ram,g_ram,0x2000000); memcpy(boot_spr,g_spr,sizeof boot_spr);
    return 1;
}
static void call(uint32_t a){ CPU *c=k_cpu(); c->r[31]=0xfffffff0u; fn_t f=lookup_fn(a); if(f) f(c); }
void game_boot(void){
    uint32_t sh; int prio; memcpy(&sh,g_ram+0x19e448,4); memcpy(&prio,g_ram+(sh&0x1ffffff)+668,4);
    k_init(prio);
    CPU *c=k_cpu(); c->r[28]=0x193670; c->r[29]=0x1fff000;
    call(0x4e4960);   /* sound init */
    call(0x1f4f50);   /* game init  */
}
/* Pad words in the Anthology's format: PS2 pad bits with the two bytes swapped, 1 = pressed. */
void game_frame(uint16_t pad1,uint16_t pad2){
    uint32_t st; memcpy(&st,g_ram+0x19e440,4);
    g_ram[(st&0x1ffffff)+36]=1;                       /* input enabled */
    { uint32_t sh; memcpy(&sh,g_ram+0x19e448,4); memset(g_ram+(sh&0x1ffffff)+1208,0,4); }  /* shell clears the menu draw callback each frame (0x1CB54C); open menus re-register it */
    /* PS2 pad structs (92 bytes each at 0x19E6A0), filled the way the shell's pad routine (0x14B940) does:
       +8 held, +10..+14 previous frames, +16 newly pressed, +20 auto-repeat (+22 counter). The menus use these. */
    uint16_t pads[2]={pad1,pad2};
    for(int i=0;i<2;i++){ uint8_t *p=g_ram+0x19e6a0+92*i; uint16_t h[4]; memcpy(h,p+8,8);
        uint16_t prev=h[0]; h[3]=h[2]; h[2]=h[1]; h[1]=h[0]; h[0]=pads[i]; memcpy(p+8,h,8);
        uint16_t edge=(uint16_t)(pads[i]&~prev); memcpy(p+16,&edge,2);
        int16_t cnt; memcpy(&cnt,p+22,2); uint16_t rep=0;
        if(pads[i]==prev){ if(--cnt<=0){ cnt=10; rep=pads[i]; } } else cnt=30;
        memcpy(p+20,&rep,2); memcpy(p+22,&cnt,2); }
    call(0x4a51a0);   /* vblank: reads the pads into the arcade input ports */
    call(0x1ffa10);   /* run the 68000 tasks for one frame */
    video_pipeline_frame();
    call(0x4e4d70); call(0x4e4a80);
    /* front-end menus: the shell calls the game's registered draw callback while rendering (0x14A370) */
    overlay_begin(); { uint32_t sh; memcpy(&sh,g_ram+0x19e448,4); uint32_t cb; memcpy(&cb,g_ram+(sh&0x1ffffff)+1208,4); if(cb) call(cb); }
    /* shell overlay flag (0x1CA340): 2 = darken the game picture behind the menu (black, PS2 alpha 0x60) */
    { uint8_t *f=g_ram+(st&0x1ffffff)+43; if((*f&0x7f)==2) overlay_dim(0xc0); if(*f&0x80) *f=0; }
    /* "quit to the collection menu" (pause > Quit > Yes, or Start+Select in game) sets shell byte 29; the real
       shell then leaves the game. There is no collection menu here, so the game starts again at its title
       screen. EXIT on the title screen's mode menu closes the program instead (below). */
    /* shell byte 35: memory-card request from the option menu's SAVE/LOAD (2 = save, 1 = load); the
       collection's card code would run it and clear the byte. Served from the settings file instead. */
    { uint8_t *rq=g_ram+(st&0x1ffffff)+35; if(*rq){ fprintf(stderr,"card request %d\n",*rq);
        if(*rq==2) game_settings_flush(); else if(*rq==1) settings_reload();
        *rq=0; } }
    settings_tick();
    /* EXIT on the title screen's mode menu asks the shell to leave through byte 49 (= 2, with byte 48 = 8);
       the real shell would go back to the collection menu. Close the program for that too. */
    if(g_ram[(st&0x1ffffff)+49]==2) game_quit_requested=1;
    if(g_ram[(st&0x1ffffff)+29]) game_reset();          /* pause > Quit: back to the title screen */
}

/* Settings auto-save. The Anthology keeps this game's system data (game options, button setup, sound and
   the hidden settings) in one 12 KB block that the shell points to from 0x19E438 (0x19D1000-0x19D3FFF).
   It never changes during play, only in the option menus. The game's own SAVE/LOAD goes through the
   collection's memory-card code, which has no card here, so instead the block is written to a file
   next to the exe a second after it last changed, and put back before the game starts. */
#define SET_ADDR 0x19d1000u
#define SET_SIZE 0x3000u
static char set_path[1024]; static uint8_t set_saved[SET_SIZE]; static int set_dirty;
static const char SET_MAGIC[8]={'S','F','A','2','G','S','E','T'};
int game_settings_init(const char *path){
    snprintf(set_path,sizeof set_path,"%s",path);
    int ok=0; FILE *f=fopen(path,"rb");
    if(f){ char mg[8]; uint32_t n=0; uint8_t *b=malloc(SET_SIZE);
        if(b && fread(mg,1,8,f)==8 && !memcmp(mg,SET_MAGIC,8) && fread(&n,4,1,f)==1 && n==SET_SIZE && fread(b,1,SET_SIZE,f)==SET_SIZE){
            memcpy(g_ram+SET_ADDR,b,SET_SIZE); if(boot_ram) memcpy(boot_ram+SET_ADDR,b,SET_SIZE); ok=1; }
        free(b); fclose(f); }
    memcpy(set_saved,g_ram+SET_ADDR,SET_SIZE);
    return ok;
}
static void settings_write(void){
    char tmp[1100]; snprintf(tmp,sizeof tmp,"%s.tmp",set_path);
    FILE *f=fopen(tmp,"wb"); if(!f) return;
    uint32_t n=SET_SIZE; int ok = fwrite(SET_MAGIC,1,8,f)==8 && fwrite(&n,4,1,f)==1 && fwrite(g_ram+SET_ADDR,1,SET_SIZE,f)==SET_SIZE;
    if(fclose(f)!=0) ok=0;
    if(!ok){ remove(tmp); return; }
    remove(set_path); rename(tmp,set_path);                 /* the old file stays intact until the new one is complete */
    memcpy(set_saved,g_ram+SET_ADDR,SET_SIZE);
    if(boot_ram) memcpy(boot_ram+SET_ADDR,g_ram+SET_ADDR,SET_SIZE);   /* soft reset keeps the settings, as on the PS2 */
}
static void settings_tick(void){
    static int t;
    if(!set_path[0] || ++t<15) return;                         /* check 4 times a second */
    t=0;
    if(memcmp(set_saved,g_ram+SET_ADDR,SET_SIZE)){
        static uint8_t last[SET_SIZE];
        if(set_dirty && !memcmp(last,g_ram+SET_ADDR,SET_SIZE)){ if(++set_dirty>=5){ settings_write(); set_dirty=0; } }   /* unchanged for ~1 s */
        else { memcpy(last,g_ram+SET_ADDR,SET_SIZE); set_dirty=1; }
    } else set_dirty=0;
}
static void settings_reload(void){
    FILE *f=fopen(set_path,"rb"); if(!f) return;
    char mg[8]; uint32_t n=0; static uint8_t b[SET_SIZE];
    if(fread(mg,1,8,f)==8 && !memcmp(mg,SET_MAGIC,8) && fread(&n,4,1,f)==1 && n==SET_SIZE && fread(b,1,SET_SIZE,f)==SET_SIZE){
        memcpy(g_ram+SET_ADDR,b,SET_SIZE); memcpy(set_saved,b,SET_SIZE); }
    fclose(f);
}
void game_settings_flush(void){ if(set_path[0] && memcmp(set_saved,g_ram+SET_ADDR,SET_SIZE)) settings_write(); }

/* Soft reset (like the PS2 version's Start+Select): restore the boot snapshot and start the game again.
   Must be called between frames (from the host thread). */
void k_reset(void);
void game_reset(void){
    if(!boot_ram) return;
    game_settings_flush();
    memcpy(boot_ram+SET_ADDR,g_ram+SET_ADDR,SET_SIZE);         /* keep the current settings through the reset */
    k_reset(); qsound_reset(); adx_reset(); spu_reset(); video_pipeline_reset();
    memcpy(g_ram,boot_ram,0x2000000); memcpy(g_spr,boot_spr,sizeof g_spr);
    game_boot();
}

/* Cammy's theme (Y_DATA 229, sound code 0x3D) in Versus against the CPU.
   The arcade logic (0x2A4450) only uses it in Arcade mode when the CPU side is Cammy, and the 2-player Versus
   path picks it on its own. Here: in Versus (mode byte 0x805600 = 1), if a human picked Cammy (character byte
   +130 = 30, CPU flag +165 = 0) and the other side is the CPU, her theme replaces the stage theme. */
int game_music_override(int fid){
    if(fid<170 || fid>188) return fid;                         /* stage themes only */
    if(g_ram[0x805600]!=1) return fid;                         /* Versus mode */
    const uint8_t *p1=g_ram+0x808400, *p2=g_ram+0x808800;
    if((p1[130]==30 && !p1[165] && p2[165]) || (p2[130]==30 && !p2[165] && p1[165])) return 229;
    return fid;
}
