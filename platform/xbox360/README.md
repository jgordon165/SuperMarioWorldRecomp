# Super Mario World for the Xbox 360

The game on a console that runs unsigned code, built with [xsdk](https://github.com/xenosworks/xsdk). It is the same
engine and game code as the desktop program with a console frontend: picture through the GPU at 720p, two controllers,
sound, and battery saves. The widescreen, co-op, Captain Falcon and MSU-1 mods are not in it yet.

## On the console

```
SuperMarioWorld/
  default.xex
  data/smw.sfc       your own USA ROM (524,288 bytes; a copier's 512-byte header is dropped)
  saves/save.srm     the battery save, as the desktop program's
  dashboard.txt      optional: the .xex to go to on leaving, as usb:\Aurora\Aurora.xex
```

Nothing plays without `data/smw.sfc`: the whole game is read from it. It is checked by SHA-256 (`rom_identity.txt`).

| Pad | |
| --- | --- |
| D-pad, left stick | move |
| A / X / B / Y | jump (SNES B) / run (Y) / spin jump (A) / X |
| LB RB, LT RT | L, R |
| Start / Back | Start / Select |
| Left stick click | picture: 4:3, square pixels, full screen |
| Right stick click | smooth or sharp; with LT held, frames a second and what each takes |
| LT + left stick click | the picture drawn by the GPU (normal) or the CPU, to compare |
| Back + Start, held | save and leave |

## The picture

The GPU runs the SNES's picture chip. For each of the 224 lines `smw_picture.c` keeps the registers as they were when the
line was drawn, its sprites, and where its windows let each layer show; `video_xenos.c` gives those and the SNES's video
memory, as it is, to `shaders/ppu_tiles.frag` (mode 1) or `ppu_mode7.frag`, which look up each pixel's tiles, pick the
one in front and do the colour math at 256x224. A second pass puts that on the screen. The CPU draws no pixels; a line in
a mode the game doesn't use would be drawn by the engine and passed on.

`tests/picture_test.c` runs the same shaders on a PC's OpenGL against the engine's renderer, every pixel, on made-up
states and on the game; `tests/xenos_picture.py` runs the compiled microcode in xost's simulator, some pixels of each.

The game logs its speed in `default.log` every ten seconds for the first five minutes.

## The processor

The `.xex` holds none of the game: `smw_cpu.c` runs the program in `data/smw.sfc`. It is a 65816 written for this, as
snesrecomp's own interpreter models each bus cycle and took the console too long. It reads ROM and work RAM directly,
goes to the engine for the hardware's registers, and counts time as recompiled code does. On the test cartridge a frame
takes as much work as the recompiled program's. `tests/cpu_test.c` checks every opcode, in every register width, against
snesrecomp's from random states.

`build.py --rom smw.sfc` still recompiles the program into the `.xex`. That one holds the game's code: **keep it to
yourself**.

## Building

On Linux or WSL. `setup_xsdk.py` lists the packages it needs, and builds the cross compiler the first time.

```
git submodule update --init --recursive snesrecomp
python3 platform/xbox360/setup_xsdk.py
python3 platform/xbox360/build.py
```

The folder is `platform/xbox360/build/package/SuperMarioWorld`, zipped beside it. `--rom` also needs
[Rust](https://rustup.rs).

## The pipeline

`.github/workflows/xbox360.yml` runs on every push that touches the game, the engine or this port. It needs no ROM:
`tests/make_cart.py` writes an original test cartridge, and `tests/parity.c` plays it on a PC and on big-endian PowerPC
(the console's byte order, under qemu), interpreted and recompiled, and compares work RAM, picture and sound. Then it
builds the `.xex`, as the artifact `smw-xbox360`.

`.github/workflows/xbox360-release.yml` builds the same and publishes it as a release of this repository: run "Xbox 360
release" by hand with a version, or push a tag `xbox360-v0.1.0`. There is nothing to set up, and no ROM is used.

## Files

| | |
| --- | --- |
| `main.cpp` | the console's program: pads, sound thread, messages, leaving |
| `video_xenos.c`, `shaders/` | the picture and text through the GPU |
| `smw_picture.c` | each line's state as tables for the shaders |
| `smw_host.c` | ROM, frames, sound and saves, for any frontend that owns its loop; the tests use it too |
| `engine_sources.cmake` | what is taken from `snesrecomp/` and `src/` |
| `compat/SDL.h`, `sdl_xbox360.c` | the few SDL calls the engine makes, without SDL |
| `smw_cpu.c`, `smw_cpu_ops.h` | the 65816 |
| `host_stubs.c`, `gen_none.c` | desktop features left out; the entry points when there is no recompiled program |
| `tests/` | the checks; `cart_cfg/` is the recompiler's config for the test cartridge |
