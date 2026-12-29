#pragma once
#include <stdint.h>
/* Anthology front-end text (option and pause menus), drawn in a 640x448 layout (shown 4:3, same area as the game) over the game picture. */
#define OVERLAY_W 640
#define OVERLAY_H 448
void overlay_begin(void);
void overlay_dim(int alpha);            /* darken the game picture behind menus (0..255) */              /* start of a frame */
int  overlay_active(void);             /* anything to draw this frame? */
void overlay_size(int w,int h);
void overlay_pos(int x,int y);
void overlay_color(uint32_t rgba);
void overlay_print(uint32_t sjis_string_addr);
void overlay_icon(int id,int x,int y,int w,int h); /* controller-button icon */
void overlay_render(uint32_t *argb640x480);
