#pragma once
#include <stdint.h>
#define AUDIO_RATE 48000
/* One video frame of mixed game audio (Q-Sound + arranged music) at 48 kHz.
   Returns the number of stereo frames written to out (max AUDIO_MAX_FRAMES). */
#define AUDIO_MAX_FRAMES 1024
int audio_frame(int16_t *out, double fps);
void audio_load_config(const char *path);
extern float audio_music_gain, audio_sfx_gain;
