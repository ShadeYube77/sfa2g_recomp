/* CPS2-style renderer for SFA2 Gold, reading the game's own video registers and RAM.
   Rules derived from the Anthology renderer and verified against a PCSX2 frame (see NOTES.md). */
#include "video.h"
#include "../gen/runtime.h"
#include "disc.h"
#include <stdlib.h>
#include <string.h>
#define REG 0x862100u
#define DESC 0x1dc2b0u
static inline uint16_t H16(uint32_t a){ return RH(a); }
static inline uint32_t W32(uint32_t a){ return RW(a); }
static uint32_t pal[0x1000];
/* per-bank decoded tile cache: index -> 4bpp chunky (size*size/2 bytes) or NULL */
typedef struct { uint32_t base; int rec; int size; uint32_t start,count,toff; uint8_t **cache; uint8_t *blank; } Bank;
static Bank banks[6][3];
static int bank_ok(Bank *b,uint32_t base,int rec,int size){
    if(b->base==base&&b->cache) return 1;
    if(b->cache){ for(uint32_t i=0;i<b->count;i++) if(b->cache[i]&&b->cache[i]!=b->blank) free(b->cache[i]); free(b->cache); b->cache=NULL; }
    b->base=base; b->rec=rec; b->size=size;
    b->start=W32(base+16*rec); b->count=W32(base+16*rec+4); b->toff=W32(base+16*rec+8);
    if(!base||b->count==0||b->count>0x100000) { b->count=0; return 0; }
    b->cache=calloc(b->count,sizeof(uint8_t*)); if(!b->blank) b->blank=malloc(1);
    return 1;
}
static const uint8_t *bank_tile(int slot,int rec,uint32_t code,int size){
    uint32_t base=W32(DESC+48+4*slot); if(!base) return NULL;
    Bank *b=&banks[slot][rec]; if(!bank_ok(b,base,rec,size)) return NULL;
    if(code<b->start||code-b->start>=b->count) return NULL;
    uint32_t i=code-b->start; if(b->cache[i]) return b->cache[i]==b->blank?NULL:b->cache[i];
    uint32_t e=W32(base+b->toff+4*i);
    if(e==0){ b->cache[i]=b->blank; return NULL; }
    int n=size*size/2; uint8_t *t=malloc(n);
    uint32_t o=base+(e&0x7fffffffu);
    if(e>>31) untile(g_ram+(o&0x1ffffff),(size_t)n*2,t,n); else memcpy(t,g_ram+(o&0x1ffffff),n);
    b->cache[i]=t; return t;
}
static const uint8_t *raw_tile(uint32_t code,int bytes){ uint32_t base=W32(DESC+52); return g_ram+((base+code*(uint32_t)bytes)&0x1ffffff); }
static void build_palette(void){
    uint32_t pb=W32(REG+20);
    for(int i=0;i<0x1000;i++){
        int w=H16(pb+2*i), br=0x0f+((w>>12)&15)*2;
        int r=((w>>8)&15)*0x11*br/0x2d, g=((w>>4)&15)*0x11*br/0x2d, b=(w&15)*0x11*br/0x2d;
        if(r>255)r=255; if(g>255)g=255; if(b>255)b=255;
        pal[i]=0xff000000u|(r<<16)|(g<<8)|b;
    }
}
static inline int px4(const uint8_t *t,int size,int x,int y){ uint8_t v=t[(y*size+x)>>1]; return (x&1)?v>>4:v&15; }
/* Per-pixel priority of the topmost opaque scroll-layer pixel (-1 = backdrop), for CPS2 sprite masking. */
static int8_t prib[SCR_W*SCR_H];
static void draw_tile(uint32_t *fb,const uint8_t *t,int size,int X,int Y,int flip,int colbase,int lpri){
    for(int y=0;y<size;y++){ int sy=Y+y; if(sy<0||sy>=SCR_H) continue;
        int ty=(flip&0x40)?size-1-y:y;
        for(int x=0;x<size;x++){ int sx=X+x; if(sx<0||sx>=SCR_W) continue;
            int tx=(flip&0x20)?size-1-x:x; int p=px4(t,size,tx,ty);
            if(p!=15){ fb[sy*SCR_W+sx]=pal[colbase+p]; prib[sy*SCR_W+sx]=(int8_t)lpri; } } }
}
/* Sprite tile: a pixel shows only where the topmost layer pixel has a lower priority than the sprite
   (MAME cps2 primasks; priority 0 sprites never show). */
static void draw_sprite_tile(uint32_t *fb,const uint8_t *t,int X,int Y,int flip,int colbase,int spri){
    if(spri==0) return;
    for(int y=0;y<16;y++){ int sy=Y+y; if(sy<0||sy>=SCR_H) continue;
        int ty=(flip&0x40)?15-y:y;
        for(int x=0;x<16;x++){ int sx=X+x; if(sx<0||sx>=SCR_W) continue;
            int tx=(flip&0x20)?15-x:x; int p=px4(t,16,tx,ty);
            if(p!=15 && prib[sy*SCR_W+sx]<spri) fb[sy*SCR_W+sx]=pal[colbase+p]; } }
}
/* Timing of the scroll registers against the sprites.
   The game keeps a two-frame pipeline for the layer registers: each frame its vblank code copies last
   frame's "shadow" values into the registers (scroll X/Y from A5+0x4A..0x54, rowscroll offset from A5+0x56,
   layer and rowscroll table pointers from 0x805544..) and then builds the next shadows from the camera
   (A5+0x22..0x2E, A5 = 0x808000) and the pointer queue (0x805530..). The sprite list it builds in the same frame is drawn
   with the camera of that frame, so on the arcade board the sprites, which reach the screen with the same
   delay, line up with the layers. Drawn as we do (newest sprite list, as soon as the frame is done) the
   registers are two frames behind the sprites: stage pieces made of sprites (trees, railings, bushes) slid
   against the layers whenever the screen scrolled. So the layers are drawn from the same camera values the
   sprites used. This is only done while the pipeline is visibly running (the registers equal what the
   camera said two frames earlier); screens that set the registers directly keep them as they are. */
static uint16_t vp_scr[6]; static uint32_t vp_base[4]; static int vp_offs;
static uint16_t cam_scr[3][6]; static uint32_t cam_base[3][4]; static uint16_t cam_offs[3]; static int cam_n;
void video_pipeline_frame(void){
    const uint32_t A5=0x808000;
    uint16_t sc[6]={ (uint16_t)(H16(A5+0x22)-64), (uint16_t)(256-H16(A5+0x24)), (uint16_t)(H16(A5+0x26)-256),
                     (uint16_t)(768-H16(A5+0x28)), (uint16_t)(H16(A5+0x2a)-64), (uint16_t)(1792-H16(A5+0x2c)) };
    uint32_t bs[4]; for(int i=0;i<4;i++) bs[i]=W32(0x805530+4*i);
    uint16_t of=(uint16_t)(768-H16(A5+0x2e));
    memmove(cam_scr[1],cam_scr[0],sizeof cam_scr[0]*2); memmove(cam_base[1],cam_base[0],sizeof cam_base[0]*2);
    cam_offs[2]=cam_offs[1]; cam_offs[1]=cam_offs[0];
    memcpy(cam_scr[0],sc,sizeof sc); memcpy(cam_base[0],bs,sizeof bs); cam_offs[0]=of;
    if(cam_n<3) cam_n++;
    int live = cam_n>=3;                      /* registers now = camera two frames ago? */
    for(int i=0;i<6&&live;i++) if(H16(REG+24+2*i)!=cam_scr[2][i]) live=0;
    for(int i=0;i<4&&live;i++) if(W32(REG+4+4*i)!=cam_base[2][i]) live=0;
    if(live && H16(REG+44)!=cam_offs[2]) live=0;
    if(live){ memcpy(vp_scr,sc,sizeof sc); memcpy(vp_base,bs,sizeof bs); vp_offs=of; }
    else { for(int i=0;i<6;i++) vp_scr[i]=H16(REG+24+2*i); for(int i=0;i<4;i++) vp_base[i]=W32(REG+4+4*i); vp_offs=H16(REG+44); }
}
void video_pipeline_reset(void){ cam_n=0; }
static void scroll_layer(uint32_t *fb,int layer,int lpri){
    uint32_t base; int size,colbase,sx,sy;
    if(!cam_n){ for(int i=0;i<6;i++) vp_scr[i]=H16(REG+24+2*i); for(int i=0;i<4;i++) vp_base[i]=W32(REG+4+4*i); vp_offs=H16(REG+44); }
    if(layer==1){ base=vp_base[0]; size=8;  colbase=0x200; sx=vp_scr[0]; sy=vp_scr[1]; }
    else if(layer==2){ base=vp_base[1]; size=16; colbase=0x400; sx=vp_scr[2]; sy=vp_scr[3]; }
    else { base=vp_base[2]; size=32; colbase=0x600; sx=vp_scr[4]; sy=vp_scr[5]; }
    int ox=sx+64, oy=sy+16;
    if(layer==2 && (H16(REG+46)&1)){                     /* row scroll (perspective floors): one X per line */
        uint32_t other=vp_base[3]; int offs=vp_offs;
        for(int y=0;y<SCR_H;y++){
            int lox=ox+(int16_t)H16(other+2*((y+16+offs)&0x3ff)), py=(oy+y)&0x3ff, ty=py>>4;
            int row=ty&63;
            for(int tx=(lox>>4)-1; tx<=((lox+SCR_W)>>4)+1; tx++){
                int col=tx&63, ti=(row&0x0f)+((col&0x3f)<<4)+((row&0x30)<<6);
                uint16_t code=H16(base+4*ti), attr=H16(base+4*ti+2);
                const uint8_t *t=raw_tile(code,128); int cb=colbase+(attr&0x1f)*16;
                int r=(attr&0x40)?15-(py&15):(py&15);
                for(int x=0;x<16;x++){ int X=tx*16-lox+x; if(X<0||X>=SCR_W) continue;
                    int p=px4(t,16,(attr&0x20)?15-x:x,r);
                    if(p!=15){ fb[y*SCR_W+X]=pal[cb+p]; prib[y*SCR_W+X]=(int8_t)lpri; } }
            }
        }
        return;
    }
    for(int ty=oy/size-1; ty<=(oy+SCR_H)/size+1; ty++) for(int tx=ox/size-1; tx<=(ox+SCR_W)/size+1; tx++){
        int row=((ty%64)+64)%64, col=((tx%64)+64)%64, ti;
        if(size==8) ti=(row&0x1f)+((col&0x3f)<<5)+((row&0x20)<<6);
        else if(size==16) ti=(row&0x0f)+((col&0x3f)<<4)+((row&0x30)<<6);
        else ti=(row&0x07)+((col&0x3f)<<3)+((row&0x38)<<6);
        uint16_t code=H16(base+4*ti), attr=H16(base+4*ti+2);
        const uint8_t *t = size==8 ? raw_tile(code,32) : size==16 ? raw_tile(code,128) : bank_tile(5,2,code,32);
        if(!t) continue;
        draw_tile(fb,t,size,tx*size-ox,ty*size-oy,attr&0x60,colbase+(attr&0x1f)*16,lpri);
    }
}
static void sprites(uint32_t *fb){
    uint32_t ob=W32(0x862180);
    /* CPS2 keeps two sprite tables (here base and base + 0x2000). The game builds the next frame's sprites in
       one while the other is on screen, and the bank register (REG + 0xA0, bit 0) says which one is the
       finished list. Reading only the first table showed every other frame's sprites one frame late. */
    ob += (H16(REG+0xa0)&1) ? 0x2000u : 0u;
    int n=0;
    for(;n<0x400;n++){ uint16_t y=H16(ob+8*n+2), a=H16(ob+8*n+6); if(y>=0x8000||a>=0xff00) break; }
    for(int i=0;i<n;i++){                    /* CPS2: later table entries appear on top */
        uint32_t e=ob+8*i; uint16_t x=H16(e),y=H16(e+2),code=H16(e+4),attr=H16(e+6);
        uint32_t full=code+((uint32_t)(y&0x6000)<<3);
        int nx=(attr>>8)&15, ny=(attr>>12)&15, fx=attr&0x20, fy=attr&0x40;
        int X0=(x&0x3ff)-64, Y0=(y&0x3ff)-16;
        for(int j=0;j<=ny;j++) for(int k=0;k<=nx;k++){
            int ci=fx?nx-k:k, cj=fy?ny-j:j;
            uint32_t c=(full&~0xfu)+((full+ci)&0xf)+0x10*cj;
            const uint8_t *t=(c>>16)==1 ? raw_tile(c&0xffff,128) : bank_tile(c>>16,1,c&0xffff,16);
            if(!t) continue;
            int X=((X0+16*k+64)&0x3ff)-64, Y=((Y0+16*j+16)&0x3ff)-16;
            draw_sprite_tile(fb,t,X,Y,attr&0x60,(attr&0x1f)*16,(x>>13)&7);
        }
    }
}
void video_init(void){ memset(banks,0,sizeof banks); }
void video_render(uint32_t *fb){
    build_palette();
    for(int i=0;i<SCR_W*SCR_H;i++){ fb[i]=0xff000000u; prib[i]=-1; }
    uint16_t lc=H16(0x862146);
    uint16_t pc=H16(0x862186);                          /* CPS2 layer priority register (0x400004) */
    for(int s=6;s<=12;s+=2){ int l=(lc>>s)&3; if(l) scroll_layer(fb,l,(pc>>(4*l))&15); }
    sprites(fb);
}
