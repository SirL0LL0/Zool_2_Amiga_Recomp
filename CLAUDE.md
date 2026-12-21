# Zool2_AMIGA_Recomp - Zool 2 (Amiga, Gremlin 1993) recompiled for PC, with real 16:9

Notes for Claude, started 13/12/2026. Reply to the user in Italian; **everything in the repository is in English**
(code comments, notes, commits, README, release notes). Short commits, no prefixes. Commit only when the user asks.
No personal paths (user name) in committed files. Never put the original game files in the repository.

Sister project: Zool 1, `E:\ESPERIMENTI\Zool_AMIGA_Recomp` (public: SirL0LL0/Zool_AMIGA_Recomp). Its CLAUDE.md
(Italian) records every technique and pitfall: self-modified immediates, `ZOOL_SMC`, interpreter comparison, manual
sprites, copper timing, 16:9 tile engine, 50 fps objects, jump filter, savestates, high scores.

## Goal
One native Windows executable, `Zool2Recomp.exe`, that recognises the version from the file (IPF/CUE), runs the
recompiled 68k code on the Amiga hardware reimplemented in C, with the recomp-ui launcher, real 16:9, enemies at
50 fps, jump on a button, savestates, cheats, saved high scores; then a GitHub release.

## Media (originals/, ignored by git) - details in documentation to write
| Version | Files | CRC32 | Boot |
|---|---|---|---|
| `aga` | (AGA)[0415] Zool2AGA_Disk1/2.ipf | 14D753D4 / 3DA01E1A | AmigaDOS "z2d1"/"z2d2", startup-sequence `z2` (RNC-packed hunks) |
| `aga_cc` | (AGA)[Commodore Combat][2427] Zool2_Disk1/2.ipf | C1101001 / 193355D6 | same files, `z2` is another build (+104 bytes, shifted addresses) |
| `ecs` | [1111] Zool2_Disk1/2.ipf | 6C006EA5 / FECE9BCC | custom bootblock + trackloader, Zool 1 track format, 12 sectors/track |
| `cd32` | (Europe) and (Europe) (Alt) .cue | 2AAB4031 / 418C2812 | ISO9660, `zool2` (plain hunks, **2313 symbols**), CDXL anims/z2ham.xl, audio tracks 2-10 |
The two CD dumps have identical files. The CD32 has an extra world (disk1/pap*), and starts there.

## Structure
- `game/z2_media.c` - IPF reader, AmigaDOS (OFS) and custom-track decoding, ISO9660, hunk loader + RNC ProPack 1,
  ECS loader decompressor, memory images and their patches (manual protection), the runner's `amiga_disco_*` API.
  Layout (2 MB): fake OS below $10000, stack $FF00, hunks from $10000 on 4 KB boundaries; AllocMem from $1A2000.
  ECS: 1 MB image, game unpacked at $80002 (the loader's 1 MB-chip build).
- `game/z2_os.c` - fake AmigaOS (exec, dos, graphics, lowlevel, nonvolatile, cd.device, input.device; level 3 server).
  Library calls land on empty jump tables -> dispatch miss -> `z2_os_call`. `Z2_LOG_OS=1` logs every call.
- `game/z2_spec.c` - GameSpec: start-up, `z2_hook` (hooks, also used by the interpreter), misses, `Z2_COPPER=frame`.
  ECS: `$97BEC` (sector reader) replaced by a copy from the decoded tracks; disk swaps from the caller of the
  disk-ID read in GET_DISK (return $92B18 waits for ID $7FEB = disk 2, $92A66 for $100 = disk 1; they were swapped
  until 20/12/2026: the game stopped on "PLEASE INSERT DISK 2" after world 1). `Z2_LOG_DISK=1`.
- `game/z2_musashi.c` (fallback interpreter, 68020; adds new code to `game/discovered_<v>.toml`), `game/z2_kit.c`,
  `game/z2_debug.c`, `game/z2_profile.h` (launcher profile), `game/game_<v>.toml`, `game/immediates_<v>.txt`.
- `tools/z2_image.c` (image of a version, for the build), `tools/dis68k.c` (Musashi disassembler:
  `dis68k <img> <base> <from> <to> [68020]`), `tools/z2_symbols.py` (CD32 symbols -> other versions by matching
  disassembly: build/aga_symbols.txt etc.), plus Zool 1's floppy.py, crc_immagine.py, bmp_png.py, striscia.py.
- `amigarecomp/` - recompiler and runner copied from Zool 1: comments and messages translated to English (21/12/2026,
  machine code checked identical, frames identical), identifiers and env variables still Italian. Runner changes:
  `game_print_misses`, `z2_mem.bin`, `Z2_SKIP_INTRO`.
- `external/` - m68k-recomp-core 53fc7b4, recomp-ui cfe7c0d (branch amiga, SirL0LL0 fork: keybinds.ini path), Musashi 313ebf1.
- `media/` - README screenshots (media/screenshots) and Quiver catalog art (media/quiver: capsule 600x900, header
  920x430, hero 1920x620, logo 512 transparent, icon 256 + icon.ico, also the exe's icon via game/z2.rc), made from
  headless captures (logo = the title's ZOOL 2 with its background keyed out).

## Commands
```
$env:PATH="$env:LOCALAPPDATA\retcomm\toolchains\cmake-clang-v1\latest\bin;$env:PATH"
cmake -S . -B build/cmake -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release -DZ2_SDL2_DIR=<SDL2 devel>
cmake --build build/cmake
```
Versions are built when their media exist (`Z2_MEDIA_AGA`, `_AGA_CC`, `_ECS`, `_CD32`, default paths in originals/).
Tests without window (from a subfolder of build/cmake with SDL2.dll): `AMIGA_QUADRI=n AMIGA_SCATTA=k[:from]
Zool2Recomp.exe <disk or cue>`; inputs `AMIGA_INGRESSI="f:1100,j2:1200,j0:1206,..."` (f fire, j joystick 1 up 2 down
4 left 8 right, S<scancode>:frame/length a PC key, e.g. S226 Alt = Jump). Into level 1 (AGA, ECS), 4 downs to START
(the INERTIA row is the 4th): `f:1100,j2:1200,j0:1206,j2:1230,j0:1236,j2:1260,j0:1266,j2:1290,j0:1296,f:1340,f:1500,
f:1900,f:2300` (CD32: one more down, MUSIC TEST row, Z2_SKIP_INTRO=1; aga_cc: about 150 frames later).
The headless tests read the exe folder's config/ (cheats.ini, controls.ini, graphics.ini): force Z2_NO_CHEATS=1,
Z2_NO_INERTIA=0, Z2_SKY=0 for reference runs (with the user's no inertia the run in level 1 takes another path).
In-game menu pictures: `AMIGA_FINESTRA_NASCOSTA=1 AMIGA_MENU_APRI=<frame> AMIGA_FOTO_MENU=3 [AMIGA_MENU_GIU=n] ...
--senza-launcher` writes foto_menu.bmp and exits. `Z2_INTERPRET=1` everything on Musashi.

## State (13/12/2026)
All four versions boot through intro, title, options, character select into level 1 (AGA "Swan Lake", CD32 its
extra world). Not committed yet.
- Runner: the copper follows COPJMP1/COPJMP2 strobed by itself (Zool 2 ECS draws its top and bottom bars with
  copper "subroutines": COP2LC = snippet of manual-sprite MOVEs, COPJMP2; the snippet returns the same way).
- ECS in game: bars OK; no hill/cloud background layer as on AGA (its copper only does the sky gradient: probably
  the A500 original, to verify on WinUAE with the user's permission).
- CD32: CDXL intro (z2_cd32_intro in game/z2_os.c: blocks of 25584 bytes, 12 fps, mono audio at 12007 Hz plus 1000
  bytes of padding; `Z2_SKIP_INTRO=1` skips it); CD audio works: level music = track world+3, track 2 for world 7 (the
  CD-only world, first); the game replays a finished track (CheckIO).
- **Game loop pace** (game/z2_spec.c, game_loop_pace): SYNCRO (AGA/aga_cc $110A8, CD32 $1189A, ECS $80580) does not
  wait for a VBlank, only for the beam at line $122 after clearing the VBlank counter SWITCH_CNT; the recompiled turn
  ended in the same frame and the game ran ~12x too fast (the level timer showed it).  Hook: no VBlank since the last
  turn -> wait for the next frame.  `Z2_FREE_LOOP=1` disables it.  Check: the level timer T drops 1 per 50 frames.
- CD32 intro: at its end the system DMA ($83F0) is restored (the game expects copper and blitter on; without, the
  screens after the intro stayed black/blue).
- Screenshots (AMIGA_SCATTA) save the whole 512-pixel framebuffer: the 4:3 picture sits on the left, the window
  shows only the visible part.
- tools/compare_interpreter.py (native vs Z2_INTERPRET=1): differences are timing (loading lands on other frames,
  the random seed $35D52 comes from VHPOSR at $26EA4), not self-modifying code so far: no exact comparison as in Zool 1.
- Runner: the copper list a frame shows is COP1LC as it was at the last vertical blank (s_cop1_quadro in
  amiga_hw.c), as on the hardware, except COP1LC written by an interrupt handler (the VBlank servers installing the
  next list: shown at once, as before - otherwise one more frame of the old list overwrote the colours set after it:
  black GET READY, dark stage picture) or a COPJMP1 from the CPU.  Before, a list written by the main program showed
  in the same frame: ECS flashed garbage between stage screen and GET READY, before the end picture, doubled
  LOADING/GET READY texts (the game writes COP1LC, then CLRPALET waits for the blank).  z2_wide uses
  amiga_hw_cop1lc_quadro() for the frame's display.  Checked: AGA/aga_cc/CD32 frame-identical to before (boot to
  level, stage skip, CD32 intro); ECS only the garbage frames changed.  `AMIGA_COP1_SUBITO=1` = the old way,
  `AMIGA_HASH=1` prints a hash of every frame (compare two runs).
- Runner: bitplane DMA switched on by the copper after DDFSTRT does not fetch that line (the AGA game area's line $3A
  stays empty, planes from $3B; before, the ring wrap showed one wrong line); a WAIT for a position already passed
  does not move the copper "pen" back.

## 16:9 (all four versions done, 13/12/2026) - game/z2_wide.c
416 x 256: columns -3..23 of the tile map.  The engine (CD32 symbols): buffers A/B shown in turn, C the clean background
(UNDRAW copies from it); 4 interleaved planes, plane-line 48 bytes ($C0 a line), a ring of 272 lines ($CC00), buffers
$CC10 apart sliding 2 bytes per 16 px (map column m always at word m).  In 16:9: plane-line 60 bytes ($F0, $FF00, buffers
$FF10 apart from $15C930), columns -3..-1 in the tail of the plane-line before, objects from BUFF_PTR - 12 (hooks after
the game's "-6").  41 immediates (game/immediates_aga.txt, table CONSTS_AGA): line/buffer/plane sizes, tile blit modulo,
objects' modulo/origin/right limit, buffer starts, on-screen checks of hearts/tokens/shots/PRO_BADETS/animated tiles.
DUMP_ROW/DUMP_COL in C in 16:9 (map edges repeat the border column).  Layout changes (also while playing, both ways)
at SCROLL_BUFF (to 16:9 when the game list $5F17A is on) or SCROLL_BUFF/UNDRAW/DUMPSPRITE (back to 4:3): buffers moved,
redrawn from the map, objects' restore lists dropped.  Runner: g_amiga_largo 48 on lines >= $3A, wide-line modulos
g_amiga_mod_largo ($B8 for PF1, PARA_WIDTH - 56 for the parallax, which wraps by itself); the top panel is widened by
mirroring its 8 outer columns (Z2_NO_WIDE_PANEL=1 to disable).  4:3 memory identical to before.
Tests: `AMIGA_FORMATO=1`, `Z2_TOGGLE_FORMAT=f1,f2` (flip at those frames), `Z2_LOG_WIDE=1`.
One table per version (wide_version_t: constants, variables, buffer starts 4:3/16:9, routines, hooks), sites found
from the AGA ones with tools/find_equivalent.py (disassembly with addresses masked; ambiguous ones by hand).
- CD32: 16:9 buffers at $1B0010/$1BFF20/$1CFE30 (after the 4:3 ones the last hunk at $180000 is in the way), so buffer
  A's start is in the table too (INIT_SCRO, INIT_SCRNS, the cheat at $116D0).
- ECS: game list $800 written straight into COP1LC (cop_loc 0 = check COP1LC), single playfield (both modulos $B8),
  playfield from line $2C; the program gives it 2 MB (start_game) and the 16:9 buffers are at $100010/$10FF20/$11FE30;
  objects are blitted one plane at a time: addi.w #$90,D1 ($8BC42) in the table, lea ($30,A0) x3 / lea (-$90,A0)
  fixed by hooks (h_extra).
- aga_cc: the engine and its data are at the same addresses as the original AGA (its code changes come after $26B00):
  same table (WIDE_AGA), immediates_aga_cc.txt = immediates_aga.txt.
- 16:9 starts only when MAINGUY_ON is set (Zool in the level: the ECS title uses the game list too) and ends when the
  list changes (not on death, which clears MAINGUY_ON).  4:3 identical to before on all three (memory/frames).
- NEXT_STAGE (the stage screen before each stage; AGA/aga_cc $24294, CD32 $251D6, ECS $934C2) goes back to 4:3 at
  its start: it sets up the screens and draws its picture while the layout was still 16:9, and the later change
  redrew the level map over it (garbage on every stage screen).
- END_SEQ (the game finished; AGA/aga_cc $23A94, CD32 $2492C, ECS $92C66): MAINGUY_ON stays set into the title
  screen, which uses the game list too (ECS title went 16:9, garbage): 4:3 from END_SEQ until the next NEXT_STAGE.
  Tests: `Z2_WORLD=n` (start world, over cheats.ini) + `Z2_SKIP` (ECS world 6 skipped -> the end in ~600 frames).
- ECS panel: score and high-score digits are manual sprites at $53/$5A/$62 and $C1/$C8/$D0 (14 px then 16 px: the
  first pair 2 px under the next), the bottom panel's timer too ($8E/$95); moved to $52/$C0/$8D in the panels'
  copper blocks ($A00-$1840, one per line; the next list is at $1854) every frame
  (z2_spec.c ecs_panel_digits; Z2_ORIGINAL_PANEL=1 keeps them).  AGA is even ($50/$58/$60).
- The bonus stage (the brick game) stays 4:3: its own routines draw and hit the bricks with the 4:3 layout (in 16:9
  the bricks broke half on one side, half on the other).  z2_wide.c on_bonus: BONUS_CS (set by INIT_BONUS, cleared
  at its end) AGA/aga_cc $22820, CD32 $2363E; the ECS has none, its bonus loop is hooked ($91A5A MAIN_BON's call,
  $91AA6 the end).  ON_BONUS ($311CB / $2A0D1 / $98707) only means "next stage is the bonus" (cleared at its start
  on the ECS).  Checked: ECS bonus with 16:9 set = pixel-identical to 4:3; AGA stays 4:3; CD32 not run.  Reached in
  tests with the game's CHEAT bit 3 (bonus every stage) patched into a savestate + Z2_SKIP.
Known: animated tiles (DRAW_FTILE) are not drawn in the 3 left columns.
Tools: tools/annotate.py (listing with symbol names), tools/render_buffer.py (a buffer from a memory dump to PNG).

Next: 50 fps objects.  Released v1.0 (21/12/2026, github.com/SirL0LL0/Zool_2_Amiga_Recomp).

## Controls, cheats, MUSIC AND FX, launcher (13/12/2026)
- game/z2_vars.c: per-version variables (game list, MAINGUY_ON, ZOOL_MOVE/FACE, ENERGY, LIVES, TIME, LEVEL_NUM, CHEAT,
  SKIP_STG's variables, the hook after the new game's world choice).  z2_in_level() = game list on and Zool on.
- game/z2_controls.c: Jump button, as Zool 1's filter.  A press is one jump: "up" while held, switched off once Zool,
  after rising in the air (MOVE 2: sliding up a slope does not count), falls or lands, until released.  A press stays
  held until its jump starts (at most 20 frames, not on walls): on slippery slopes (ZOOL_SLIDE, SLIPPY_CNT) the game
  jumps only after up is held ~12 frames, a tap did nothing (checked on the user's ECS savestate: egg bounce, ramp).  Landing at the top of the rise (map or platform objects such as the
  CD32 paper planes) jumps again in the same turn: ZOOL_COL lands Zool and RUN/STAND calls INIT_JUMP before the
  filter runs, as in Zool 1.  Hook on INIT_JUMP (AGA/aga_cc $14DF2, ECS $8421A, CD32 $15602): called from ZOOL_COL
  (return AGA/aga_cc $10DAA, ECS $8023E, CD32 $1157C) while this press has already jumped -> no jump (hook return =
  rts) and up off until release.  Other INIT_JUMP callers are the game's own (INIT_FALL, enemy stomps, spikes,
  bosses).  Checked on the user's CD32 savestate (jump onto a paper plane: lands and rides it).  Outside the levels (the
  game's menus) the Jump button does nothing, the d-pad moves.  On a wall (ZOOL_MOVE = 3) a press jumps off:
  "up" + the direction away from the wall (ZOOL_FACE != 0 = wall on the right) until Zool is 16 px away or 12 frames,
  also after a short tap (one frame of push was too little: Zool went straight up); pressed in the air up to 20
  frames before gripping it jumps off on arrival.  Zool's variables at fixed offsets from ZOOL_MOVE in every version:
  X_FORCE +$60, ZOOL_X +$74, ZOOL_Y +$76, JOYPOS +$90.  ZOOL_MOVE (ZOOL_ACTIONS): 0 stand, 1 run, 2 air, 3 grip,
  4 zoom, 5 slide, 6 punch, 7 skid, 8 sidekick, 9 crouch, 10 swap grip, 11 tumble, 12 flip.  Z2_LOG_JUMP=1.
  No inertia (the game's OPTIONS screen only, config/controls.ini, Z2_NO_INERTIA=1): standing, running, skidding, or
  in the air (MOVE 2) after leaving the ground himself, with no left/right held, X_FORCE is cleared after the frame
  (stops at once instead of skidding ~50 px); a jump off a wall keeps its push.  Never in TUMBLE (11, the BULB
  world's energy ball in the tubes: it moves only by X_FORCE/Y_FORCE, the bend tiles $17-$1A swap them; clearing
  X_FORCE stopped the ball after its first bend) or FLIP (12, the game's own forces).  On a wall (user's rule, 20/12/2026) only the down-away diagonal lets go; away alone does
  nothing and up-away climbs (the away direction is dropped, runner verso +-2, unless down is held: runner
  g_amiga_giu_premuto); jumping off is the Jump button's.  Checked on the slippery wall of AGA level 1 (Zool slides
  down there whatever is held, so climbing itself was not tested).  CD32: the blue
  button (CD32_JOYPAD: up off the walls) is the filtered up, not the raw Jump action (it bypassed the filter).
- game/z2_options.c: an INERTIA row in the game's own OPTIONS screen (as Zool 1), after the game's rows (floppy:
  row 3, CD32: row 4, START stays at row 5 and becomes the last marker): hooks on PRO_PNTR's up/down (subq/addq on
  MARKER_Y, applied at the fire test), its fire dispatch (the new row toggles, rts), DRAW_PNTR's lsl #3,D1 and
  DRAW_OPTS's rts (label and value with the game's WRITE_TEXT, text at $1A1F40 / ECS $1FF040).  Addresses per
  version in the file (aga_cc = AGA + $66 there).  g_amiga_in_gioco = in a level and not on a wall: there the d-pad's up is off when Jump has a pad button
  (runner), on walls and in menus it passes (the menus' up was off before: g_amiga_in_gioco was NULL).  The CD32 does
  the same by itself in CD32_JOYPAD (d-pad up only on walls, red button = up elsewhere).
- game/z2_cheats.c (cheats.ini, in-game menu, launcher Mods "Cheats"): infinite energy (ENERGY kept at the level's
  highest), infinite lives (>= 4), infinite time (bit 5 of the game's CHEAT low byte, which stops the timer), skip the
  stage (SKIP_STG's writes; Z2_SKIP=frames in tests; Z2_GAME_CHEAT=hex ORs bits into the game's CHEAT word, 8 = bonus
  every stage), start world 2-7 (LEVEL_NUM after the world choice; world 1 is
  the normal start, so it is not offered; 7 = CD32 only: its world 1 is the extra world).  The game's own CHEAT word: high byte bits 0-4 start world 2-6, low byte bit 0/1 10/20 lives, bit 2
  smart bomb, bit 3 bonus, bit 4 99%, bit 5 no time, bit 6 invincible.  Z2_NO_CHEATS=1 ignores cheats.ini.
- MUSIC AND FX on AGA/aga_cc/ECS (game/z2_sound.c, game/z2_music.c = Zool 1's ProTracker player in English): SOUNDS
  (AGA $311FE, ECS $9873A: -1 FX, 0 NONE, 1 MUSIC) wraps at 3 (image patch, z2_media.c), 2 is shown as "MUSIC AND FX"
  (text at $1A1F00 / ECS $1FF000).  A new game with 2 runs in FX mode, back to 2 on the options screen.  AGA loads the
  world's module at MUSIC_AD in every mode; the ECS only in MUSIC mode, so in FX mode ($93A9A) the module's sectors
  (table $93C46) are read and unpacked in C (z2_unmangle = the loader's scheme = ECS UNMANGLE).  Z2_LOG_MUSIC=1.
- Walls: the original's GRIP_ACT lets go with away or down-away and jumps off with up-away; here only down-away lets
  go (see above).  Jump = up-away: a tap gives the short jump (released at once, the game cuts the rise), held the
  long one (+51 px).
- In-game menu language: g_amiga_inglese (runner, from the launcher's language; AMIGA_LINGUA=en in tests), T(it, en)
  in amiga_glue.c / amiga_stato.c / amiga_menu.c / amiga_video_gl.c and game/z2_cheats.c.
- ECS LOADING screen: the sector reader takes time (8 sectors a frame, Z2_FAST_DISK=1 = instant) so "LOADING..." is
  seen while loading; after a stage load the game clears the palette (CLRPALET $9102C from $93718) and waits a second
  on the LOADING copper list (red bars stay, the text went black): CLRPALET is moved after the wait ($93780).
- Launcher (runner amiga_glue.c): versions in the table's order ECS (SPS 1111), AGA (SPS 0415), AGA Commodore Combat
  (SPS 2427), CD32 (one entry for both dumps, Europe and Europe Alt, identical files); disks searched in originals/,
  ../../originals/ (from build/cmake) and their subfolders relative to the exe folder (not the working directory),
  the last disk of each version remembered (disco_<version>= in config/settings.ini).  stderr lists the roster
  ("[launcher] version N").

## Ideas from griches/JamesPond2RobocodRecomp (GPL-3.0: ideas only, no code copied)
- Smooth motion: logic at 50 Hz, redraw at monitor rate from snapshots of camera and objects interpolated by alpha
  (whole pixels, snap on big jumps); the widescreen view redrawn from the game's own map and tiles, HUD pinned.
- In-game menu drawn by its own UI (pages Game/Save/Load/Levels/Display/Sound/Cheats/Controls, frosted pause
  background, save slots with thumbnails, level select, live picture preview), settings.ini written via .tmp+rename.

## From the WHDLoad slave 1.33 (Codetapper, changes by Hexaae; originals/Zool2_v1.33_AGA_1675.lha, read only)
Its ReadMe was compared with ours (19/12/2026).  Already here: MUSIC AND FX, Jump button (incl. its 1.30 wall fix),
one game turn per frame.  Checked and not present here: bobs drawn into the buffer on screen (we draw the picture
at the frame's end from the swapped list: in 16:9 0 of 900 frames showed the buffer being drawn), the flicker under
Zool scrolling down (not seen in a frame-by-frame descent), the black GET READY text (white here).  Done:
- runner amiga_ingressi.c: two opposite directions never reach the game together, the one pressed last wins.
- GET READY (z2_spec.c get_ready_wait): GET_READY's rts (AGA/aga_cc $24A76, CD32 $25A58) holds the screen 2 s, fire
  skips it (it flashed for 4 frames: the level load is instant); not in AMIGA_QUADRI tests unless Z2_READY_WAIT=1.
- Fading music before a load (z2_sound.c stop_fading_music): at START_DISK (AGA $28964, aga_cc $289CA) with MUSIC_ON
  negative (fading) the fade's end is done at once (MUSIC_ON 0, $78 = NULL_IRQ $110F2, MT_END AGA $280F2 / aga_cc
  $28158): the instant load overwrote the samples still playing.
- High scores (game/z2_hiscore.c): HISCR_TAB, 8 x (long score + 10-letter name) = $70 bytes, AGA/aga_cc $3120E, ECS
  $9874A (the CD32 stores the same with StoreNV); loaded the first time the game's defaults are seen, saved on every
  change to hiscore/<version>_hiscores.bin, not with a cheat on (z2_cheats_on: ours or the CHEAT word's low byte).
  Checked on ECS (score 200000 patched into a savestate, game over, name entered, HI 200000 in the next run).
- Smooth sky (game/z2_sky.c, pause menu "Cielo" after "Pixel", config/graphics.ini, Z2_SKY=1): the copper list of each picture is
  read (runner hooks g_amiga_colori_inizio / g_amiga_colori_riga in amiga_hw.c); successive values of one colour
  4..40 lines apart and within 3 steps of 12 bits are interpolated in 24 bits per line.  Only in a level; works on
  every version (AGA sky and hills, CD32; the ECS copper already steps almost every line).  The list is read with the runner's WAIT
  rules (a horizontal position from $D4 counts from the next line, past line 255 small positions are +256, a WAIT
  for a passed line does not move back; before, the ECS bottom panel's lines were read one line off), and a line is
  smoothed only if the copper left the segment's start colour there (on the segment's last line, its end): a wrong
  line (one band's old colour inside the gradient) was reported on ECS, not reproduced.  `Z2_SKY_CHECK=1` reports
  every line where list and copper disagree.  A colour written again with the same value is not an event (the lists set
  the colours again after line 255: that cut a gradient in two, one half flat, at a place moving with the scroll;
  seen jumping in ECS world 1).  The option sits with the runner's video options (menu group 2,
  amiga_menu_segna_video); `AMIGA_MENU_ELENCO=1` lists the pause menu's items when it opens.
Not taken: "Enhanced graphics" (pixels corrected by hand by Hexaae, data inside the slave: their work).

## Savestates (14/12/2026)
F5/F9 and the menu (runner amiga_stato.c, saves/state_N.sav) run only at the savestate point: SYNCRO called from
MAIN_RTN in the level's MLOOP (return address AGA/aga_cc $10D4E, CD32 $11520, ECS $801E2; game_loop_pace in
z2_spec.c), where the C stack is always MLOOP -> MAIN_RTN -> SYNCRO, and only in a level (g_amiga_stato_possibile =
z2_in_level, and not in the bonus stage: its own loop never reaches the point, F5 there now shows "only while
playing" instead of staying queued).  Before 14/12 amiga_stato_esegui was never called: F5 did nothing.  The C side (z2_state): the ECS
disk, z2_os_state (heap, VBlank servers, g_os_quadri, the CD audio track reopened at its position), z2_wide_state
(the layout), z2_sound_state (MUSIC AND FX mode; the C module restarts, ECS reads it again from the disk),
z2_cheats_state.  Tests: AMIGA_INGRESSI "W:frame" / "R:frame" (slot 1); checked in one process and across processes
on all four versions (16:9 too).  Path buffers must hold full paths (the exe folder): a 32-byte one truncated
saves/state_N.sav.

## Portable (user rule for every recomp)
Everything the program writes lives in its install folder (where the exe is), in subfolders, never in the working
directory, %APPDATA%, Documents or the registry: amigarecomp/runner/amiga_files.c (amiga_exe_dir, amiga_file(dir,
name), which creates the subfolder).  config/: settings.ini (was impostazioni.ini, still read once from the old
place), cheats.ini, controls.ini, the launcher's keybinds.ini and config.ini (g_launcher_keybinds_path /
g_launcher_config_path; its assets dir = the exe folder; external/recomp-ui launcher_binds.c changed so that
keybinds.ini follows g_launcher_keybinds_path - a change in the submodule, SirL0LL0 fork).  saves/: state_N.sav.  hiscore/: CD32 nonvolatile files
cd32_<app>_<item>.nv.  logs/: debug.log, messages.log, dispatch_misses.toml, error_*, debug_*, discovered_<v>.toml
when the source tree's game/ is not found from the exe folder.  Files the headless tests write on request
(AMIGA_SCATTA, AMIGA_QUADRI's quadro.bmp, memoria_fine.bin, dumps, AMIGA_WAV...) stay in the working directory.

## Caution
- Delete only with `Remove-Item -LiteralPath` on a verified full path.
- WinUAE (`E:\Emu\WINUAE`) belongs to the user: ask before using it.
