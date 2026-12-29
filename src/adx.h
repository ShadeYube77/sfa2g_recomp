#pragma once
#include <stdint.h>
/* Arranged music (CRI ADX streams from Y_DATA.BIN) */
int  adx_init(const char *iso);
void adx_start(uint32_t handle, int fid);
void adx_stop(uint32_t handle);
void adx_pause(uint32_t handle, int on);
void adx_set_vol(uint32_t handle, int vol);   /* 0.1 dB units, 0 = full, -960 = silent */
void adx_mix(float *out, int n);              /* add n stereo frames at 48 kHz */
void adx_reset(void);                         /* stop everything (soft reset) */
