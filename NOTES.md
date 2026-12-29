# SFA2 Gold recomp – research notes

Source: Street Fighter Alpha Anthology (USA), SLUS-21317. All addresses are PS2 EE addresses.

## Disc layout
- `X_DATA.BIN` (AFS, 553 entries): game modules, graphics, sound driver/samples.
- `Y_DATA.BIN` (AFS, 588 entries): ADX audio streams, 48 kHz stereo music + mono voice.
- AFS header: "AFS\0", u32 count, then (u32 offset, u32 size) per entry.

## Compression
- **Word LZ** (game modules, e.g. entry 526). The Anthology shell decompresses it with its own routine at 0x148698.
  Stream of u16 LE. Flag word, MSB first, 1 = token. Token: len = w>>11, dist = w&0x7FF (both in 16-bit words).
  len==0 → next word is the length. dist==0: len==0 → end, else write `len` zero words.
- **Tile LZ** (graphics banks). The shell's routine is at 0x148778.
  Flag byte, MSB first, 1 = token byte: dist = (b>>4)+1, len = (b&15)+2, in bytes.
- Graphics bank file: 3 records x 16 bytes {start_index, count, table_offset, 0} for 8x8 / 16x16 / 32x32 tiles
  (32 / 128 / 512 bytes per tile). Table entry: bit31 = compressed, low 31 bits = offset.
  Pixels are 4bpp, low nibble = left pixel. They equal the arcade CPS2 tiles with plane order reversed (see tools).

## Gold game files (X_DATA)
- 526 `zero6_usa.bin`: the Gold module, loaded at 0x1F0000 (header "MWo3", text 0x2F5340, data 0x29D800, bss 0xB00).
- 527, 528, 530, 531, 534/535: graphics banks. 531 holds Cammy's new tiles (~5,300 not in Zero 2 Alpha).
- Gold's sound files: X_DATA 250 = Z80 program (arcade sza.01/02 laid out as 32 KB fixed + 32 KB gap + banks, 0x48000),
  251 = Q-Sound samples (4 MB). (532/533 are another game's; using them gave silent/muffled effects.)
- Arranged music: Y_DATA around entries 154–202. Entry 171 = Ken's stage (confirmed by ear).

## Module structure (zero6_usa.bin)
- 0x1F0080–~0x4C1750: the 68000 game program, statically translated to MIPS by Capcom.
  68k registers live in scratchpad at 0x70001100.. (0x1114 = work RAM base pointer).
- 0x4C1750–0x4E4C70: the Z80 sound driver, also translated. Registers at 0x70001000.., 0x1018 = Z80 RAM pointer.
- About 51 KB of native glue code, scattered (largest around 0x4B4000–0x4BD000, 0x4C0000).
- 69 calls go outside the module (into the main program / shell). These include kernel thread calls:
  0x1033E0 CreateThread(0x20), 0x1033F0 DeleteThread(0x21), 0x103420 ExitDeleteThread(0x24),
  0x103430 TerminateThread(0x25), 0x103500 SleepThread(0x32), 0x103510 WakeupThread(0x33).
- The 68000 task scheduler maps each task to a PS2 thread (stack 8 KB, created at 0x200368).
  A task switch at 0x1FFCE0 wakes the next thread, then sleeps itself.

## Shell interface: game descriptor at 0x1DC2B0 (the pointer to it is stored at 0x1DC078)
| offset | value | role / where the shell calls it |
|---|---|---|
| +4  | 0x1F4F50 | game init (called from 0x1CB764) |
| +8  | 0x4A51A0 | per-frame, 1st (0x1CA2E4) |
| +12 | 0x4A5250 | called from 0x1D0A64 |
| +16 | 0x1FFA10 | called from 0x1CB620 / 0x1CB8A4 / 0x1CB92C |
| +20 | 0x4E4D70 | per-frame, 4th (0x1CA320) |
| +24 | 0x1D0750 (shell) | per-frame, 2nd – generic CPS2 renderer? |
| +28 | 0x1D09D0 (shell) | per-frame, 3rd – generic CPS2 renderer? |
| +32 | 0x4E4960 | sound init (main program 0x156708 / 0x15688C) |
| +36 | 0x4E4A80 | sound tick (0x1568EC) |
| +40 | 0x4A3BB0 | takes arg |
| +44 | 0x4A3AE0 | takes 2 args |
| +48.. | 0x904000, 0xCE5800, 0x1065800, 0x121AC00, 0, 0x1391800 | graphics banks in RAM |

Per-frame order (shell function 0x1CA2D0): +8, +24, +28, +20.

## Translator (tools/translate.py)
- About 9,300 functions plus 340 extra entry points found from jump tables. Compiled switch tables are resolved.
- Checked against an independent interpreter (tools/difftest): 9,569 of 9,644 entry points identical on save-state
  memory. The rest are out-of-context artifacts or too long to run in the test.
- Unknown call targets found at run time can be added to tools/extra_entries.txt (one hex address per line).

## Video (verified by rendering the save-state frame)
- The game keeps CPS-A/B register equivalents at 0x862100, as native LE16 values with bases as 32-bit EE pointers:
  +0 ?, +4 layer base 0x820000 (8x8 tiles), +8 scroll2 base 0x824000, +12 layer base 0x828000 (32x32 bank tiles),
  +16 row-scroll 0x82F800, +20 palette 0x82C000, then X/Y scroll pairs at +24.. (6 halfwords).
  Layer control 0x862146 (0x390E in the save state). Sprite table pointer at 0x862180 (0x810000), offsets 64/16 at 0x862188.
- Video RAM is native LE16 in standard CPS2 formats (sprites 4 words: x|prio, y|code-hi, code, attr; palette 0xBRGB).
- Palette groups (colour index base): sprites 0x000, 8x8 layer 0x200, scroll2 0x400, 32x32 layer 0x600.
- Tiles: slot 1 = X_DATA 529 decompressed (raw 4bpp). 8x8 tile = slot1 + code*32, 16x16 = slot1 + code*128.
  32x32 tiles: stage bank (slot 5, e.g. 535) record 2. Table entry 0 or code out of range = blank tile.
  Sprite code = code | ((y & 0x6000) << 3); bank slot = code >> 16 (0:527, 1: raw slot 1, 2:530, 3:531 Cammy), record 1.
- Draw order matching the PCSX2 screenshot: 8x8-tile layer (skyline here), scroll2, 32x32 layer, sprites.
  How this follows from the layer-control word is still to be confirmed; per-sprite priority masks are not done yet.
- Raster split: the shell builds two register snapshots, calling descriptor +12 at the split line.
- tools/render_savestate.py: prototype renderer (Python) for the save state.

## Runtime (first boot: QSound notice, CAPCOM logo, intro, title, attract mode)
- Translated: the Gold module plus the ~400 Anthology functions it reaches (main program SLUS_213.17 + sub_usa.bin).
  Hand-written (src/hle.c, src/kernel.c): kernel syscalls, SIF/IOP calls, interrupt on/off, 3 GS packet builders.
  tools/hle_entries.txt forces a function to be hand-written (0x1076B0 sceSifCallRpc).
  tools/extra_entries.txt adds call targets found at run time (shell callbacks 0x12B220, 0x12B2A8, 0x154680).
- Kernel: threads are coroutines (ucontext on Linux, fibers on Windows), priority scheduling, Sleep/Wakeup,
  Suspend/Resume, ChangeThreadPriority, semaphores. 0x1040B0 = "in interrupt handler?" -> must return 0.
- Boot sequence used: sound init (desc +32, 0x4E4960), game init (+4, 0x1F4F50).
  Each frame: +16 (0x1FFA10, runs the 68000 tasks for one frame), +8, +20, sound tick (+36).
- Layer order: CPS2 rule — layer-control fields at bits 6/8/10/12 give the order bottom->top
  (1 = scroll1 8x8, 2 = scroll2 16x16, 3 = scroll3 32x32, 0 = sprites, drawn last for now).
- Still temporary: seed.bin = Anthology data/bss from the PCSX2 save state. Graphics banks are fixed to
  the save state's set (527, 529 raw, 530, 531, 535); the game's own bank loading is not hooked up yet.
- Not done: input, sound, raster split (+12), row scroll, sprite priority masks.

## Input (playable build)
- Pad words: P1 at 0x19E6A8, P2 at 0x19E704 (u16, PS2 pad bits with bytes swapped, 1 = pressed).
  Read only when byte [*(0x19E440)+36] != 0. Bits: up 0x1000, down 0x4000, left 0x8000, right 0x2000,
  LP 0x80, MP 0x10, HP 0x08, LK 0x40, MK 0x20, HK 0x02, coin 0x100, start 0x800.
- desc +8 (0x4A51A0) = vblank: copies the pads into the arcade input bytes (mapper 0x4A3C70 -> 0x862190..0x862195,
  active-high) and runs 0x1FFD70. Frame order now: pads -> +8 -> +16 (68000 tasks) -> +20 -> sound tick.
- 0x86219C..E = DIP-style settings (defaults FF FF FE, getter desc +40).
- The PS2 main thread is ID 1 (the shell stores it). Kernel now gives the host thread ID 1.
- Shell heap (e.g. 0x19D0000-0x19DA000: settings, per-character palettes copied into the game by glue 0x4B9690)
  is now included in seed.bin. Without it, player palettes came out black.

## Known issues / next
- Asset loading by the Anthology program (per-stage/per-character graphics and data) is not emulated yet:
  the stage object (0x808800) gets invalid states on stages other than Ken's (bad jump-table index at 0x2E27E0).
- Sound, raster effects, row scroll, sprite priority.

## Asset loading (resolved: nothing dynamic)
- sub_usa data holds a static per-game definition list (names "Street Fighter Zero 2 Dash", ...). Gold's entry
  (around 0x1DBA14, pointed to via 0x1DC040 -> 0x1DC050) lists fixed files: X_DATA 527 -> 0x904000,
  529 (compressed) -> 0xCE5800, 530 -> 0x1065800, 531 -> 0x121AC00, 535 -> 0x1391800, plus sound files
  (archive kind 1, idx 250/251) -> 0x140CC00 / 0x145CC00. The shell copies these addresses into descriptor
  slots (code at 0x1D05A4..). The runtime already loads exactly this set. Bank 534 belongs to another game.

## Sound path (next)
- Translated Z80 driver talks to Q-Sound through main-program functions:
  0x1594F0 (data high byte), 0x159510 (data low byte), 0x159530 (register -> write; calls 0x159540).
  0x159540(reg, data) decodes Q-Sound registers (0-127: 16 channels x 8; 128-143 pan; 186-201 ...).
  Plan: intercept 0x159530 and drive a PC Q-Sound mixer (samples = X_DATA 533).
- Arranged music: glue routes music through the PS2 sound library (0x155xxx) as ADX streams from Y_DATA.

## Sound effects (first version)
- 0x159530 is hand-written (tools/hle_entries.txt): register = a1 & 0xFF, data = word at 0x1A4F80.
- src/qsound.c: HLE mixer at 24038 Hz. Per voice: reg0 bank (applies to NEXT voice), 1 address, 2 rate (4.12),
  3 phase (16-bit fraction, driver writes 0x8000 at note start), 4 loop length, 5 end, 6 volume (max seen 0x1FFC);
  0x80-0x8F pan (centre 0x120). Output = (sample<<8) * vol >> 14, constant-power pan.
  Not emulated: echo (0x93, 0xD9), regs 0xBA-0xC9 and filter/other regs 0xCD-0xE7.
- Samples = X_DATA 533 as-is (arcade Q-Sound samples, reordered for this build).
- Attract mode is silent (demo sound off), sound appears from the mode select / match onward.
- Tested on Windows: voices, hits and announcer sound right (2 matches played). F9 test tone works.
- Known: the score count-down tick and the character-select sound are muffled/odd. Likely causes: echo/filter
  registers (0x93, 0xBA-0xC9, 0xD9+) not emulated, or a short looping sample whose loop/phase handling differs.
- Build note: Windows C headers have no M_PI; use literal constants.

## Status after first playtests (Dec 10)
- Input latency: user reports no perceptible delay (better than arcade). Run-ahead dropped unless lag appears.
- Visible graphics issues (screenshot, Ken's stage): sprite vs. layer priority wrong (fighters/crowd/HUD
  overlap order), a black block where the deck floor should be at bottom-left (scroll2 coverage / raster split
  or row scroll), jumping fighter drawn over the HUD name.
- Priorities next: arranged music (ADX), then sprite priority + raster/row scroll, then remove seed.bin,
  then the countdown/select sound, then a full mode pass.
- Playtest 2: Cammy fully works (moves, voices). Gameplay otherwise spot-on.
- BUG: Guy flies off-screen at the left end of his stage. Suspects: the invalid stage-object state seen earlier
  (bad jump-table index at 0x2E27E0, object 0x808800) or a translation bug in edge/camera clamping.
  Plan: reproduce headlessly on Guy's stage, compare the object's state with the original logic.
- MISSING SOUND: character-select cursor tick. Likely not Q-Sound: the glue calls 0x14B3A0/0x14B3E0/0x14B420/
  0x14B460 -> 0x155C60, the PS2 sound library (SPU2). X_DATA has PS2 sound banks ("MOMO"/"IECSsreV" entries).
  Those menu sounds need their own small player. The muffled count-down tick may be the same path.
- FIX (session 3): setjmp/longjmp. 0x119F48/0x119FA0 in SLUS_213.17 are libc setjmp/longjmp. The 68000
  translation uses them to abandon a player's state routine and re-dispatch (setjmp at 0x2D7E50, 0x2D8800,
  0x2E2780; longjmp at 0x2E2660, 0x2E28C0, 0x2E69D0). Translated longjmp only restored registers and
  returned, so execution fell through into the rest of the aborted routine: invalid player states
  (byte +0x208 = 6/14/16) dispatched through null jump-table entries at 0x4EDDB8. Now the translator pairs
  each MIPS jmp_buf with a host jmp_buf (rt_jmpbuf/rt_longjmp in kernel.c), so longjmp unwinds properly.
  Likely cause of Guy flying off-screen. Needs confirming in play.
- FIX: thread slots. ExitDeleteThread left slots T_DEAD forever; after ~18000 frames (5 min of attract)
  all 62 IDs were used, CreateThread failed and the game deadlocked. Dead slots are now reused.
- extra entry 0x420D20 (empty rts routine reached through a 68000 pointer table).
- Training mode: select P1, ism, dummy (cursor starts on Ken), then a stage select. Guy's stage = 1st "U.S.A.".
- FIX: sound files. Runtime loaded X_DATA 532/533 (another game's Z80 program and samples). The real save state
  matches 250/251 byte for byte. With the wrong tables the driver started the select cursor tick at address 0,
  volume 0, so it was silent, and other effects (score count-down) used wrong samples. Now 250/251.
- ARRANGED MUSIC (session 3): the glue (0x155180 etc.) drives CRI ADX: ADXT_StartAfs(handle, 1 = Y_DATA, file).
  Public ADXT wrappers (lock 0x125AF0 / unlock 0x125AF8): StartAfs 0x134808, Stop 0x131C68, Pause 0x1339F8,
  SetOutVol 0x132A70 (0.1 dB), SetOutPan 0x132750, StartSeamless 0x12AAB0, StartMemIdx 0x134C48. These are
  hle_entries now, handled by src/adx.c (type-3 ADX decoder, v3/v4 loop points, streaming ~1 s ahead).
  src/audio.c mixes Q-Sound (resampled 24038 -> 48000) + music (gain 0.6). Seen: 191 menus (looped), 192 VS
  jingle, 186 Zangief? stage, 171/173/176/179/182/185 stage themes in attract, 190 jingle, 0 = 1 s silence.
  Files are unencrypted (flag 0) 48 kHz stereo.
- GRAPHICS (session 3): CPS2 object registers sit at 0x862180: obj base (32-bit), 0x862184 = 0x807D,
  0x862186 = layer priority (0x400004 on CPS2, e.g. 0x6421), 0x86218A/C = X/Y offsets 0x40/0x10.
  CPS-A order after scrolls: +36..+42 star scrolls, +44 row-scroll offset, +46 video control (bit 0 = row scroll).
  Row-scroll table base = REG+16 (0x82E000). Line y uses entry (y + 32 + offset) & 0x3FF for scroll 2.
  Sprites: priority = X bits 13-15; a pixel shows only if the topmost layer pixel has lower priority;
  priority 0 never shows; later table entries are on top (MAME cps2 primasks / 0x80000000).
  Fixed: crowd over fighters, missing HUD parts, select grid, black floor block on Guy's stage.
- Front end (session 3): pause (P / pad Select), soft reset (R / Start+Select) = restore boot snapshot of RAM +
  scratchpad taken at end of game_load, k_reset (drops game threads/fibers), qsound_reset, adx_reset, game_boot.
  V-sync on by default: lockstep 1 game frame per refresh on 58.5-61.5 Hz displays, clock-paced otherwise.
  Audio amount per frame follows measured refresh, nudged to keep ~3 frames queued. No coin needed (free play).
- FRONT-END MENUS (session 3, solved): Option and pause menus are Gold module code (state machine 0x4B9FB0)
  drawn through the Anthology shell. The module registers a draw callback with 0x14A980 (stored at
  *(0x19E448)+1208); the shell calls it while rendering (0x14A370). Callbacks print menu tables
  (0x4B90C0: 12-byte entries flags/colour/x/y/string, Shift-JIS, colours at 0x4FBC30) with the shell text API:
  0x150250 size, 0x150270 pos, 0x150290 colour, 0x150340 print. Coordinates are 640x448.
  Font: 2 bpp MSB-first 20x20 glyphs in JIS order (index = (row-1)*94 + col-1), state block 0x1A0CB0
  (+8/+12 size, +40 data, in the seed heap). We call the callback each frame, HLE the text API into
  src/overlay.c and draw a 640x448 overlay. Shell flag *(0x19E440)+43: 2 = darken picture (alpha 0x60).
  Pad structs 0x19E6A0+92n: +8 held, +10..14 history, +16 pressed edge, +20 auto-repeat (+22 counter);
  the menus (and Start -> pause) need +16. Missing: grey frame box / logo behind option screens, menu SE
  (PS2 sound library 0x14B3A0.. not implemented).
- Menus close properly: the shell clears the draw callback (+1208) at the start of every frame (0x1CB54C);
  open menus re-register it. game_frame now does the same.
- Button icons: 0x14AEE0(id, x, y, w, h) draws a sprite from texture archive "MOMO" at 0x1B9A000 entry 0
  (256-wide RGBA5551; icons Circle, Triangle, Cross, Square, L1, R1, L2, R2), UV rects at 0x17EBA0. HLE -> overlay.
- Pads now pass all 8 PS2 buttons by physical position; the game's Controller Settings choose the actions.
- Quit to collection menu (pause > Quit > Yes, and Start+Select in game) sets shell byte *(0x19E440)+29.
  The real shell then leaves the game (0x1CB654 path); with no collection menu here, game_frame soft-resets.
  main.c also hides Start/Select from the game after its own Start+Back reset until both are released.

## PS2-side sound effects (open: Cammy voices, menu cursor/confirm sounds)
- Sound-command interceptor 0x4E5090: code (halfword 0x783602, < 0x1200) indexes 8-byte table 0x4FD320.
  type (byte0 & 0x7F): 1 = arranged BGM (ADX ch0, file = b4 | (b6&0x7F)<<8, vol b5) [done];
  2 = ADX ch1 via 0x155300 (file b4, partition from *(*(0x1DC040))+120); 3 = PS2 SE ch0;
  other = PS2 SE ch2+. SE path: 0x155C60(0x783600, ch, b4, b5, b6) -> 0x155C30/0x155C20 -> 0x1522A0
  (note-on with volume/pan) and 0x1560B0 (voice bookkeeping, table 0x1A2500, 16 x 16 bytes).
- Cammy is not in arcade Zero 2 Alpha, so her voices are not in the Q-Sound data (X_DATA 251).
  (532/533 = another game's Q-Sound set; with them Cammy happened to have voices.)
- Sound banks: X_DATA "MOMO" packs, 4 sub-files: [0] Sony HD header (IECSsreV/SCEI Vers), [1] table,
  [2] BD = PS2 ADPCM (VAG) sample data, [3] small extra. Packs 314-346; 200-202 are "PS2D" (other).
  In the Cammy-vs-Ken save state, SPU RAM held the BD data of packs 344, 345 (big, probably common)
  and 346. Next: parse HD (programs/tones/samples), decode VAG, map 0x1522A0 args, mix at 48 kHz.
- FIX: libc vfprintf (format switch at 0x11B770: lui/addu/lw off(base)/jr, table 0x185740) was not recognised
  as a local switch, so sprintf with %d jumped to unknown targets (0x11B850/0x11B858) -> garbled numbers in
  menus and a deadlock in the sound test. translate.py now handles the folded-offset table form.
- Sound test: entries 0x01-0x3F of table 0x4FD320 = arranged tracks Y_DATA 170-229 (0x3B/0x3C type 0 =
  Q-Sound original, 0x3E/0x3F = Y_DATA 0 silence). Y_DATA 189 (59 s, looped) is referenced by no entry;
  probably Cammy's theme, chosen some other way. Check in a Cammy stage.
- Game mode byte 0x805600: 0 Arcade, 1 Versus, 4 Training. Player structs 0x808400 / 0x808800: +130 character
  (30 = Cammy), +165 = 1 when the CPU controls that side. Select cursors: objects 0x80B600 (P1), 0x80B680 (P2),
  byte0 = 1 and byte2 = 7 while choosing.
- Music choice 0x2A4450: stage -> code table 0x4EB6E0; in Arcade only, CPU-side Cammy -> code 0x3D (Y_DATA 229).
  game_music_override(): Versus + human Cammy vs CPU -> 229 in place of stage themes (Y_DATA 170-188).
- Input: keyboard = P1, controller 2 = P2; R3 toggles controller 1 -> P2. Cammy: highlight Bison, Start x2.
- Cammy fight capture (Arcade, Cammy vs Sagat, Spiral Arrows): intercepted codes 0x41, 0x46, 0xDC have type 0x2B
  (PS2 SE path, ch2+): table bytes 4/5/6 = (0x0A, 0x60, 0x10), (0x0B, 0x60, 0x10), (0x01, 0x40, 0x10)
  -> sample/index, volume, pan(?). Codes 0x40-0x45 are the same kind. Other codes in the fight are type 0
  (arcade Q-Sound). Earlier builds with X_DATA 532/533 gave her voices only by coincidence.
- Test recipe: select Cammy = highlight M. Bison, press Start twice. Harness script:
  360:800 500:80 860:4000 910:4000 960:4000 1010:2000 1060:2000 1100:800 1130:800 1250:80
  The .01 save state on disk was later overwritten by an option-menu state (ss_opt1).
- PS2 SOUND EFFECTS (session 3, done): IOP runs Sony libsd/modhsyn/modmsin. EE queues commands with 0x147570
  (code = flags<<24 | port<<16 | effect<<8 | key, vol, pan, t0); ring 0x19E030 -> 0x1482C0 -> RPC.
  Port effect tables at 0x1A1400 + port*0x208 (8-byte header + 128 x {valid, pan-override, key, next}).
  Gold banks: port 0 = pack 345 (124 sets, common), port 1 = 346 (menus; cursor = effect 2, confirm = 3),
  ports 2-4 = 344 (Cammy voices, 27 sets). Effect N = sample set N (programs walk the sets in order).
  src/spu.c: HLE 0x147570 key-on, HD parse (Head at 0x10: prog 0x24, sset 0x28, smpl 0x2C, vagi 0x30),
  PS-ADPCM decode, 24 voices, mixed at 48 kHz (gain 0.8). Key/pitch field ignored (samples play native).
- Cammy voice mapping (by ear + harness): request 11 intro/taunt=line 06, 9 Cannon Spike=04, 10 Spiral Arrow=05,
  1 light hit=02, 3 heavy hit=03, 0 KO=00. Rule for >= 9: key = request + 7 (program keys 12.., set 23 skipped).
  Confirmed by user: 10 = K throw, 11 = P throw + Hooligan throw, 16 = salute win pose (Bison appears),
  00 = KO (01 unused). Lines 08, 13?, 15, 17-22 are unused leftovers (SF vs X-Men); no other taunts.
  Lines 25/26 (Bison laugh / Psycho Crusher) are never requested; Bison's voice comes from Q-Sound.
- Q-Sound: src/qsound.c is a port of Capcom's own PS2 mixer (register handler 0x159530, mixer 0x159820):
  48 kHz sample-and-hold, step = rate * 8.0321283 (16.16), pan table 0x1A4EF0 (33 steps), gain (tab*vol)>>8,
  out += (s8*gain)>>6. Echo level (0xBA-0xC9) is stored but never used; echo/filter regs ignored. So the PS2
  has no Q-Sound echo or 3D filter. Differences kept on purpose: 32-bit sum + clip (PS2 wraps), MAME stereo order.
- Settings: system data block 0x19D1000-0x19D3FFF (pointer at 0x19E438). Game options at +0x1CAC (difficulty,
  damage, ...), button setup around +0x60. Copied to the 68000 side at boot (0x8080A0). Saved to settings.sav
  1 s after a change, loaded before game_boot. Shell byte 35 = card request from SAVE/LOAD (2 save, 1 load).
- Arcade Q-Sound engine (qsound.c, F4 / arcade_sound=1): port of MAME qsoundhle (superctr, Valley Bell, BSD-3).
  Needs dl-1425.bin next to the exe (first 0x2000 bytes, little-endian words; pan table 0x110, filters 0xD53+95n).
  Game sets mode 1: filters 0xDB2/0xE11 (95 taps), delays wet 0/0, dry 0x2E/0x30, echo fb 0x27FF, end 0x7FF.
  Runs at 24038 Hz, sinc-resampled to 48 kHz; both engines always run so F4 switches seamlessly.
  Level matched to the PS2 engine (qsound_arcade_gain 0.93). ADPCM voices not emulated (unused, volume 0).

## seed.bin removed (2026-12-17)
- The PCSX2 save state is no longer needed. src/boot_state.c (made by tools/gen_boot.py from the old seed) sets up
  the Anthology start-up state the game uses, applied in game_load right after the Anthology program and driver:
  copies from data already in memory plus ~6.5 KB of plain values (addresses, flags, settings defaults).
  Areas: shell globals 0x19E000-0x19EC00, driver work area 0x1DBE40-0x1DC800, shell heap 0x19D0000-0x19D8000
  (shell struct, the 12 KB settings/save block at 0x19D1000 with its backup at 0x19D4000, loader queue);
  Gold also 0x1A2000-0x1A2C00. Upper also loads X_DATA 390 unpacked to 0xB04000.
- Verified against the old seed build, frame for frame: scripted fight to 3300, 9000 frames of attract, and three
  20000-frame random-input runs (menus, modes, versus, stages, intros). All identical, both games.
- Gold: the save block keeps Cammy unlocked, as in the user's state.
- Follow-up: the option and pause menus need the Anthology's menu font and button icons, which the old seed held:
  SYSDATA.BIZ (ISO root, unlz_words) unpacked to 0x1A51000 (0xBEA00 bytes) and X_DATA 193 unpacked to 0x1B9A000.
  Both are loaded from the disc in game_load; the font state (0x1A0CB0) is in the boot table (area 0x1A0000-0x1A3000).
  Checked with the overlay drawn (OV=1): pause menu, OPTION MODE, SOUND OPTION, CONTROLLER SETTINGS and the
  random-input runs all identical to the old seed build.

## Defaults from the user's setup (2026-12-18)
- boot_state.c's settings block (0x19D1000-0x19D3FFF) now comes from the user's settings.sav (gen_boot.py with
  SETTINGS=...), so a fresh install starts with those options. Checked: new build without settings.sav = old build
  loading that settings.sav, frame for frame over three 20000-frame random runs.
- Volume rebalanced so the user's levels are the new 100: Gold arcade x0.85 (sfx gain 1.785), PS2 bank x0.8
  (spu_gain 0.536); Upper music x0.7 (0.665), arcade x1.2 (2.52), announcer x1.2 (0.444).
