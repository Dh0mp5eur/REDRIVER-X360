# REDRIVER-X360

**English** | [Français](README.fr.md)

A native Xbox 360 port of **Driver** (PC, 1999), based on [REDRIVER](https://github.com/OpenDriver2/REDRIVER), the game's code translated back to C. It is not an emulator: the game is compiled for the console with open tools, [xSDK](https://github.com/xenosworks/xsdk) and [vulkan4xenon](https://github.com/xenosworks/vulkan4xenon), without the Microsoft Xbox 360 SDK.

**The game isn't included:** you need your own copy of the PC version. This is an unofficial port, made with an AI (see [Credits](#credits)). REDRIVER's own README is in [README.REDRIVER.md](README.REDRIVER.md).

## State

| | |
| --- | --- |
| Menus, training, Take A Ride, driving games | Tested on the console |
| Miami, San Francisco, Los Angeles, New York | Tested on the console |
| Speed | The game aims at 50 frames per second. Last measures: Miami 48 on average, 37 in the worst five seconds; **Los Angeles 43, and 27 at worst**. San Francisco (50) and New York (49, 40 at worst) were measured before antialiasing was added |
| Movies, music, sounds, vibration, replays | Tested on the console |
| Records with a name typed, echo in tunnels | Tested on the console |
| Saves in the motel | **Tested on PC only** |
| Story | Its beginning on the console; the first seconds of 28 missions on PC. Not played to the end |
| Game version | English PC version. French added beside it: tested on the console. Others not tried |
| Consoles | One, started with ABadAvatar, in 16:9. RGH, JTAG and 4:3 **not tested** |

## Install

You need Python 3 (3.8 or later, nothing else to install) and an image of your PC disc: `.iso`, raw `.bin`, or the `.cue` of a `.bin`.

1. Make the game's files, in a new folder:

   ```bash
   python3 -I port/tools/prepare.py <disc image> <new folder>
   ```

   The language is the disc's. The music comes from the audio tracks: an `.iso` does not hold them, and there are then only the sound effects. The image is only read. Tried on Linux with the English (`.iso`) and French (`.bin`) discs.
2. Copy what is in that folder to one folder of the console's hard drive, with `default.xex` in it, and start `default.xex`.

`deploy.py` does the copy over FTP, and only sends what is missing. `new` creates the folder, `xex` sends the program alone, `packs` the program and the other languages:

```bash
DRIVER_DATA=/path/to/Data_Files XBOX_HOST=<address> XBOX_USER=<name> XBOX_PASS=<password> \
  XBOX_DIR=<folder on the console> port/xbox360/deploy.py new
```

### Add French to the English game

The game takes the language of its files. With the files of both versions, the console can choose:

```bash
python3 -I port/tools/language_pack.py <English Data_Files> <French Data_Files> ../game/packs
```

Copy the `FRE` folder it makes (texts, voices, motel messages, movies; about 260 MB) beside `default.xex`. The game uses it when the console is in French, and stays in English otherwise. Saves and records are shared.

## Controls

| Controller | Driving |
| --- | --- |
| RT / LT | Accelerate / brake, reverse |
| Left stick | Steer |
| A | Steer harder |
| X | Handbrake |
| B | Burnout |
| LB / RB | Look left / right |
| Y | Look behind |
| Right stick click | Fixed camera |
| D-pad up / left | Horn / change view |
| Back | Cruise control |
| Start | Pause |

In the menus: A confirms, B goes back, X erases. To type a name: up and down choose the letter, A adds it, X erases, **Start ends**, B gives up. All of it can be changed in the options.

## Good to know

- **Graphics.** The console starts at the highest level, "Ultra", at "50fps"; a `config.dat` already there keeps its own settings. If Los Angeles is too slow, lower the level in the options.
- **Antialiasing** (MSAA 4x) is on in the game. To turn it off, put an empty file named `NOMSAA.TXT` beside `default.xex`.
- **Records.** At the end of a driving game, choose **Enter Score**, then **Yes** ("No" is selected at first). "Exit" records nothing. No record is kept with the cheats that make the game easier.
- **Saves.** In the story, in the motel: the television. The story starts with the garage test.
- **Los Angeles and New York** open with the story, or with the cheat "Open all cities".
- **Tunnels** have an echo: Clay St above Nob Hill in San Francisco, the Brooklyn-Battery Tunnel in New York. There are none in Miami and Los Angeles, only roofs and garages.
- `config.dat`, `SAVES/` and `REPLAYDATA/USER/`, beside `default.xex`, are what the player has made: keep them when you update. `deploy.py` leaves them alone.
- `default.log`, beside `default.xex`, describes the last session.

## Build and go on

[docs/PORTING.md](docs/PORTING.md) tells how to build, how the port works and how to test it.

## Credits

- [REDRIVER](https://github.com/OpenDriver2/REDRIVER) by the OpenDriver2 contributors: the game itself. Its credits are in [README.REDRIVER.md](README.REDRIVER.md).
- [ctr360](https://github.com/dougieprishpreed/ctr360) by dougieprishpreed: parts of the renderer and of the console's code.
- [REDRIVER2-X360](https://github.com/Dh0mp5eur/REDRIVER2-X360): the port of Driver 2 this one follows.
- [xSDK](https://github.com/xenosworks/xsdk), [vulkan4xenon](https://github.com/xenosworks/vulkan4xenon) and [glslang-xenon](https://github.com/xenosworks/glslang-xenon) by xenosworks.
- [QEMU](https://www.qemu.org/) and [Mesa](https://www.mesa3d.org/), to run and look at the game on PC.

The port was made by Dh0mp5eur with [Claude](https://claude.com/claude-code) (Anthropic), which wrote its code.

License: GPL-3.0, see [LICENSE](LICENSE). *Driver* and its files belong to their owners. This project is not affiliated with them or with Microsoft, and holds none of the game's files.
