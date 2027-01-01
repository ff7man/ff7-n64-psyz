# ff7-n64-psyz

An experimental port of *Final Fantasy VII* (PS1, USA) to the Nintendo 64,
built from a C decompilation running on [PSY-Z](https://github.com/Xeeynamo/psyz)
and [libdragon](https://github.com/DragonMinded/libdragon).

It is a work in progress. Contributions are welcome.

**No game data is included.** You need your own copies of the three discs.

## State

- Boots through the intro screens into the game; Start skips the opening movie.
- Performance is not there yet; this is the most obvious place to help.
- Expect bugs. Only the early game has had any real play testing.

## Layout

| Path | Contents |
|---|---|
| `ff7-decomp/` | Game code (decompilation), with PSY-Z in `tools/psyz/` |
| `ff7-decomp/tools/psyz/psyz/src/n64/` | The N64 backend: GPU, audio, CD, input |
| `patches/libdragon.patch` | Changes needed on top of libdragon |
| `extract_discs.py`, `build_discs.py`, `pack_dat.py` | Disc images to `ff7.dat` |
| `prepare_disc_files.py` | Disc 1 files the build needs |
| `build.sh` | Builds `ff7_slim.z64` |

## Requirements

- libdragon, `preview` branch at commit `39d0d60`, and its mips64 toolchain
- CMake, Ninja, a host C compiler, Python 3
- For the game data: `ffmpeg` 9 (`ffmpeg` and `ffprobe` on `PATH`)
- For the game data: `tools/convert/movie_extract.py` from the third-party
  [FF7 N64 builder](https://pepasoft.com/games/ff7-n64/builder/). It is not
  ours and is not redistributed here. Set `FF7_BUILDER_DIR` to your copy
  (default `../ff7_builder_source`). Replacing this dependency would be a
  welcome contribution.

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
`ff7_slim.z64`. For an emulator with SD card support, `./make_sdcard.sh` makes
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
