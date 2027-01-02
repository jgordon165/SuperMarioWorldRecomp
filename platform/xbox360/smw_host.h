// The game behind a few calls, for a frontend that owns its loop: the console's (main.cpp) and the tests
// (tests/parity.c). What snesrecomp's desktop host does between the ROM and the picture, without SDL.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { SMW_WIDTH = 256, SMW_HEIGHT = 224 };

// The SNES pad as the engine packs it, 12 bits a player.
enum {
  SMW_B = 1 << 0, SMW_Y = 1 << 1, SMW_SELECT = 1 << 2, SMW_START = 1 << 3, SMW_UP = 1 << 4, SMW_DOWN = 1 << 5,
  SMW_LEFT = 1 << 6, SMW_RIGHT = 1 << 7, SMW_A = 1 << 8, SMW_X = 1 << 9, SMW_L = 1 << 10, SMW_R = 1 << 11,
};

// Reads the ROM from `path`, drops a copier's 512-byte header, and checks it is the one the game was recompiled from
// (rom_identity.txt). NULL with `error` filled in if it is missing or another one. free() it when done.
uint8_t *smw_host_read_rom(const char *path, size_t *size, char *error, size_t error_size);

// Starts the machine on the ROM, which it copies. Battery saves are read from saves/save.srm in the current folder.
// audio_rate: what smw_host_audio is asked for. False with `error` filled in if it can't.
bool smw_host_start(const uint8_t *rom, size_t size, int audio_rate, char *error, size_t error_size);

// Whether the recompiled program runs; false where smw_cpu.c runs the ROM's.
bool smw_host_recompiled(void);

// One game frame with the pads' buttons (connected: bit 0 player 1, bit 1 player 2), and its picture.
void smw_host_frame(uint16_t pad1, uint16_t pad2, unsigned connected);
// The last frame's length in display frames: 1, or more where the game itself held the picture for a load.
double smw_host_frame_periods(void);
// SMW_WIDTH x SMW_HEIGHT words, 0x00RRGGBB, until the next frame.
const uint32_t *smw_host_pixels(void);

// Interleaved stereo at audio_rate. Any thread.
void smw_host_audio(int16_t *samples, int frames);

// Writes the battery save if it has changed since it was last read or written. True if it wrote one.
bool smw_host_save(void);

#ifdef __cplusplus
}
#endif
