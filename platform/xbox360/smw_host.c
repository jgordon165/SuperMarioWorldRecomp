// smw_host.h over the shared engine: snesrecomp/runner/src/desktop/host_main.c's start-up and frame, and src/main.c's
// callbacks, for the parts a console has.
#include "smw_host.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common_cpu_infra.h"
#include "common_rtl.h"
#include "compat/SDL.h"
#include "crc32.h"
#include "execution_mode.h"
#include "mods/coop/coop_runtime.h"
#include "program_module.h"
#include "sha256.h"
#include "smw_renderer.h"
#include "smw_spc_player.h"
#include "snes/ppu.h"
#include "snes/snes.h"
#include "widescreen.h"

#define SMW_ROM_SHA256 "0838e531fe22c077528febe14cb3ff7c492f1f5fa8de354192bdff7137c27f5b"  // rom_identity.txt
enum { kCopierHeader = 512, kRomMax = 8 << 20 };

extern const RtlGameInfo kSmwGameInfo;
extern void SmwRendererInstallHooks(void);

struct SpcPlayer *g_spc_player;
bool g_ws_active;
int g_ws_extra;

static uint32_t g_pixels[SMW_WIDTH * 240];
static uint32_t g_render_flags;
static SDL_mutex *g_apu_mutex;
static uint32_t g_saved_crc;

void RtlApuLock(void) { SDL_LockMutex(g_apu_mutex); }
void RtlApuUnlock(void) { SDL_UnlockMutex(g_apu_mutex); }

static void fail(char *error, size_t size, const char *message) { snprintf(error, size, "%s", message); }

uint8_t *smw_host_read_rom(const char *path, size_t *size, char *error, size_t error_size) {
  FILE *file = fopen(path, "rb");
  if (!file) {
    snprintf(error, error_size, "%s is missing", path);
    return NULL;
  }
  uint8_t *rom = malloc(kRomMax);
  size_t n = rom ? fread(rom, 1, kRomMax, file) : 0;
  fclose(file);
  if (!rom) {
    fail(error, error_size, "out of memory for the ROM");
    return NULL;
  }
  if (n % 1024 == kCopierHeader) {
    n -= kCopierHeader;
    memmove(rom, rom + kCopierHeader, n);
  }
  uint8_t digest[32];
  char hex[65];
  sha256_compute(rom, n, digest);
  for (int i = 0; i < 32; i++) snprintf(hex + i * 2, 3, "%02x", digest[i]);
  if (strcmp(hex, SMW_ROM_SHA256)) {
    fprintf(stderr, "%s: %lu bytes, SHA-256 %s\n", path, (unsigned long)n, hex);
    snprintf(error, error_size, "%s is not the USA version of Super Mario World", path);
    free(rom);
    return NULL;
  }
  *size = n;
  return rom;
}

static void begin_picture(void) {
  PpuBeginDrawing(g_ppu, (uint8_t *)g_pixels, SMW_WIDTH * 4, g_render_flags);
  PpuSetExtraSpace(g_ppu, 0);
  PpuBindHiresSurface(g_ppu, NULL, SMW_WIDTH * 4);
}

bool smw_host_start(const uint8_t *rom, size_t size, int audio_rate, char *error, size_t error_size) {
  g_apu_mutex = SDL_CreateMutex();
  if (!g_apu_mutex) {
    fail(error, error_size, "no mutex for the sound");
    return false;
  }
  g_smw_video.enabled = false;  // the game's own 256x224 picture; the widescreen compositor is for later
  g_smw_viewport = (SmwViewport){ SMW_WIDTH, 0, 4.0 / 3.0 };
  g_render_flags = PpuSpanRendererEnabled() ? kPpuRenderFlags_NewRenderer : 0;
  RtlRegisterGame(&kSmwGameInfo);
  if (!SnesInit(rom, (int)size)) {
    fail(error, error_size, "the engine can't load this ROM");
    return false;
  }
  SmwRendererInstallHooks();
  if (!SmwCoopInstallHooks() || !SmwCoopPrepareStorage()) {
    fail(error, error_size, "the game's hooks did not install");
    return false;
  }
  g_spc_player = SmwSpcPlayer_Create();
  if (g_spc_player) g_spc_player->initialize(g_spc_player);
  RtlSetAudioOutputRate(audio_rate);
  begin_picture();
  RtlEnsureSaveDir();
  RtlReadSram();
  g_saved_crc = crc32_compute(g_sram, (size_t)g_sram_size);
  RtlEnableExtendedFrameTiming();
  return true;
}

void smw_host_frame(uint16_t pad1, uint16_t pad2, unsigned connected) {
  RtlRunFrame((uint32_t)(pad1 & 0xfff) | (uint32_t)(pad2 & 0xfff) << 12 | (uint32_t)(connected & 3) << 30);
  begin_picture();
  // The raster's HDMA and IRQ are part of the game's frame, so this runs exactly once for each
  kSmwGameInfo.draw_ppu_frame();
  SmwRendererCompleteFrame();
}

bool smw_host_recompiled(void) { return snes_program_module_count() > 0; }
double smw_host_frame_periods(void) { return RtlLastFramePeriods(); }
const uint32_t *smw_host_pixels(void) { return g_pixels; }
void smw_host_audio(int16_t *samples, int frames) { RtlRenderAudio(samples, frames, 2); }

bool smw_host_save(void) {
  if (!g_sram || g_sram_size <= 0) return false;
  const uint32_t crc = crc32_compute(g_sram, (size_t)g_sram_size);
  if (crc == g_saved_crc) return false;
  RtlWriteSram();
  g_saved_crc = crc;
  return true;
}
