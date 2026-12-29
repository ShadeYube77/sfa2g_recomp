#pragma once
/* On-screen messages in a small see-through always-on-top window over the game window (Windows), so post-
   processing such as ReShade never draws over them. osdwin_show returns 1 if the message was shown that way,
   0 if not (other systems, or the window could not be made): then draw it in the picture as before. */
int osdwin_show(void *game_hwnd, const char *text);
