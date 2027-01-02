// Plays a cartridge without a screen and prints hashes of what it left, for comparing builds: the two byte orders, and
// the recompiled program against the interpreter.
//
//   parity ROM FRAMES [--any] [--recompiled] [--tables] [--picture FILE]
//
// --any: a cartridge other than the game's (tests/make_cart.py's made-up one). Each line: the frame, then the SNES's
// work RAM, the picture and the sound since the line before. The picture and the samples are hashed by value, so a line
// is the same on either byte order. --recompiled: fail unless the recompiled program is what runs. --tables: as
// the console draws, the GPU's tables (smw_picture.h) in the picture's place. --picture writes the last frame as a PPM.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "smw_host.h"
#include "smw_picture.h"

extern uint8_t g_ram[];

void Die(const char *error) { fprintf(stderr, "parity: %s\n", error); exit(1); }

static uint64_t hash(uint64_t h, uint32_t v) { return (h ^ v) * 0x100000001b3ull; }
static const uint64_t kStart = 0xcbf29ce484222325ull;

// Gets past the title and menus, then runs, jumps and turns: fixed, so every build sees the same.
static uint16_t buttons(int frame) {
  if (frame < 400) return frame % 60 < 4 ? SMW_START : 0;
  if (frame % 400 < 6) return SMW_START;
  uint16_t b = SMW_Y | (frame / 300 % 3 == 2 ? SMW_LEFT : SMW_RIGHT);
  if (frame % 70 < 25) b |= SMW_B;
  if (frame % 230 < 8) b |= SMW_A;
  return b;
}

static uint64_t hash_words(uint64_t h, const uint16_t *words, int count) {
  for (int i = 0; i < count; i++) h = hash(h, words[i]);
  return h;
}

static uint64_t hash_tables(uint64_t h) {
  const SmwPicture *p = &g_smw_picture;
  for (int y = 0; y < SMW_LINES; y++) {
    h = hash(hash(h, p->kind[y]), p->vram[y]);
    for (int i = 0; i < SMW_LINE_TEXELS * 4; i++) h = hash(h, p->lines[y][i / 4][i % 4]);
  }
  h = hash_words(h, p->sprites[0], p->sprite_rows * 256), h = hash_words(h, p->masks[0], p->mask_rows * 256);
  h = hash_words(h, p->palettes[0], p->palette_rows * 256);
  return hash_words(h, p->video[p->vram[0]], SMW_VRAM_WORDS);
}

int main(int argc, char **argv) {
  if (argc < 3) { fprintf(stderr, "parity ROM FRAMES [--any] [--recompiled] [--tables] [--picture FILE]\n"); return 2; }
  bool any = false, recompiled = false;
  const char *picture = NULL;
  for (int i = 3; i < argc; i++) {
    if (!strcmp(argv[i], "--any")) any = true;
    else if (!strcmp(argv[i], "--recompiled")) recompiled = true;
    else if (!strcmp(argv[i], "--tables")) g_smw_picture_mode = SMW_PICTURE_TABLES;
    else if (!strcmp(argv[i], "--picture") && i + 1 < argc) picture = argv[++i];
  }
  char error[256] = "";
  size_t size = 0;
  uint8_t *rom;
  if (any) {
    FILE *f = fopen(argv[1], "rb");
    rom = malloc(8 << 20);
    if (!f || !rom) Die(argv[1]);
    size = fread(rom, 1, 8 << 20, f);
    fclose(f);
  } else if (!(rom = smw_host_read_rom(argv[1], &size, error, sizeof error))) Die(error);
  FILE *image = picture ? fopen(picture, "wb") : NULL;
  // Saves go to a folder of this run's own, empty at the start
  char dir[] = "/tmp/smw-parity-XXXXXX";
  if (!mkdtemp(dir) || chdir(dir)) Die("no temporary folder");
  if (!smw_host_start(rom, size, 48000, error, sizeof error)) Die(error);
  free(rom);
  if (recompiled && !smw_host_recompiled()) Die("the recompiled program is not in use");

  static int16_t samples[800 * 2];
  uint64_t sound = kStart;
  const int frames = atoi(argv[2]);
  for (int f = 1; f <= frames; f++) {
    smw_host_frame(buttons(f), 0, 1);
    smw_host_audio(samples, 800);
    for (int i = 0; i < 1600; i++) sound = hash(sound, (uint16_t)samples[i]);
    if (f % 30 == 0 || f == frames) {
      uint64_t ram = kStart, screen = kStart;
      for (int i = 0; i < 0x20000; i++) ram = hash(ram, g_ram[i]);
      const uint32_t *p = smw_host_pixels();
      if (g_smw_picture_mode == SMW_PICTURE_TABLES) screen = hash_tables(screen);
      else for (int i = 0; i < SMW_WIDTH * SMW_HEIGHT; i++) screen = hash(screen, p[i] & 0xffffff);
      printf("%d ram %016llx picture %016llx sound %016llx\n", f, (unsigned long long)ram, (unsigned long long)screen,
             (unsigned long long)sound);
    }
  }
  if (image) {
    fprintf(image, "P6 %d %d 255\n", SMW_WIDTH, SMW_HEIGHT);
    for (int i = 0; i < SMW_WIDTH * SMW_HEIGHT; i++) {
      const uint32_t c = smw_host_pixels()[i];
      fputc(c >> 16 & 255, image), fputc(c >> 8 & 255, image), fputc(c & 255, image);
    }
    fclose(image);
  }
  return 0;
}
