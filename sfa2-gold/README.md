# Street Fighter Alpha 2 Gold — native PC recompilation

A native Windows version of **Street Fighter Alpha 2 Gold** from *Street Fighter Alpha Anthology* (PS2, USA, SLUS-21317).

The game's own code was translated from the PS2 disc to C and rebuilt as a Windows program. It isn't an emulator: the
graphics, sound, controllers and the Anthology's menus are handled by a hand-written runtime, and the game runs as
ordinary PC code. That is what makes the picture and input lag below possible.

**No game code or data is included.** You build it from your own disc (see *Building*).

<p align="center"><img src="images/sfa2g_title.png" alt="Street Fighter Alpha 2 Gold title screen" width="80%"></p>

<table><tr>
<td width="50%"><img src="images/sfa2g_fight.png" alt="Cammy vs Dan"></td>
<td width="50%"><img src="images/sfa2g_select.png" alt="Player select with Cammy"></td>
</tr></table>

<sub>Screenshots: the default 4:3 picture with integer scaling, using ReShade with the Guest Advanced CRT shader.</sub>

## The game

- **All the modes:** Arcade, Versus, Training, Dramatic Battle and Survival.
- **The full roster:** **Cammy** joins the Alpha 2 roster in Gold, so you can play her alongside the full Alpha 2 cast.

## Highlights

### Correct pixel aspect ratio
- The game is drawn at the CPS2 arcade board's own resolution, **384×224**, every pixel kept, and shown at the
  **4:3 shape of the arcade monitor**, with the pixels as tall and narrow as they were on the cabinet.
- **Integer scaling** by default: every line of the picture is exactly the same height (for example 9× on a 4K
  screen), so there is no uneven shimmer or blur, and CRT shaders line up cleanly.
- F1 switches to square pixels, and F2 turns integer scaling off to fill the screen.

### Low input lag
- **At most one frame queued** for display.
- **Frame delay**: after each screen refresh the game waits a few milliseconds before reading your controller and
  drawing the frame, so what you see is based on the freshest input possible. It's automatic by default and adjustable
  with F5 / F6. A frame of the game takes very little time as native code, so a large delay fits.
- **Refresh wait** (F7): each frame goes on screen at the very next refresh.
- Changes show in a small message outside the game picture, so ReShade shaders don't garble the text.

### Picture
- **Direct3D 11, so ReShade works.**
- **Recommended: the Guest Advanced CRT shader for ReShade** (not included; get it separately). Paired with the
  correct 4:3 aspect and integer scaling, it gives a very convincing arcade-monitor look, as in the screenshots above.

### Sound
- **Arcade Q-Sound**: fight voices and effects play through an emulation of the arcade board's Q-Sound chip, with its 3D filter and echo.
- The **arranged soundtrack** from the disc, plus the PS2 version's extra sounds (Cammy's voice and the menu sounds).
- Separate volume levels in `volume.txt`.

### Fixes
- **Cody and Jessica's reaction on Guy's stage is back.** When a female fighter comes near, Cody stares and Jessica hits him. The arcade original has it, but the PS2 version had it switched off.
- Stage background pieces stay attached to the stage when the camera moves (the PS2 version drew some layers late).
- Correct floor perspective and edges on stages with scrolling floors.

### Convenience
- Game options, button setup and display settings save automatically.
- EXIT on the title menu closes the game; Quit in the pause menu returns to the title screen.
- Keyboard and up to two controllers. The game finds your disc image by itself (or asks once and remembers it).

## Controls

**Keys**

| Key | Does |
|---|---|
| P | Pause / unpause (freezes the game) |
| R | Soft reset (back to the title screen) |
| F1 | Aspect: arcade 4:3 / square pixels |
| F2 | Integer scaling on / off |
| F3 | V-sync on / off (saved) |
| F5 / F6 | Frame delay down / up (saved; F5 below 0 goes back to automatic) |
| F7 | Refresh wait on / off, lowest lag (saved) |
| F9 | Test tone (sound check) |
| F11 | Fullscreen / window |
| Esc | Quit |

**Player 1 on the keyboard:** arrow keys move, A / S / D = Square / Triangle / R1, Z / X / C = Cross / Circle / R2,
Q / W = L1 / L2, Enter = Start, 5 = coin.

**Controllers** (first = player 1, second = player 2), PlayStation layout (Xbox: X / Y / A / B, LB / RB, LT / RT):
- The face buttons and shoulder buttons are the PS2's buttons. Choose which attack each one does in the game's
  *Option > Controller Settings* (or the pause menu).
- Start = Start / pause menu, Select (Back) = taunt, D-pad or left stick = move.
- **Start + Select** = soft reset.
- **R3** (click the right stick) = controller 1 controls player 2 and back again. Use it, for example, to pick the
  CPU's character in Versus mode.

**Starting options** (add to a shortcut): `--windowed`, `--no-vsync`, `--renderer=direct3d12 | opengl | vulkan`
(Direct3D 11 is the default).

## What you need

- Windows 10 or 11 (64-bit).
- **Street Fighter Alpha Anthology (USA, SLUS-21317)** as an ISO, made from your own disc.
- **`dl-1425.bin`, required**: the arcade Q-Sound chip's program, from your own MAME `qsound.zip`. The game
  won't start without it.
- **PCSX2**, only to make one save state (see step 3).
- **Visual Studio 2022** (the free Community edition) with:
  - *Desktop development with C++*
  - *C++ CMake tools for Windows*
  - *C++ Clang Compiler for Windows*
- **Python 3** (python.org).

## Building

In this folder:

1. **Translate the game from your disc:**
   `python tools\setup_game.py "C:\path\to\Street Fighter Alpha Anthology (USA).iso"`
   This reads the game's files from the ISO and writes the translated code to `gen\` (under a minute).
2. **Build:** double-click `build.bat`. The first build downloads SDL3 and takes a few minutes; you get `sfa2g.exe`.
3. **Make `seed.bin`:** in PCSX2, boot the Anthology, start Street Fighter Alpha 2 Gold from its menu, and save a state once the
   game is running (the title screen is easiest). Then run:
   `python tools\make_seed.py "<that save state .p2s>" sfa2g`
   PCSX2 save states are compressed with Zstandard. If Python asks for it, run `python -m pip install zstandard`
   and try again. `seed.bin` holds the Anthology's own start-up state, which the game takes from a save state instead
   of running the Anthology's menu program.
4. Copy **`dl-1425.bin`** next to `sfa2g.exe`.
5. Run `sfa2g.exe`. The first time, it asks for your ISO and remembers it.

`README.txt` has more detail on volume, settings files and ReShade (in its installer, pick the exe and *Microsoft DirectX 10/11/12*). `NOTES.md` holds the research notes.

## Volume

`volume.txt` next to the exe sets each part in percent of the built-in balance:
- `music`: the soundtrack
- `arcade`: fight voices and effects (Q-Sound)
- `ps2`: Cammy's voice and the menu sounds, which the PS2 version added and have no arcade version

Edit it, then restart the game.

## Not included, by design

This repository contains only original code: the runtime, the translator and the tools. The translated game code
(`gen\`), `seed.bin`, `dl-1425.bin` and anything from the disc are made on your own machine from your own copy,
and must not be shared. Street Fighter and all related names are trademarks of Capcom. This is an unofficial fan
project, not affiliated with or endorsed by Capcom.

## Credits

- The arcade Q-Sound chip emulation follows MAME's high-level emulation by superctr and Valley Bell
  (BSD-3-Clause; see `THIRD_PARTY_NOTICES.md`).
- SDL3 (zlib licence), downloaded during the build.
