// The SNES's picture as tables a pixel shader can draw from, in place of pixels: for each line the registers the picture
// chip had when it drew it, its sprites and where its windows let each layer show; and the video memory and palettes
// they look into. shaders/ppu_*.frag draw it: video_xenos.c on the console, tests/picture_test.c on a PC.
//
// Modes 1 and 7, all the game uses, go to the GPU. A line in any other is drawn by the engine and passed on as pixels.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct Ppu;

enum {
  SMW_LINES = 224,
  SMW_LINE_TEXELS = 32,      // the lines' table: a row of this many 4-byte texels a line (shaders/ppu_common.glsl)
  SMW_VRAM_WORDS = 0x8000,
  SMW_VRAM_COPIES = 3,       // as often as the game may write video memory in one picture
  SMW_TABLE_ROWS = 256,
};

typedef enum { SMW_LINE_TILES, SMW_LINE_MODE7, SMW_LINE_PIXELS, SMW_LINE_KINDS } SmwLineKind;

typedef struct {
  uint32_t serial;                     // goes up with each new picture
  uint8_t kind[SMW_LINES], vram[SMW_LINES];  // SmwLineKind; which copy of video memory
  uint8_t lines[SMW_LINES][SMW_LINE_TEXELS][4];
  // Rows the lines name by number, 16-bit words as the CPU has them. Row 0 of the sprites is empty.
  uint16_t sprites[SMW_TABLE_ROWS][256], masks[SMW_TABLE_ROWS][256], palettes[SMW_TABLE_ROWS][256];
  int sprite_rows, mask_rows, palette_rows;
  uint16_t video[SMW_VRAM_COPIES][SMW_VRAM_WORDS];
  uint32_t video_serial[SMW_VRAM_COPIES];    // changes when that copy does
  uint32_t pixels[SMW_LINES][256];     // 0x00RRGGBB, lines of SMW_LINE_PIXELS only
  bool any_pixels;
} SmwPicture;

typedef enum {
  SMW_PICTURE_SOFTWARE,   // the engine draws every line (smw_host_pixels)
  SMW_PICTURE_TABLES,     // g_smw_picture only
  SMW_PICTURE_BOTH,       // both, to compare them
} SmwPictureMode;

extern SmwPicture g_smw_picture;
extern SmwPictureMode g_smw_picture_mode;

// Takes the engine's ppu_runLine's place in the game's frame (src/smw_rtl.c, by engine_sources.cmake).
void smw_picture_run_line(struct Ppu *ppu, int line);

#ifdef __cplusplus
}
#endif
