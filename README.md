# Street Fighter Alpha 2 Gold & Street Fighter Alpha 3 Upper — PC recompilations

Native Windows versions of two games from **Street Fighter Alpha Anthology** (PS2, USA, SLUS-21317):

- **Street Fighter Alpha 2 Gold** (`sfa2-gold/`)
- **Street Fighter Alpha 3 Upper** (`sfa3-upper/`)

The games' own code was translated from the PS2 disc to C and rebuilt as Windows programs, with a
hand-written runtime for the parts the PS2 provided: graphics, sound, controllers and the Anthology menus.
They aren't emulated: each game runs as a normal PC program, which is what allows the low input lag and
the fixes below.

**No game code or data is included here.** You build the games from your own copy of the disc (see *Building*).

## Features

**Picture**
- Direct3D 11, so **ReShade** works (CRT shaders and the like).
- Fullscreen 4:3 with integer scaling by default; square-pixel aspect (F1), integer scaling on/off (F2).

**Low input lag**
- At most one frame queued for display.
- **Frame delay**: the game waits a few milliseconds after each screen refresh before reading the controller,
  so input is as fresh as possible (automatic by default, adjustable with F5 / F6).
- **Refresh wait** (F7): each frame is shown at the very next refresh.
- V-sync on/off (F3). Settings are saved, and changes are shown in a small message outside the game picture,
  so shaders don't garble it.

**Sound**
- **Arcade sound**: effects and voices play through an emulation of the arcade board's Q-Sound chip, including
  its 3D filter and echo if you add `dl-1425.bin` (see below). Alpha 3 Upper's PS2 version had replaced its
  arcade sound with PS2 samples; here its arcade sound program from the disc runs on an emulated Z80 instead.
  F4 switches to the PS2 versions' sound.
- The **arranged soundtrack** from the disc.
- Separate volume levels for music, effects and (Alpha 3 Upper) the announcer, in `volume.txt`.

**Fixes and restorations**
- Stage background pieces stay attached to the stage when the camera moves (the PS2 version drew some layers
  two frames late).
- Correct floor perspective and edges on stages with scrolling floors.
- Alpha 3 Upper: character bios and endings display correctly; the super-finish sound plays; the random-select
  roll shows the right portraits and colours.
- Alpha 2 Gold: **Cody and Jessica's reaction on Guy's stage is restored** (when a female character comes
  near, Cody stares and Jessica hits him). It is in the arcade original but was switched off in the PS2 version.

**Convenience**
- Game options, button setup and sound settings save automatically.
- EXIT on the title menu closes the game; Quit in the pause menu returns to the title screen.
- Keyboard and up to two controllers (PlayStation-style layout); the game finds your disc image by itself.

Each game's `README.txt` lists all keys and settings. `NOTES.md` holds the research notes.

## What you need

- Windows 10 or 11 (64-bit).
- **Street Fighter Alpha Anthology (USA, SLUS-21317)** as an ISO, made from your own disc.
- **PCSX2**, only to make one save state per game (see step 3).
- **Visual Studio 2022** (the free Community edition) with these parts:
  - *Desktop development with C++*
  - *C++ CMake tools for Windows*
  - *C++ Clang Compiler for Windows*
- **Python 3** (python.org).
- Optional: **`dl-1425.bin`**, the arcade Q-Sound chip's program, from MAME's `qsound.zip` (your own MAME set).
  Without it the arcade sound still plays, just without the chip's 3D filter and echo.

## Building

Do this once for each game, inside its folder (`sfa2-gold` or `sfa3-upper`):

1. **Translate the game from your disc:**
   `python tools\setup_game.py "C:\path\to\Street Fighter Alpha Anthology (USA).iso"`
   This reads the game's files from the ISO and writes the translated code to `gen\` (under a minute).
2. **Build:** double-click `build.bat`. The first build downloads SDL3 and takes a few minutes; you get
   `sfa2g.exe` or `sfa3u.exe`.
3. **Make `seed.bin`:** in PCSX2, boot the Anthology, start the game from its menu, and save a state once it is
   running (the title screen is easiest). Then:
   `python tools\make_seed.py "<that save state .p2s>" sfa2g` (or `sfa3u` for Alpha 3 Upper).
   PCSX2 save states are compressed with Zstandard. If Python asks for it, run `python -m pip install zstandard`
   and try again. `seed.bin` holds the Anthology's own start-up state, which the games still take from a save
   state instead of running the Anthology's menu program.
4. Optional: copy `dl-1425.bin` next to the exe.
5. Run the exe. The first time, it asks for the ISO and remembers it.

## Not included, by design

This repository contains only original code: the runtime, the translator and the tools. The translated game code
(`gen\`), `seed.bin`, `dl-1425.bin` and anything from the disc are made on your own machine from your own copy, and
must not be shared. Street Fighter and all related names are trademarks of Capcom. This is an unofficial fan
project, not affiliated with or endorsed by Capcom.

## Credits

- SDL3 (zlib licence), downloaded during the build.
- The arcade Q-Sound DSP follows MAME's high-level emulation by superctr and Valley Bell (BSD-3-Clause;
  see `THIRD_PARTY_NOTICES.md`).
