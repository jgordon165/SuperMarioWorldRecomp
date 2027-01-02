#include "smw_picture.h"

#include <string.h>

#include "snes/ppu.h"

SmwPicture g_smw_picture;
SmwPictureMode g_smw_picture_mode = SMW_PICTURE_SOFTWARE;

static struct {
  const Ppu *ppu;
  uint32_t writes, serial;  // the video memory last copied: the PPU's count of writes, and the copies' own numbers
  int copy;
  bool have_copy;
} s;

static bool on_gpu(const Ppu *ppu) {
  if (PPU_forcedBlank(ppu)) return true;
  if (ppu->extraObjectCount || ppu->renderVram) return false;
  return PPU_mode(ppu) == 1 || (PPU_mode(ppu) == 7 && !PPU_m7extBg(ppu) && !PPU_directColor(ppu));
}

static void set(uint8_t texel[4], unsigned r, unsigned g, unsigned b, unsigned a) {
  texel[0] = (uint8_t)r, texel[1] = (uint8_t)g, texel[2] = (uint8_t)b, texel[3] = (uint8_t)a;
}

// Video memory as this line sees it: a copy only when it has been written since the last.
static int copy_video(SmwPicture *p, const Ppu *ppu, int line) {
  if (s.have_copy && s.ppu == ppu && s.writes == ppu->vramWriteCount) return s.copy;
  // Any copy this picture's earlier lines don't need
  bool used[SMW_VRAM_COPIES] = { false };
  for (int y = 0; y < line - 1; y++) used[p->vram[y]] = true;
  int copy = 0;
  while (copy < SMW_VRAM_COPIES && used[copy]) copy++;
  if (copy == SMW_VRAM_COPIES) return s.copy;  // more writes than a picture can show: the lines keep the last
  s.copy = copy;
  memcpy(p->video[s.copy], ppu->vram, sizeof p->video[0]);
  p->video_serial[s.copy] = ++s.serial;
  s.ppu = ppu, s.writes = ppu->vramWriteCount, s.have_copy = true;
  return s.copy;
}

static int palette_row(SmwPicture *p, const Ppu *ppu) {
  if (!p->palette_rows || memcmp(p->palettes[p->palette_rows - 1], ppu->cgram, sizeof ppu->cgram))
    memcpy(p->palettes[p->palette_rows++], ppu->cgram, sizeof ppu->cgram);
  return p->palette_rows - 1;
}

// A row of words, a pixel each. Low byte, the main screen: bits 0-3, BG1, BG2, BG3 and the sprites show here; bit 4,
// the colour window keeps the main screen's colour; bit 5, it lets colour math happen. High byte, bits 0-3: the same
// four on the subscreen.
static int mask_row(SmwPicture *p, const Ppu *ppu) {
  struct { uint32_t select; uint16_t logic; uint8_t edges[4], enabled[2], windowed[2], control; } key;
  static uint8_t last[sizeof key];
  memset(&key, 0, sizeof key);
  key.select = ppu->windowsel, key.logic = ppu->wbgobjlog;
  key.edges[0] = ppu->window1left, key.edges[1] = ppu->window1right;
  key.edges[2] = ppu->window2left, key.edges[3] = ppu->window2right;
  memcpy(key.enabled, ppu->screenEnabled, 2), memcpy(key.windowed, ppu->screenWindowed, 2);
  key.control = ppu->cgwsel & 0xf0;
  if (p->mask_rows && !memcmp(last, &key, sizeof key)) return p->mask_rows - 1;
  memcpy(last, &key, sizeof key);

  // The line in pieces no window edge falls inside
  int at[6] = { 0, 256 }, n = 2;
  for (int w = 0; w < 2; w++) {
    const int l = key.edges[w * 2], r = key.edges[w * 2 + 1];
    if (l <= r) at[n++] = l, at[n++] = r + 1;
  }
  for (int i = 1; i < n; i++)
    for (int j = i; j > 0 && at[j] < at[j - 1]; j--) { const int t = at[j]; at[j] = at[j - 1], at[j - 1] = t; }
  uint16_t *row = p->masks[p->mask_rows];
  for (int i = 0; i + 1 < n; i++) {
    const int x = at[i];
    if (x >= at[i + 1]) continue;
    unsigned inside = 0;  // by the PPU's layer number: BG1-4, sprites, colour
    for (int layer = 0; layer < 6; layer++) {
      const unsigned f = ppu->windowsel >> (layer * 4);
      const bool e1 = f & kWindow1Enabled, e2 = f & kWindow2Enabled;
      const bool a = e1 && ((x >= key.edges[0] && x <= key.edges[1]) != ((f & kWindow1Inversed) != 0));
      const bool b = e2 && ((x >= key.edges[2] && x <= key.edges[3]) != ((f & kWindow2Inversed) != 0));
      bool in = a || b;
      if (e1 && e2) switch (ppu->wbgobjlog >> (layer * 2) & 3) {
        case 1: in = a && b; break;
        case 2: in = a != b; break;
        case 3: in = a == b; break;
      }
      if (in) inside |= 1u << layer;
    }
    unsigned word = 0;
    for (int screen = 0; screen < 2; screen++) {
      const unsigned shown = ppu->screenEnabled[screen] & ~(ppu->screenWindowed[screen] & inside);
      word |= ((shown & 7) | (shown >> 4 & 1) << 3) << (screen * 8);
    }
    const bool colour = inside >> 5 & 1;
    const unsigned clip = PPU_clipMode(ppu), prevent = PPU_preventMathMode(ppu);
    if (clip == 0 || (clip == 1 && colour) || (clip == 2 && !colour)) word |= 1 << 4;
    if (prevent == 0 || (prevent == 1 && colour) || (prevent == 2 && !colour)) word |= 1 << 5;
    for (int i2 = x; i2 < at[i + 1]; i2++) row[i2] = (uint16_t)word;
  }
  return p->mask_rows++;
}

static int sprite_row(SmwPicture *p, const Ppu *ppu) {
  if (!ppu->lineHasSprites) return 0;
  memcpy(p->sprites[p->sprite_rows], &ppu->objBuffer.data[kPpuLineBorder], sizeof p->sprites[0]);
  return p->sprite_rows++;
}

static void tile_layer(uint8_t texel[2][4], const Ppu *ppu, int line, int layer) {
  const bool mosaic = PPU_mosaicSize(ppu) > 1 && PPU_mosaicEnabled(ppu, layer);
  const unsigned big = PPU_bigTiles(ppu, layer) ? 1 : 0, shift = 3 + big;
  const unsigned wide = PPU_bgTilemapWider(ppu, layer) ? 1 : 0;
  const unsigned y = (unsigned)(line - (mosaic ? ppu->mosaicVoffset : 0) + ppu->vScroll[layer]);
  unsigned map = PPU_bgTilemapAdr(ppu, layer) + ((y >> shift & 31) << 5);
  if ((y >> (shift + 5) & 1) && PPU_bgTilemapHigher(ppu, layer)) map += wide ? 0x800 : 0x400;
  map = (map & 0x7fff) >> 5;
  const unsigned x = ppu->hScroll[layer] & 0x3ff;
  set(texel[0], x, x >> 8 | wide << 2 | big << 3, map, map >> 8);
  set(texel[1], y & ((1u << shift) - 1), PPU_bgTileAdr(ppu, layer) >> 12 & 7, mosaic ? PPU_mosaicSize(ppu) : 1, 0);
}

// Where the line's first pixel looks in the 1024x1024 field, 1/256ths of a pixel (snes/ppu.c, PpuDrawBackground_mode7).
static void mode7(uint8_t texel[4][4], const Ppu *ppu, int line) {
#define SIGNED13(v) ((int16_t)((v) << 3) >> 3)
  const int16_t *m = ppu->m7matrix;
  const int cx = SIGNED13(m[4]), cy = SIGNED13(m[5]);
  int h = SIGNED13(m[6]) - cx, v = SIGNED13(m[7]) - cy;
#undef SIGNED13
  h = h & 0x2000 ? h | ~1023 : h & 1023;
  v = v & 0x2000 ? v | ~1023 : v & 1023;
  const bool mosaic = PPU_mosaicEnabled(ppu, 0);
  const int y = line - (mosaic ? ppu->mosaicVoffset : 0), ry = PPU_m7yFlip(ppu) ? 255 - y : y;
  const uint32_t start[2] = {
    (uint32_t)((m[0] * h & ~63) + (m[1] * ry & ~63) + (m[1] * v & ~63) + cx * 256),
    (uint32_t)((m[2] * h & ~63) + (m[3] * ry & ~63) + (m[3] * v & ~63) + cy * 256),
  };
  for (int i = 0; i < 2; i++) {
    const uint32_t biased = start[i] + 0x80000000u;  // the shader takes the bias off again, from whole pixels
    set(texel[i], biased, biased >> 8, biased >> 16, biased >> 24);
  }
  const unsigned a = (unsigned)(m[0] + 32768), c = (unsigned)(m[2] + 32768);
  set(texel[2], a, a >> 8, c, c >> 8);
  set(texel[3], PPU_m7xFlip(ppu) ? 1 : 0, PPU_m7largeField(ppu) ? 1 : 0, PPU_m7charFill(ppu) ? 1 : 0,
      mosaic ? PPU_mosaicSize(ppu) : 1);
}

static void capture(SmwPicture *p, const Ppu *ppu, int line, bool pixels) {
  const int y = line - 1;
  if (line == 1) {
    p->serial++;
    p->sprite_rows = 1, p->mask_rows = p->palette_rows = 0;
    p->any_pixels = false;
  }
  p->vram[y] = (uint8_t)copy_video(p, ppu, line);
  if (pixels) {
    p->kind[y] = SMW_LINE_PIXELS, p->any_pixels = true;
    memcpy(p->pixels[y], ppu->renderBuffer + (size_t)y * ppu->renderPitch, sizeof p->pixels[y]);
    return;
  }
  uint8_t (*t)[4] = p->lines[y];
  const unsigned math = PPU_mathEnabled(ppu);
  p->kind[y] = PPU_mode(ppu) == 7 ? SMW_LINE_MODE7 : SMW_LINE_TILES;
  // Brightness 0 is what forced blank looks like
  set(t[0], PPU_fixedColorR(ppu), PPU_fixedColorG(ppu), PPU_fixedColorB(ppu),
      PPU_forcedBlank(ppu) ? 0 : PPU_brightness(ppu));
  set(t[1], math & 1, math >> 1 & 1, math >> 2 & 1, math >> 4 & 1);
  set(t[2], math >> 5 & 1, PPU_addSubscreen(ppu), PPU_subtractColor(ppu), PPU_halfColor(ppu));
  set(t[3], palette_row(p, ppu), mask_row(p, ppu), sprite_row(p, ppu), PPU_bg3priority(ppu) ? 0xf2 : 0x32);
  if (p->kind[y] == SMW_LINE_MODE7) mode7(&t[4], ppu, line);
  else for (int layer = 0; layer < 3; layer++) tile_layer(&t[4 + layer * 2], ppu, line, layer);
}

void smw_picture_run_line(Ppu *ppu, int line) {
  if (g_smw_picture_mode == SMW_PICTURE_SOFTWARE || line < 1 || line > SMW_LINES) {
    ppu_runLine(ppu, line);
    return;
  }
  const bool gpu = on_gpu(ppu);
  if (!gpu || g_smw_picture_mode == SMW_PICTURE_BOTH) ppu_runLine(ppu, line);
  else ppu_runLineState(ppu, line);
  capture(&g_smw_picture, ppu, line, !gpu);
}
