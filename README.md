# ff7-n64-psyz

This is an experimental port of *Final Fantasy VII* (PS1, USA) to the Nintendo 64,
built from a C decompilation running on [PSY-Z](https://github.com/Xeeynamo/psyz), 
[libdragon](https://github.com/DragonMinded/libdragon) and the ai assisted decomp by [alan09086](https://github.com/alan09086/ff7-decomp/). 
A fork of [gopher64](https://github.com/ff7man/gopher64-mcp) was also made to assist with development and debugging. 

This is currently a work in progress. Contributions are welcome.

If you aren't ok with AI assisted development this project is not for you. 

**No game data is included.** You need your own copies of the three discs.

## Why does this build exist?

There are already two projects out there to put ff7 on the n64 and have better performance.

- https://github.com/pepasjc/ff7-n64 
- https://chronoarm.com/chrono64-ff7

However they have yet to share the source code to how they did what they did. They provide binaries that build their roms and I don't think that is right, so I started this effort. I hope they change their minds. This project is only a day old and works pretty well with minimal optimizations.

Pepasofts version removes some graphics and overhauls menus for performance while requiring 4 cartridges and a memory card. He has not released more than a demo, although I have been successful in reverse engineering his build and making them.
Chrono64's build avoided removing graphics and overhauling menus and uses a single cartridge with an SD card image of the game assets. This build uses Chrono64's cleaner approach, one cartridge, sd card assets, and no memory card.  I haven't removed textures or done much to optimize things. I do use lz4 compression as it's faster while being only slightly bigger compared to aplib. I do use smaller videos like pepasoft as I'm not sure what format Chrono64 used. 

## Current State

### Video is out of date, battles have gotten way better with optimizations
https://github.com/user-attachments/assets/e5c1f9ec-ca1a-4939-b283-ecc5ad27b2b4

- Boots through the intro screens into the game; Start skips the opening movie.
- Performance is not there yet. Noticeable lag exists in multiple places. PRs and forks are welcome.
- Expect bugs. Only the early game has had any real play testing and is very new.

## Layout

| Path | Contents |
|---|---|
| `ff7-decomp/` | Game code (decompilation), with PSY-Z in `tools/psyz/` |
| `ff7-decomp/tools/psyz/psyz/src/n64/` | The N64 backend: GPU, audio, CD, input |
| `patches/libdragon.patch` | Changes needed on top of libdragon |
| `extract_discs.py`, `build_discs.py`, `pack_dat.py` | Disc images to `ff7.dat` |
| `movie_extract.py` | Disc movies to a form `ffmpeg` can decode |
| `prepare_disc_files.py` | Disc 1 files the build needs |
| `build.sh` | Builds `ff7_slim.z64` |

## Requirements

- libdragon, `preview` branch at commit `39d0d60`, and its mips64 toolchain
- CMake, Ninja, a host C compiler, Python 3
- For the game data: `ffmpeg` 9 (`ffmpeg` and `ffprobe` on `PATH`)

## Building

1. libdragon:

   ```sh
   git clone -b preview https://github.com/DragonMinded/libdragon.git
   cd libdragon
   git checkout 39d0d6096130836a65710da6730290701d060272
   git apply ../patches/libdragon.patch
   export N64_INST=/path/to/n64_inst   # where the toolchain is installed
   ./build.sh
   cd ..
   ```

2. Put your disc images in `discs/` (or set `FF7_DISC_DIR`), named
   `Final Fantasy VII (USA) (Disc 1).bin` and likewise for discs 2 and 3.
   Then copy out the parts of disc 1 that get compiled into the game:

   ```sh
   python3 prepare_disc_files.py
   ```

3. Game data for the SD card:

   ```sh
   python3 extract_discs.py
   python3 build_discs.py
   ```

4. Build:

   ```sh
   ./build.sh
   ```

   This writes `ff7_slim.z64` and `ff7.dat`.

## Running

Copy `ff7.dat` to the root of your flashcart's SD card and load
`ff7_slim.z64`. Tested working on an ED64 Plus with 8mb memory addon. 

For an emulator with SD card support (Gopher), `./make_sdcard.sh` makes
an image.

## Credits and licences

- [Xeeynamo/ff7-decomp](https://github.com/Xeeynamo/ff7-decomp), the
  decompilation, by way of the fork
  [alan09086/ff7-decomp](https://github.com/alan09086/ff7-decomp) (commit
  `3866c41`), whose README is in `ff7-decomp/`. AGPL-3.0.
- [PSY-Z](https://github.com/Xeeynamo/psyz) (commit `6d01339`), MIT, see
  `ff7-decomp/tools/psyz/LICENSE`.
- [libdragon](https://github.com/DragonMinded/libdragon).

This repository is AGPL-3.0, see `LICENSE`. Much of the fork and this port was
written with AI coding assistants; check the upstream projects' contribution
rules before offering changes to them.

Submodules of the upstream projects (PC and PS1 build tooling) are not
included; the N64 build does not use them.

Not affiliated with or endorsed by Square Enix, Sony or Nintendo.
