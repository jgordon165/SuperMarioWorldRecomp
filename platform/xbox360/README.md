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

Nothing plays without `data/smw.sfc`, in either kind of build: the music, graphics and levels are read from it. It is
checked by SHA-256 (`rom_identity.txt`).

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

## Two kinds of build

| | Program | Holds game code | Made by |
| --- | --- | --- | --- |
| interpreted | the ROM's, run by snesrecomp's 65816 interpreter | no | `build.py`; every push (artifact `smw-xbox360-interpreted`) |
| recompiled | translated to C from your ROM, then compiled | **yes: keep it private** | `build.py --rom smw.sfc`; the release workflow |

The recompiled one is the one to play; the interpreted one needs more of the processor.

## Building

On Linux or WSL. `setup_xsdk.py` lists the packages it needs, and builds the cross compiler the first time (about an
hour). `--rom` also needs [Rust](https://rustup.rs).

```
git submodule update --init --recursive snesrecomp
python3 platform/xbox360/setup_xsdk.py
python3 platform/xbox360/build.py --rom path/to/smw.sfc
```

The folder is `platform/xbox360/build/package/SuperMarioWorld`, zipped beside it.

## The pipeline

`.github/workflows/xbox360.yml` runs on every push that touches the game, the engine or this port. It needs no ROM:
`tests/make_cart.py` writes an original test cartridge, and `tests/parity.c` plays it on a PC and on big-endian PowerPC
(the console's byte order, under qemu), interpreted and recompiled, and compares work RAM, picture and sound. Then it
builds the interpreted `.xex`.

`.github/workflows/xbox360-release.yml` recompiles your ROM and publishes the result to a private repository. Once:

1. Make two **private** repositories, say `smw-roms` and `smw-builds`. Put `smw.sfc` at the root of the first, and give
   the second a first commit (a README).
2. Make two fine-grained tokens: one with Contents read on the ROM repository, one with Contents read and write on the
   builds repository.
3. In this repository, Settings > Secrets and variables > Actions, add the variables `SMW_ROMS_REPO` and
   `SMW_RELEASE_REPO` (as `name/smw-roms`) and the secrets `SMW_ROMS_TOKEN` and `SMW_RELEASE_TOKEN`.
4. Push a tag `xbox360-v0.1.0`, or run "Xbox 360 release" by hand with a version.

The workflow refuses repositories that are not private, never uploads the ROM or anything made from it here, and removes
both at the end. With `SMW_ROMS_REPO` set, `xbox360.yml` also plays the real game on both byte orders.

## Files

| | |
| --- | --- |
| `main.cpp` | the console's program: pads, sound thread, messages, leaving |
| `video_xenos.c`, `shaders/` | the picture and text through the GPU |
| `smw_picture.c` | each line's state as tables for the shaders |
| `smw_host.c` | ROM, frames, sound and saves, for any frontend that owns its loop; the tests use it too |
| `engine_sources.cmake` | what is taken from `snesrecomp/` and `src/` |
| `compat/SDL.h`, `sdl_xbox360.c` | the few SDL calls the engine makes, without SDL |
| `host_stubs.c`, `gen_none.c` | desktop features left out; the entry points when there is no recompiled program |
| `tests/` | the checks; `cart_cfg/` is the recompiler's config for the test cartridge |
