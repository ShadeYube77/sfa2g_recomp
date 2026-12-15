#pragma once
#include <stdint.h>
#define QSOUND_RATE 48000   /* rendered straight at the output rate, as the PS2 does */
void qsound_init(const uint8_t *rom, uint32_t size);
void qsound_write(int reg, uint16_t data);
/* render n stereo frames (interleaved int16) */
void qsound_render(int16_t *out, int n);
extern long qsound_write_count;
void qsound_reset(void);
extern int qsound_arcade;          /* 1 = arcade board sound (needs the DSP ROM), 0 = the PS2 version's mixer */
extern float qsound_arcade_gain;
int qsound_load_dsp(const char *path);   /* dl-1425.bin; 1 = loaded */
int qsound_arcade_available(void);
