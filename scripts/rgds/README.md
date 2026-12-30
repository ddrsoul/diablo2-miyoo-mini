# Diablo II for the Anbernic RG DS (ROCKNIX)

The Miyoo Mini port of this repository (0.3.7) rebuilt for the RG DS: aarch64, 640×480 on the top
screen, the same controls and interface. No game files are included, in the repository or in the
release; you need your own copy of classic Diablo II with Lord of Destruction 1.14.

What differs from the Miyoo version:

- picture and sound go through the firmware's SDL2 (`src/rgds/rgds_platform.cpp`); presenting runs on
  its own thread, about 50 fps
- the left stick works as a second d-pad (`D2D_STICK_DEADZONE`, percent, 40 by default)
- the right stick moves the cursor, in the panels and in the field; it replaces the Miyoo's SELECT + d-pad cursor
- the bottom screen shows the automap, the area name and the HUD (belt, life, mana, skills); SELECT switches the
  map between near, overview and off, and a touch button there toggles run / walk. The HUD can go back to the
  top screen in the options; an empty file `ports/diablo2/one_screen` turns the bottom screen off
- the bottom screen's belt and skill buttons take taps: all belt rows show there (rows 2 to 4 as columns on the left), a tap
  uses the item, or with the inventory open puts the potion or scroll under the cursor into that box; a tap on a skill
  button opens its picker, with larger icons; a tap on the mercenary's portrait gives them a healing potion
- with the stash open, X moves the item under the cursor to the first free place on the other side, inventory or stash
- the cinematics play (FFmpeg's Bink decoder)
- quest and save fixes taken over by hand from later upstream d2decomped commits (marked `UPFIX` in the engine):
  - Harrogath's main gate opens, a character without waypoints can leave the town (406046721)
  - the way down to Duriel opens again in a later game once the staff was placed (98812dc96)
  - the portal to Tristram comes back in a later game (edb86fd3e)
  - the Den of Evil counts as cleared only when all of its rooms are (8d3491406)
  - a boss killed at the very moment the player takes a portal still counts (3f21e69bb)
  - the quest log shows Acts III and IV (44976597e, f720551d4)
  - a save that can't be written whole, on a full card for example, keeps the old one (daf01dbed)
- skills show their client-side effects (marked `SKILLFX`): Fire Blast and other explosions, meteor and Blizzard trails, curses,
  corpse skills, Armageddon, Hurricane, Thunder Storm's bolt; plus upstream skill fixes 8d341beb5, 6f4eca867, 6bb8dadef,
  a9c21ee02, 4fb8cceaf, 1ae389f6c; traps, golems and hydras can be cast while a monster is targeted
- eleven fixes from open pull requests of the original port, by jaaperror:
  - mercenaries gain experience and levels (#119) and use their freeze, poison and stun protection (#123)
  - wounded monsters regenerate unless poisoned, bleeding or hit with Prevent Monster Heal (#120)
  - minions of unique monsters are 3 levels higher and give 5 times the experience (#122)
  - experience by level difference (#121) and its reduction from level 70 (#118) follow the 1.14d tables
  - Static Field stops at 33 % / 50 % of the life in Nightmare / Hell (#114), life and mana steal are weaker there (#116)
  - Open Wounds is halved on bosses and for ranged hits and uses the mercenary's or pet's own level (#117)
  - Corpse Explosion counts lowered fire resistance (#115)
  - the Act V quest log and Anya's speech after Nihlathak (#113)
- three more of them: Mana After Each Kill works (#125), Ignore Target's Defense works (#126, here on the player's weapon only,
  as in later d2decomped; not on the mercenary's), and Find Item always rolls a drop when it succeeds (#127)
- life after each kill and after each demon kill work, for the player and the mercenary, after later d2decomped
- the title screen's Cinematics entry works when a video archive is there and lists the videos the saves have reached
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
