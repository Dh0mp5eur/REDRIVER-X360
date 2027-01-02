# How the Xbox 360 port works, and how to go on with it

What the player needs is in the [README](../README.md). The game itself is described in [architecture.md](architecture.md).

## 1. Overview

The base is REDRIVER's `game-fixes` branch: the PC game on SDL2, OpenGL and OpenAL. The port keeps the game and replaces these three. What it adds is in `port/`; what it changes in the game is marked `[A]`.

| Folder | What it is |
| --- | --- |
| `port/xbox360` | Console: build, SDL on xSDK (time, controllers, threads), log, crash report, sound output; `deploy.py` (FTP), `artwork.py` (Omni360 and Aurora) |
| `port/render` | `glide_vk.c`, the game's Glide device on Vulkan, in place of `D3DGlide/glide_gl.c`; `gpu_vk.c`, Vulkan itself; shaders |
| `port/audio` | `al_mix.c`, the OpenAL the game uses, mixed in software at 48 kHz; `reverb.c`, its reverb |
| `port/common` | `text.c`, text files with Windows line ends, without which every mission plays in Miami; `wav.c`; `language.c`, a second language's files |
| `port/tools` | `language_pack.py`, which makes them |
| `port/compat` | Small headers for what is Microsoft's |
| `port/host` | The game on PC without a window, x86 (little-endian) and PowerPC (big-endian, under qemu) |
| `port/tests` | Tests, nearly all comparing those two |
| `port/sources.cmake` | Source files and options of all these builds |

Options that matter: `-funsigned-char` (the opposite of Driver 2), `-frounding-math -ffp-contract=off` (else roads and replays drift), `-ftrivial-auto-var-init=zero` (the game reads variables it never set), `-fno-strict-aliasing -fwrapv -fcommon`.

## 2. Build

Done on Debian 13, under WSL. The compilers, xSDK and vulkan4xenon are those of the Driver 2 port: build them with [its](https://github.com/Dh0mp5eur/REDRIVER2-X360) `port/xbox360/deps.sh`, and put or link that `deps` folder beside this repository, or give it in `DEPS`.

| Command | Use |
| --- | --- |
| `port/xbox360/build.sh` | `build-xbox360/default.xex`; log in `build.log` there |
| `port/xbox360/deploy.py [new] [xex \| packs \| log]` | Send the game, the program alone, the program and the other languages, or print `default.log` |
| `port/xbox360/where.sh default.log` | Functions and lines of a crash, with the build that crashed |
| `port/host/build.sh [le \| be \| both]` | The PC versions |
| `port/render/libs.sh`, then `port/render/build.sh [vk] [be] [gl]` | The PC versions that draw; `gl` is the original renderer, for reference |

The tests need the game's files in `../game/pc/Data_Files`, or `DRIVER_DATA`.

## 3. Test

Change, compare the two PC versions, look at pictures, and only then try on the console.

| Command | Use |
| --- | --- |
| `port/tests/trace_all.sh [frames] [sets]` | 76 games, traces compared frame by frame; six minutes for 500 frames, as two groups of sets at once with `JOBS=2`. The number of frames comes first: a set alone is taken for it |
| `port/tests/menus.sh` | A record with its name, a save in the motel and its loading, the tunnels |
| `port/tests/trace.sh NAME FRAMES [arguments]` | One of them |
| `port/tests/sound.sh`, `port/tests/almix.sh` | Sound of both versions; the mixer alone |
| `HOST_SHOT="600 700" port/render/shot.sh NAME "vk be gl" [arguments]` | Pictures, compared. `shot_all.sh` for a set |
| `port/tests/details.sh [levels] [builds] [missions]` | The graphics levels compared in the four cities: pictures, draws, triangles, textures |
| `port/xbox360/games.py default.log` | One row per game of the console's log: pictures a second, processor and graphics chip time |
| `port/tests/artwork.py` | `artwork.py`, against a made-up console |
| `HOST_CMAKE=-DHOST_ALIGN=ON HOST_BUILD=$PWD/build-host/align port/host/build.sh be` | A version that lists misaligned accesses (`align:`) |

- Arguments: `/mission46` to `/mission49` are Take A Ride in Miami, San Francisco, Los Angeles and New York; add 100 for the night. Also `/interview`, `/credits`. `/motel` crashes when A is pressed: it is a debugging argument, the way through the menus works.
- `HOST_PAD`, `HOST_ROOFS` and the other variables are at the top of `port/host/stubs/host.h`; `HOST_SETUP` is a command run in the game's folder before it starts.
- `HOST_DETAIL` 0 to 3 is a graphics level, 1 by default (from the title screen with `HOST_PAD` and without `config.dat`, the console's defaults apply instead: level 3, 64 cars and pedestrians, "50fps"); `HOST_DENSITY="32 16"` (cars, pedestrians) and `HOST_OPTIONS="mirror=0 view=30000"` go on top. `HOST_WATCH=1` prints what is really in use. `HOST_PAD="" HOST_ROUTE="x,z x,z"` drives through these points; `HOST_ROADS=200` lists the roads.
- When traces differ, run again with `HOST_DUMP=<frame>`.
- A very long path to the sources crashes the PC version at its start.

## 4. What must stay true

**Data.** The files are little-endian. `game6.4g/dr_endian.h` converts at loading: `ReadLE` and `WriteLE` take the structure's description (`"2i 4b"`), and stop the program when its size is wrong. The map, the PVS, the packed regions and the keys of replays stay little-endian in memory and are read with `GetLE16` / `GetLE32`. 16-bit textures are native words, palettes and 8-bit textures bytes. Options, records, saves and replays are little-endian on the drive.

**Alignment.** The console refuses a float at an address that isn't a multiple of 4: see `PACKED_FLOAT` in `compiler.c`. x86 and qemu say nothing; use the `HOST_ALIGN` build after any change in how data is read.

**Languages.** The original reads the first `LANG.<name>` it finds, English first, and that number picks the texts, key names, the interview's paper and the word "TERMINE" of the races. Voices, motel messages and movies are whatever files are there: the `.DSS` lists name the voices. A second language is a folder, `FRE`, `GER`, `SPA` or `ITA`, with only the files that differ and their list, `FILES.TXT`; `open_in_language` takes them when `gPlayerLanguage`, the console's, is that one. Without the folder nothing changes. Only French was tried, with `HOST_LANGUAGE=1` in the tests. Its disc lists `CUT_02B(I)_FRENCH.wav` but holds `CUT_2b(i)_FRENCH.wav` (and `(II)`): `language_pack.py` renames them, else both voices are missing.

**Rendering.** 1280×720; the menus are 640×480 pictures, enlarged. The sun's visible pixels are marked in the picture's alpha and read a few frames later, without waiting. `LoadPage` keeps 48 texture pages: the full screen map loads them one after another in the same texture, and each used to wait for the graphics chip.

**Shimmer.** The original device shimmers too: no smaller levels for the textures, cut out textures tested pixel by pixel, and far polygons that go out through a pattern fixed to the screen. Here (`render/mips.c`) each page gets five levels as the city loads, made texture by texture (`ReadTextureInfoAhead` gives their places in the page), and pages with cut outs keep as much of them drawn at each level. The sampler is trilinear and 4x anisotropic. Cut out edges and the far fade are blended, over the sky, which is now drawn first. All of it is work for the graphics chip, or for loading. So `vk` and `gl` pictures no longer match pixel for pixel in the city; `HOST_PLAIN=1` leaves out the levels only. A texture changed in the game (neon signs, the map) has one level. `HOST_SIZE=2560x1440` gives a picture with four pixels for one to compare with.

**Antialiasing.** In the game (frames wider than 640, so not the menus and videos) `gpu_vk.c` draws 4 samples a pixel and the chip averages them into the frame at the end of the pass. An empty `NOMSAA.TXT` next to `default.xex` turns it off, from the next city on; pictures are then the same as before it, byte for byte (`HOST_SETUP="touch NOMSAA.TXT"` for `shot.sh`, needed to compare `vk` with `gl`). Picture and depth no longer fit in the chip's 10 MB: the pass is drawn in 3 bands, may record 1 MB of commands at most, and should not be cut: begun again it finds one colour and one depth a pixel. So textures not yet drawn in the frame are sent in a command buffer of their own, before it. Rectangles of the HUD (`rhw` = 1/64) go out to the edges of their pixels, or they would be half a pixel soft. The sun adds up the marks' alpha, not whole pixels. Two faults were seen on the console and are kept away in `glide.frag`, with several samples only. Lines across the roads, where polygons meet: a pixel whose middle is outside of the triangle read the next texture of the page, so texture coordinates stay between the triangle's own (`bind_bounds`), and further in by 0.65 of what a pixel takes, or far roads still showed lines from the smaller levels. The processor works that out at each corner: taken from `fwidth` in the shader, it was right on a PC, but the console drew dotted lines along the triangles' edges, in the colour of their middle. (`textureGrad` instead made cars and road markings blurred on a PC.) A diagonal line in the palms, which a PC never shows: a wrong `fwidth` where two triangles meet, as in the Driver 2 port, so the slope of cut out edges is limited to 0.96. Both are in the 48 `D1_BOUNDS` variants, used only with several samples. Frames that do not clear all of the picture (the letterboxed fly-by) take one more pass. On a PC, lavapipe lets the clip window run over by half a pixel at its left and top with several samples: the soft line inside the map's frame is its own.

**Sound.** Integers only, so that every machine gives the same samples. The mixer has its own thread, and the music another. The reverb follows the game's EFX settings but is not OpenAL Soft's: no echo, no modulation. `GetCoverType` (`effects.c`) tells tunnels from other roofs by their shape; `HOST_ROOFS` lists them.

**Controller.** `gPadOnly` (`input.c`): always selected, no keyboard. The steering force is made for a wheel and is not used; knocks, rough ground and skids shake the pad instead (`RUMBLE_...`).

## 5. Reading default.log

- `[game]`, every 5 seconds: 250 ticks are full speed. `us idle` is what is left of 20,000 a frame.
- `[render]`: draws, triangles, textures sent, waits, and how long the graphics chip was busy; last, what the bounds of textures (`bind_bounds`) took of the processor, some 0.18 us a triangle. What the chip reads is write-combined memory: written out of order, they took twice that.
- `[start]`: a game begins, with its options; `[change]`: they were changed; `[options]`, `[scene]`, `[time]`: options in use, what was drawn and where the processor's time went, every 5 seconds.
- `[sound] a minute`: must say 0 gaps.
- `[fault]`: a crash, for `where.sh`.
- `open: NtCreateFile(...) failed` is nearly always harmless: the game looks for many optional files, `Music\Track11` to `Track99` among them.
- The build date is that of `system_xenon.c`'s last compilation, not of the program.
- The starting pictures show about 9 frames per second: they are still pictures.

The processor is the limit, not the graphics chip. The worst seen is in Los Angeles by day: 241 frames in 5 seconds, longest frame 25 ms.

## 6. Bugs of the game fixed on the way

Not specific to the console, none proposed to OpenDriver2 yet:

- `clip_poly_info` (`polydraw.c`) had room for 5 points where 6 can come: mission 85 crashed.
- Road or junction -1 used as an index (`InitNoRoad`, `map.c`).
- Dead leaves behind the camera (`ProjectVertex`, `debris.c`).

Changed for the console: a record is saved as soon as its name is typed (`AddScore`, `selrace.c`). The original waits for the next game or for the way out of the menus, and a console is often turned off before.

## 7. Left to do

- On the console: New York and a save in the motel. Then the whole story, 4:3, RGH and JTAG.
- Trees flicker on the console: seen by the player, cause unknown.
- `tools/prepare.py` makes the files from a disc image. Not tried: Windows, a `.cue` written by a real ripping program, discs other than the English and French ones.
- 5.1 sound. Not started.
