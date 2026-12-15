#pragma once
/* Loads SFA2 Gold from the Anthology ISO and runs it. */
int  game_load(const char *iso_path, const char *seed_path, char *err, int errlen);
void game_boot(void);
void game_reset(void);
int  game_settings_init(const char *path);   /* after game_load, before game_boot: load saved settings (1 = loaded) */
void game_settings_flush(void);              /* write now if changed (on exit) */
int  game_music_override(int fid);      /* Cammy's theme in Versus vs CPU */                 /* soft reset, between frames */
#include <stdint.h>
/* Arcade buttons as bits of the pad word passed to game_frame (1 = pressed). */
enum { PAD_UP=0x1000, PAD_DOWN=0x4000, PAD_LEFT=0x8000, PAD_RIGHT=0x2000,
       PAD_LP=0x0080, PAD_MP=0x0010, PAD_HP=0x0008, PAD_LK=0x0040, PAD_MK=0x0020, PAD_HK=0x0002,
       PAD_COIN=0x0100, PAD_START=0x0800,
       /* PS2 physical buttons (the game's Controller Settings assign actions to these) */
       PAD_SQUARE=0x0080, PAD_TRIANGLE=0x0010, PAD_CROSS=0x0040, PAD_CIRCLE=0x0020,
       PAD_L1=0x0004, PAD_R1=0x0008, PAD_L2=0x0001, PAD_R2=0x0002, PAD_SELECT=0x0100 };
void game_frame(uint16_t pad1, uint16_t pad2);
extern int game_quit_requested;   /* set by the game's Exit Game option: close the program */
