// The engine's and the game's calls into parts this build leaves out: the mod loader, replays, run-ahead, the on-screen
// display, the overlay font, runtime translation and the co-op storage thread. Each answers as if the part is there and
// has nothing to do.
#include <stdarg.h>
#include <stdio.h>
#include <sys/stat.h>

#include "desktop/display_aspect.h"
#include "diagnostics/replay_session.h"
#include "host_report.h"
#include "mod_runtime.h"
#include "mods/coop/coop_storage.h"
#include "mods/smw_falcon_plugin.h"
#include "snes_osd.h"
#include "snes_overlay_draw.h"
#include "snes_runahead.h"
#include "snes_text_xlate.h"

void host_report_breadcrumb(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  vfprintf(stderr, fmt, args);
  va_end(args);
  fputc('\n', stderr);
}
void MkDir(const char *path) { mkdir(path, 0755); }
void snes_osd_push(const char *message, int duration_ms) { (void)duration_ms; fprintf(stderr, "%s\n", message); }

int snes_mod_runtime_feature_enabled_c(const char *package, const char *feature) { (void)package, (void)feature; return 0; }
int snes_mod_runtime_resource_path_c(const char *package, const char *feature, const char *resource, char *out, uint32_t cap) {
  (void)package, (void)feature, (void)resource;
  if (out && cap) out[0] = 0;
  return 0;
}
uint32_t snes_mod_runtime_synthetic_sram_size_c(void) { return 0; }
void snes_mod_runtime_frame_tick_c(void) {}
int snes_mod_runtime_filter_apu_write_c(uint16_t reg, uint8_t value) { (void)reg, (void)value; return 0; }

bool SnesReplaySessionBegin(uint32_t *inputs) { (void)inputs; return true; }
void SnesReplaySessionEnd(void) {}
void SnesReplaySessionStateLoaded(void) {}
void SnesReplaySessionRomLoaded(const uint8_t *rom, size_t size) { (void)rom, (void)size; }

int snes_runahead_active(void) { return 0; }
void snes_text_xlate_on_vram_write_c(uint16_t word_addr) { (void)word_addr; }
void snes_ovl_fill_rect(uint32_t *dst, int stride, int h_max, int x0, int y0, int w, int h, uint32_t col) {
  (void)dst, (void)stride, (void)h_max, (void)x0, (void)y0, (void)w, (void)h, (void)col;
}
void snes_ovl_draw_text(uint32_t *dst, int stride, int h_max, int x, int y, const char *s, uint32_t col, int scale) {
  (void)dst, (void)stride, (void)h_max, (void)x, (void)y, (void)s, (void)col, (void)scale;
}

// Native co-op is off, so nothing is ever queued; the character mod is off, so there is nothing to restore.
bool SmwCoopQueueStorage(void) { return false; }
bool SmwCoopReadQueuedStorage(void) { return false; }
void smw_falcon_restore_selection(int restored) { (void)restored; }
