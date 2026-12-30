# Dungeon Explorer for New 3DS / New 2DS

<img src="docs/cover.png" width="260" align="right" alt="Cover of Dungeon Explorer">

The Sega CD game Dungeon Explorer as a program for the New Nintendo 3DS and New Nintendo 2DS XL.
It reads your own disc from the SD card. **No game data and no BIOS is in this repository or in the downloads**, and no BIOS is needed.

![Map with the red dot, two dungeons, items and the save page](docs/screens.png)

## What it does

- The whole game for one player, with its CD music
- 1x, 2x and 4x speed
- Bottom screen: map of the room, your life, food, magic and keys, the life of enemies near by, gear and items
- **NEXT**: where to go, through the six dungeons and the last labyrinth to the last boss. One small red dot on the map shows the place
- START skips the story text in the opening and the ending. It stops at a question and never answers it
- Save and load at any moment in 3 slots; the game's own saves work too
- Screen size: Original, 4:3 or Full

## Install

1. **[Download DungeonExplorer-3DS-v1.0.zip](https://github.com/MercuryUwU/dungeon-explorer-3ds/releases/download/v1.0/DungeonExplorer-3DS-v1.0.zip)** and unzip it. Install `DungeonExplorer.cia` with FBI, or copy `DungeonExplorer.3dsx` to
   `/3ds/DungeonExplorer/` for the Homebrew Launcher.
2. Copy the `.cue` and all `.bin` files of your own disc (US version, unpacked, about 470 MB) to `/3ds/DungeonExplorer/`
   on the SD card.
3. For sound the console needs `/3ds/dspfirm.cdc` (Rosalina menu, "Miscellaneous options", "Dump DSP firmware").

A New 3DS, New 3DS XL or New 2DS XL is needed. The old models are too slow.

## Buttons

| Button | Does |
| --- | --- |
| A | attack, yes |
| B | magic |
| X, Y | item and equipment panels |
| START | pause; skips the text in the opening and the ending |
| R, ZR | hold for 4x speed |

On the map page, touch the map for a wider or closer view.

## Known limits

- One player only.
- Tested in an emulator and by a script that follows the guide to every boss. The story has not been played from start to end yet.
- In the most crowded rooms 4x speed is about 3.4x.
- Where the guide is not sure, there is no dot, only the text.

## Report a bug

Open a [bug report](../../issues/new?template=bug_report.yml) with your 3DS model, the app version, `/3ds/DungeonExplorer/log.txt` and a photo of the screen.

## Build

You need devkitARM with libctru, citro2d and citro3d, and `bannertool` and `makerom` in the PATH.

    platform/build_3ds.sh dungeon out     # out/DungeonExplorer.3dsx and .cia

A test build for a Linux PC, with gcc and g++:

    GAME=dungeon tools/build_host.sh ./host
    ./host "Dungeon Explorer (US).cue" 600 -shot 100 shots

How it works: both 68000 processors run in an interpreter, and loops in which the game only waits are recognised and skipped.
`runtime/bios.c` does the work of the BIOS. `runtime/rpg.c` draws the parts of the bottom screen, `games/dungeon/info.c` the pages.
`games/dungeon/way.c` finds the way in the room as it is at that moment, with its locks, keys, switches and nests;
`way_data.h` knows which exit leads on.

## Credits and licences

This project is MIT (see LICENSE); the parts below keep their own licences (texts in [licenses](licenses)), and the game's art belongs to its owners.

- 3DS port and testing: [MercuryUwU](https://github.com/MercuryUwU)
- [Musashi](https://github.com/kstenerud/Musashi) by Karl Stenerud (68000), `musashi/`
- [ymfm](https://github.com/aaronsgiles/ymfm) by Aaron Giles (FM and PSG sound), BSD 3-Clause, `ext/ymfm/`
- z80, MIT, `ext/z80/`
- OpenDSP by Cellenseres, BSD 2-Clause, `ext/opendsp/`
- DejaVu Sans font, Bitstream Vera licence
- Cover scan from the libretro thumbnails

Dungeon Explorer is by Hudson Soft and Westone, published for the Sega CD by Sega. This is a fan project and not connected to them.
