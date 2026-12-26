# Diablo II for the Anbernic RG DS (ROCKNIX)

The Miyoo Mini port of this repository (0.3.7) rebuilt for the RG DS: aarch64, 640×480 on the top
screen, the same controls and interface. No game files are included, in the repository or in the
release; you need your own copy of classic Diablo II with Lord of Destruction 1.14.

What differs from the Miyoo version:

- picture and sound go through the firmware's SDL2 (`src/rgds/rgds_platform.cpp`); presenting runs on
  its own thread, about 50 fps
- the left stick works as a second d-pad (`D2D_STICK_DEADZONE`, percent, 40 by default)
- the cinematics play (FFmpeg's Bink decoder)
- Russian: text, fonts, menus and item names with grammatical gender (`src/rgds/rus_text.hpp`,
  `src/rgds/rus_strings.inc`), optional archives with Russian speech and videos

## Install

1. Unpack the release ZIP into `/storage/roms` (the folder that holds `ports`), so that you get
   `ports/Diablo II.sh` and `ports/diablo2/`. PortMaster must be installed.
2. Put your game archives into `ports/diablo2/data/`:

   | File | |
   |---|---|
   | `d2data.mpq`, `d2exp.mpq`, `d2char.mpq`, `patch_D2.mpq` | required, `patch_D2.mpq` is from an installed 1.14 game |
   | `d2Sfx.mpq`, `d2music.mpq`, `d2xMusic.mpq` | sounds and music |
   | `d2Speech.mpq`, `d2xTalk.mpq` | English speech |
   | `d2Video.mpq`, `d2xVideo.mpq` | English cinematics |
   | `rusvoice.mpq`, `rusvideo.mpq` | Russian speech and cinematics instead of the English ones, see below |

3. Refresh the game list and start **Ports → Diablo II**.

With an English copy of the game create an empty file `ports/diablo2/english`. Without it the port
looks for Russian string tables and fonts (`data\local\LNG\RUS`, `data\local\FONT\CYR`) in the archives.

All switches and the controls are described (in Russian) in `ports/diablo2/README.txt`.

## Russian speech and videos

Some Russian editions keep them as loose files in `data/local/sfx` and `data/local/video` of the game
folder. `mkvoice.c` packs them into the two archives (StormLib needed):

```sh
cd "<game folder>"
find data/local/sfx -type f | mkvoice rusvoice.mpq
find data/local/video -type f | mkvoice rusvideo.mpq
```

## Build

Linux with Zig 0.17, CMake 3.28+, ninja, make, git, python3, curl, `binutils-aarch64-linux-gnu` and the
SDL2 headers (`libsdl2-dev`):

```sh
D2_ZIG=/path/to/zig scripts/rgds/build.sh    # -> outputs/rgds/diablo2-rgds
```

The script fetches the sources pinned in `dependencies.json`, applies `patches/engine.patch`,
`patches/rgds-engine.patch` and `patches/storm.patch`, and builds a minimal LGPL FFmpeg 9.0.2.
It uses its own folder `work/rgds`, but shares `work/sources` with the Miyoo build: use a separate
checkout for that one. `scripts/rgds/build_cp1251_font.py` regenerates the Cyrillic half of the
readable font; `tests/rus_text.cpp` checks the grammar of item names.
