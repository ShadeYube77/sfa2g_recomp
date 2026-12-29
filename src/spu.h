#pragma once
/* PS2 sound-chip effects (Cammy's voices, front-end menu sounds) from the Anthology's Sony sound banks */
int  spu_init(const char *iso);
void spu_key_on(int port, int effect, int vol, int pan);
void spu_mix(float *out, int n);      /* add n stereo frames at 48 kHz */
void spu_reset(void);
extern float spu_gain;
