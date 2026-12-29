#pragma once
#include <stdint.h>
#define SCR_W 384
#define SCR_H 224
void video_init(void);
/* Draw the current CPS2 frame from game memory into a 384x224 XRGB8888 buffer. */
void video_render(uint32_t *fb);
void video_pipeline_frame(void);   /* once per game frame, after the game's frame code */
void video_pipeline_reset(void);   /* on a game reset */
