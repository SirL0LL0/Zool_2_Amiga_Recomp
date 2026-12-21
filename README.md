# Zool_2_Amiga_Recomp

Static recompilation of **Zool 2** (Amiga, Gremlin Graphics 1993) to a native Windows program, with the Amiga
custom chips reimplemented in C and a **real 16:9 mode**: the level is wider at the sides, with real scenery,
enemies and objects there, not stretched pixels.

One executable runs four releases of the game (ECS, AGA, AGA Commodore Combat and CD32), recognised from the file
you give it.

**No game files are included.** You need your own copy of the game (see [Supported versions](#supported-versions)).
Download the latest build from [Releases](https://github.com/SirL0LL0/Zool_2_Amiga_Recomp/releases).

![16:9, world 6](media/screenshots/world6_16x9.png)

| | |
|---|---|
| ![](media/screenshots/world1_16x9.png) | ![](media/screenshots/world2_16x9.png) |
| ![](media/screenshots/world3_16x9.png) | ![](media/screenshots/world5_16x9.png) |

## What is new

Compared with the original game on an Amiga:

- **Native PC program**: the 68000/68020 code of the game is recompiled to C; Alice/Lisa and Agnus/Denise
  (bitplanes, dual playfield, AGA palette, sprites, manual sprites), copper, blitter, Paula and the CIAs are
  reimplemented in the runner. The CD32 version gets a small AmigaOS of its own (exec, dos, graphics, lowlevel,
  nonvolatile, cd.device with the CD audio tracks, the CDXL intro).
- **The original media are read directly**: IPF floppy images (ECS and AGA) and CUE/BIN (CD32), no conversion.
- **Widescreen 16:9** (416 pixels instead of 320) in every version, switchable in the launcher or in the
  in-game menu while playing: 4:3, 16:9 or **adaptive** (16:9 on a wide monitor). Title, menus, stage screens and
  the brick-breaking bonus level stay 4:3.
- **Smooth 24-bit sky** (option, "Sky" in the in-game menu's video options): the colour bands the copper draws
  (12-bit colour on the Amiga) become a gradient with one colour step per line.
- **Jump button**: jump with a gamepad button (or Alt) instead of pushing up. One press is one jump: holding it
  does not jump again on landing, and a press made just before landing or on a slippery slope still jumps.
  The d-pad's up then only climbs walls and works the game's menus.
- **Walls**: the jump button jumps off a wall; only the down-away diagonal lets go, pushing away alone keeps the
  grip and up-away climbs (no more falling off by mistake).
- **INERTIA option** in the game's own OPTIONS screen: with INERTIA OFF Zool stops as soon as you let go of the
  direction instead of skidding. Your choice is remembered.
- **MUSIC AND FX** (ECS and AGA floppies): the original plays either music or sound effects; a third setting in the
  game's OPTIONS plays both.
- **High scores saved** (ECS and AGA; the CD32 saves them itself, here in the program's folder). Not saved
  while a cheat is on.
- **Save states**: F5 save, F9 load, 9 slots (in-game menu), during play.
- **Cheats** (launcher and in-game menu): infinite energy, lives and time, skip the stage, start a new game from
  world 2-6 (7 on the CD32, whose first world is the CD-only one).
- **Launcher** (recomp-ui): version choice, screen format, screen model (sharp pixels, Commodore 1084S, CRT Easymode, scanlines, soft pixels, xBR, AMD FSR 1), pixel
  shape, window scale, vsync, key and
  gamepad remapping; it finds your disks in an `originals/` folder next to the program.
- **Portable**: settings, save states, high scores and logs are written in subfolders of the program's own
  folder (`config/`, `saves/`, `hiscore/`, `logs/`), nowhere else.

Fixes to the original game and its timing, some of them suggested by the WHDLoad install (v1.33):

- One game turn per frame: the game's main loop does not wait for the vertical blank by itself and would run many
  times too fast on a fast CPU.
- "PLAYER 1 GET READY" stays on screen for 2 seconds (fire skips it): with the instant loading it only flashed.
- A tune still fading out is stopped before a new load (the load overwrote its samples: noise).
- Two opposite directions pressed together never reach the game (the last one pressed wins).
- ECS: the score, high score and timer digits no longer overlap (their sprites were 2 pixels too close).
- ECS: no more flash of garbage between the stage screen and GET READY, before the end picture, or doubled
  "LOADING" / "GET READY" texts (the copper list now changes at the vertical blank, as on the hardware).
- ECS: the LOADING screen keeps its text while loading.

![4:3 and 16:9](media/screenshots/compare_4x3_16x9.png)

### Which versions have what

| | ECS | AGA | AGA Commodore Combat | CD32 |
|---|:-:|:-:|:-:|:-:|
| Widescreen 16:9 / adaptive | yes | yes | yes | yes |
| Smooth 24-bit sky | yes | yes | yes | yes |
| Jump button, wall controls | yes | yes | yes | yes (blue button = jump) |
| INERTIA option in the game's OPTIONS | yes | yes | yes | yes |
| Save states, cheats, launcher, portable | yes | yes | yes | yes |
| MUSIC AND FX | yes | yes | yes | CD audio music + effects already |
| High scores saved | yes | yes | yes | yes (the game's own save) |
| GET READY held 2 s | not needed (real loading time) | yes | yes | yes |
| Fading tune stopped before a load | not needed | yes | yes | not needed (CD audio) |
| Score digits, LOADING screen, garbage flashes | yes (ECS only problems) | - | - | - |

## Supported versions

The launcher and the executable recognise the files by their CRC32. Only these dumps are supported. In the
launcher the **Version** menu lists them in this order; it finds the files in the folder of the last disk you
chose, or in an `originals/` folder next to the program, also in its subfolders.

### ECS (A500): Zool 2 (1993)(Gremlin)[1111], two IPF disks (SPS 1111)

| File | Size | CRC32 | SHA1 |
|---|---|---|---|
| `Zool2_Disk1.ipf` | 1009206 | `6C006EA5` | `73c1731a747f3ebb0365abf09c4d5e4e4bca564f` |
| `Zool2_Disk2.ipf` | 1008700 | `FECE9BCC` | `f894c4169f06125599c1adec5cad90491b01c905` |

### AGA (A1200): Zool 2 (1993)(Gremlin)(AGA)[0415], two IPF disks (SPS 0415)

| File | Size | CRC32 | SHA1 |
|---|---|---|---|
| `Zool2AGA_Disk1.ipf` | 1049612 | `14D753D4` | `2f682aaa4571b34bbf8a60972d15552ebad9943f` |
| `Zool2AGA_Disk2.ipf` | 1049612 | `3DA01E1A` | `b61ba77576e978e20890bde1e1f68a8b07fa8014` |

### AGA (A1200): Zool 2 (1993)(Gremlin)(AGA)[compilation Commodore Combat][2427], two IPF disks (SPS 2427)

| File | Size | CRC32 | SHA1 |
|---|---|---|---|
| `Zool2_Disk1.ipf` | 1049180 | `C1101001` | `08ffa347c0dd9c0566782777404693b6c3dc3cf5` |
| `Zool2_Disk2.ipf` | 1049180 | `193355D6` | `6f98658435b0b2ce4f62cef5eb54114da03f9e6f` |

### CD32: Zool 2 (Europe) or Zool 2 (Europe) (Alt), CUE + BIN (Redump)

The two dumps contain the same files. The CD is recognised from the `.cue` file; a different `.cue` also works if
track 1 contains the same game executable (`zool2`). The audio tracks hold the music.

| File | Size | CRC32 | SHA1 |
|---|---|---|---|
| `Zool 2 (Europe).cue` | 921 | `2AAB4031` | `ad43ff82ff96e43429123e473315015f18b5b958` |
| `Zool 2 (Europe) (Track 01).bin` | 129381168 | `E89586D7` | `855f38edc954798c8d3a220ddba1ef194aca1578` |
| `Zool 2 (Europe) (Track 02).bin` | 37893072 | `4714DED1` | `d1ec348fff2a1ca11485b3cb231d33d3d590cbe5` |
| `Zool 2 (Europe) (Track 03).bin` | 39901680 | `D484A207` | `d9b83395fe6237929ae6c763aa1ade6b4e2225ff` |
| `Zool 2 (Europe) (Track 04).bin` | 38770368 | `313E480A` | `6d7bb86266bd055d3cdc8786c308c7278de9ad66` |
| `Zool 2 (Europe) (Track 05).bin` | 36594768 | `ADC746D5` | `de59f653316415bd08e5d4a7aa349665ddc152da` |
| `Zool 2 (Europe) (Track 06).bin` | 36517152 | `61603625` | `7592a8c41e0a2832d731d46049248f8e3817000d` |
| `Zool 2 (Europe) (Track 07).bin` | 37956576 | `694E4296` | `2e5ea9229ec4961de478cbec04e1b39b75ea6f6d` |
| `Zool 2 (Europe) (Track 08).bin` | 40014576 | `59F755A2` | `d79a7ba625dcdfc90155a55348b9dd1a31f14d39` |
| `Zool 2 (Europe) (Track 09).bin` | 27097392 | `8ADB9E5E` | `7a5b64415cfe497db50953c61f9ce7a8dd1b9d3c` |
| `Zool 2 (Europe) (Track 10).bin` | 32474064 | `CE6AC38D` | `47a6247100df03a521fc5c304d9aca407d2cf3f0` |

| File | Size | CRC32 | SHA1 |
|---|---|---|---|
| `Zool 2 (Europe) (Alt).cue` | 958 | `418C2812` | `cbdf14505ed525b3fcba231620d062debff7d330` |
| `Zool 2 (Europe) (Alt) (Track 01).bin` | 129383520 | `864FD914` | `826106342feb85196dd89365b814372f6d4e4008` |
| `Zool 2 (Europe) (Alt) (Track 02).bin` | 37890720 | `0FF2A2A9` | `2e100d4685d306470c2ef28191e2de3fa3b3958c` |
| `Zool 2 (Europe) (Alt) (Track 03).bin` | 39901680 | `DC2A55A1` | `4db657928ffb87dd9f2358739c85cbca81bafeb3` |
| `Zool 2 (Europe) (Alt) (Track 04).bin` | 38760960 | `D7399DC8` | `4763c5af51cd2e2c15d31b6c337652b169f47461` |
| `Zool 2 (Europe) (Alt) (Track 05).bin` | 36585360 | `42FCD55E` | `72f01497dc9be7e2594e074eddfe523dd0999159` |
| `Zool 2 (Europe) (Alt) (Track 06).bin` | 36503040 | `CC9C009B` | `e1a16fca85bcf6fe73752bcd8929d9937a57718b` |
| `Zool 2 (Europe) (Alt) (Track 07).bin` | 37937760 | `DF459FC2` | `e9126a823e02eb16991fef0707bc7439147a5855` |
| `Zool 2 (Europe) (Alt) (Track 08).bin` | 39995760 | `F632F2FB` | `5b12d2a4a7e11107797df1b15a94c9714f53d518` |
| `Zool 2 (Europe) (Alt) (Track 09).bin` | 27071520 | `F0C75E73` | `9d0d50b91b9fab86a0e3424fbf424dd3316fa9e9` |
| `Zool 2 (Europe) (Alt) (Track 10).bin` | 32434080 | `A2A7AA61` | `87ca9ad7a3bbf932d13e07d43c861e792cb05827` |

## Controls

Keyboard and gamepad, remappable in the launcher.

| Action | Keyboard | Gamepad |
|---|---|---|
| Move | arrows | d-pad, left stick |
| Fire | Ctrl | A |
| Jump | Alt (or up) | B |
| In-game menu | Esc, Pause | Start, Guide |
| Save / load state | F5 / F9 | in-game menu |
| Free the mouse | F12 | |

On the CD32 version the gamepad works as the CD32 joypad. INERTIA, sound and difficulty are in the game's own
OPTIONS screen (fire on the title screen).

## Requirements

64-bit Windows 10/11 with OpenGL 3.3.

## Building

clang (mingw target), CMake + Ninja, Python 3, the SDL2 development package (`-DZ2_SDL2_DIR=...` or the
`SDL2_DIR` environment variable). The build reads your own media from `originals/` (never committed): for every
version it finds, it makes the memory image (`tools/z2_image.c`, the same loader the program uses), recompiles it
to C and links all of them into `Zool2Recomp.exe`.

```
git clone --recursive https://github.com/SirL0LL0/Zool_2_Amiga_Recomp
cmake -S . -B build/cmake -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release -DZ2_SDL2_DIR=<SDL2 devel>
cmake --build build/cmake
```

The default media paths are the folder names used in [Supported versions](#supported-versions) inside
`originals/` (or `-DZ2_MEDIA_AGA=`, `-DZ2_MEDIA_AGA_CC=`, `-DZ2_MEDIA_ECS=`, `-DZ2_MEDIA_CD32=` with a path).
Without a version's media the executable contains only the others.

Submodules: `external/m68k-recomp-core`, `external/recomp-ui` (branch `amiga`), `external/musashi`.
The developer notes are in `CLAUDE.md`. In `amigarecomp/` (the runner, shared with the Zool 1 port) the comments
are in English, the identifiers still in Italian.

## Known issues

- Animated tiles are not drawn in the three extra columns on the left in 16:9.
- Forcing the bonus level after every stage with the game's own cheat garbles it in the CD32-only world (it has
  no bonus level of its own).

Problems: [Issues](https://github.com/SirL0LL0/Zool_2_Amiga_Recomp/issues).

## Credits

Zool 2 is © Gremlin Graphics 1993. This project contains no game data.
Built with m68k-recomp-core, recomp-ui and Musashi (Karl Stenerud); SDL2; xBR-lv2 shader by Hyllian (MIT),
AMD FidelityFX Super Resolution 1 (MIT).
Some fixes were suggested by the Zool 2 WHDLoad install's ReadMe (Codetapper, Hexaae); no code or data from it is
used.
