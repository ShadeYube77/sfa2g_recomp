/* Anthology "shell" text overlay (option menus, pause menu).
   The collection's front end prints Shift-JIS text with its own 2-bit font in a 640x448 layout, on top
   of the game picture. We replace its text calls (0x150250 size, 0x150270 position, 0x150290 colour,
   0x150340 print) and draw the same text into a 640x448 overlay. */
#include "overlay.h"
#include "../gen/runtime.h"
#include <string.h>

#define FONT_STATE 0x1a0cb0u          /* shell font state: +8/+12 glyph size, +40 glyph data */
#define MAXCH 2048
typedef struct { int16_t x, y, w, h; uint16_t glyph; uint32_t rgba; } Ch;
static Ch ch[MAXCH]; static int nch; static int dim;
/* button icons: 16-bit (RGBA5551) 256-wide texture, entry 0 of the shell's texture archive at 0x1B9A000;
   icon rectangles (u, v, w, h) at 0x17EBA0 */
#define TEXARC 0x1b9a000u
#define ICON_UV 0x17eba0u
typedef struct { int16_t x,y,w,h; uint8_t id; } Ic;
static Ic ic[64]; static int nic;
static int cw=20, chh=20, cx, cy; static uint32_t col=0x80808080u;

void overlay_begin(void){ nch=0; dim=0; nic=0; }
void overlay_icon(int id,int x,int y,int w,int h){ if(nic<64&&id>=0&&id<16) ic[nic++]=(Ic){(int16_t)x,(int16_t)y,(int16_t)w,(int16_t)h,(uint8_t)id}; }
int  overlay_active(void){ return nch>0||dim>0||nic>0; }
void overlay_dim(int alpha){ dim=alpha; }

void overlay_size(int w,int h){ cw=w; chh=h; }
void overlay_pos(int x,int y){ cx=x; cy=y; }
void overlay_color(uint32_t c){ col=c; }

static int sjis_index(int l,int t){
    int row = l<=0x9f ? (l-0x81)*2+1 : (l-0xc1)*2+1, c;
    if(t>=0x9f){ row++; c=t-0x9e; } else c=t-0x3f-(t>=0x80);
    return (row-1)*94+(c-1);
}
/* half-width ASCII is drawn with the matching full-width glyph */
static int ascii_index(int a){
    if(a>='0'&&a<='9') return sjis_index(0x82,0x4f+(a-'0'));
    if(a>='A'&&a<='Z') return sjis_index(0x82,0x60+(a-'A'));
    if(a>='a'&&a<='z') return sjis_index(0x82,0x81+(a-'a'));
    switch(a){ case '/': return sjis_index(0x81,0x5e); case '-': return sjis_index(0x81,0x7c); case '.': return sjis_index(0x81,0x44);
               case ':': return sjis_index(0x81,0x46); case '(': return sjis_index(0x81,0x69); case ')': return sjis_index(0x81,0x6a);
               case '%': return sjis_index(0x81,0x93); case '!': return sjis_index(0x81,0x49); case '?': return sjis_index(0x81,0x48); }
    return -1;
}
void overlay_print(uint32_t addr){
    int x=cx, y=cy;
    for(int n=0;n<256;n++){
        int b=RB(addr+n); if(!b) break;
        if(b=='\n'){ x=cx; y+=chh; continue; }
        int g;
        if(b>=0x81 && b<=0xfc && !(b>=0xa0&&b<=0xc0)){ int t=RB(addr+n+1); if(!t) break; n++; g=sjis_index(b,t); if(b==0x81&&t==0x40) g=-1; }
        else { g = b==' ' ? -1 : ascii_index(b); if(nch<MAXCH && g>=0){ ch[nch++]=(Ch){(int16_t)x,(int16_t)y,(int16_t)cw,(int16_t)chh,(uint16_t)g,col}; } x+=cw/2; continue; }
        if(g>=0 && nch<MAXCH) ch[nch++]=(Ch){(int16_t)x,(int16_t)y,(int16_t)cw,(int16_t)chh,(uint16_t)g,col};
        x+=cw;
    }
    cx=x;
}

/* Draw the overlay into a 640x448 ARGB buffer (cleared to transparent). */
void overlay_render(uint32_t *buf){
    { uint32_t v=(uint32_t)dim<<24; for(int i=0;i<OVERLAY_W*OVERLAY_H;i++) buf[i]=v; }
    if(nic && RW(TEXARC)==0x4f4d4f4du){
        uint32_t tex=TEXARC+0x40+RW(TEXARC+8);
        for(int i=0;i<nic;i++){ Ic *c=&ic[i];
            int u0=(int)RW(ICON_UV+16*c->id), v0=(int)RW(ICON_UV+16*c->id+4), uw=(int)RW(ICON_UV+16*c->id+8), vh=(int)RW(ICON_UV+16*c->id+12);
            if(uw<=0||vh<=0||c->w<=0||c->h<=0) continue;
            for(int y=0;y<c->h;y++){ int sy=c->y+y; if(sy<0||sy>=OVERLAY_H) continue;
                for(int x=0;x<c->w;x++){ int sx=c->x+x; if(sx<0||sx>=OVERLAY_W) continue;
                    int tu=u0+x*uw/c->w, tv=v0+y*vh/c->h; uint16_t p=(uint16_t)RH(tex+2*(tv*256+tu));
                    if(!(p&0x8000)) continue;
                    buf[sy*OVERLAY_W+sx]=0xff000000u|((uint32_t)((p&31)*255/31)<<16)|((uint32_t)(((p>>5)&31)*255/31)<<8)|(uint32_t)(((p>>10)&31)*255/31); } } }
    }
    int fw=(int)RW(FONT_STATE+8), fh=(int)RW(FONT_STATE+12); uint32_t font=RW(FONT_STATE+40);
    if(fw<=0||fw>64||fh<=0||fh>64||!font) return;
    int gbytes=fw*fh/4;
    for(int i=0;i<nch;i++){
        Ch *c=&ch[i]; uint32_t g=font+(uint32_t)c->glyph*gbytes;
        int r=c->rgba&0xff, gg=(c->rgba>>8)&0xff, b=(c->rgba>>16)&0xff, a=(c->rgba>>24)&0xff;
        r=r*2>255?255:r*2; gg=gg*2>255?255:gg*2; b=b*2>255?255:b*2; a=a*2>255?255:a*2;   /* PS2: 0x80 = full */
        for(int y=0;y<c->h;y++){ int sy=c->y+y; if(sy<0||sy>=OVERLAY_H) continue; int gy=y*fh/c->h;
            for(int x=0;x<c->w;x++){ int sx=c->x+x; if(sx<0||sx>=OVERLAY_W) continue; int gx=x*fw/c->w;
                int idx=gy*fw+gx; int v=(RB(g+idx/4)>>((3-(idx&3))*2))&3; if(!v) continue;
                int al=a*v/3; uint32_t *d=&buf[sy*OVERLAY_W+sx];
                int da=(*d>>24)&0xff; if(al<=0) continue;            /* text over (translucent black) */
                int oa=al+da*(255-al)/255; if(oa<1) oa=1;
                int pr=((*d>>16)&255)*da*(255-al)/255/255, pg=((*d>>8)&255)*da*(255-al)/255/255, pb=(*d&255)*da*(255-al)/255/255;
                int R=(r*al/255+pr)*255/oa, G=(gg*al/255+pg)*255/oa, B=(b*al/255+pb)*255/oa;
                if(R>255)R=255; if(G>255)G=255; if(B>255)B=255;
                *d=((uint32_t)oa<<24)|((uint32_t)R<<16)|((uint32_t)G<<8)|(uint32_t)B; } }
    }
}
