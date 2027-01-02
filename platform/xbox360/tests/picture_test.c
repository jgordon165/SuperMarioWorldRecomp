// The console's picture shaders on a PC's OpenGL (Mesa's software one will do), against the engine's own renderer:
// every pixel the same.
//
//   picture_test SHADERS random PICTURES [SEED]    made-up picture chip states, a new one a few times a picture
//   picture_test SHADERS ROM FRAMES [--any]        the game (--any: another cartridge), played as tests/parity.c does
//   ... --dump DIR                                 the tables and the picture of each, for tests/xenos_picture.py
#define GL_GLEXT_PROTOTYPES
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "smw_host.h"
#include "smw_picture.h"
#include "snes/ppu.h"

void Die(const char *error) { fprintf(stderr, "picture_test: %s\n", error); exit(1); }

static GLuint programs[SMW_LINE_KINDS], video[SMW_VRAM_COPIES], lines, sprites, masks, palettes, pixels;
static const char *dump;

static char *read_shader(const char *folder, const char *name) {
  char path[1024];
  snprintf(path, sizeof path, "%s/%s", folder, name);
  FILE *f = fopen(path, "rb");
  if (!f) Die(path);
  char *text = calloc(1, 1 << 20);
  const size_t n = fread(text, 1, (1 << 20) - 1, f);
  (void)n;
  fclose(f);
  for (char *at = text; (at = strstr(at, "set = 0, ")); ) memset(at, ' ', 9);  // Vulkan's, not OpenGL's
  return text;
}

static GLuint compile(GLenum stage, const char *text) {
  const GLuint shader = glCreateShader(stage);
  glShaderSource(shader, 1, &text, NULL);
  glCompileShader(shader);
  GLint ok = 0;
  glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    static char log[4096];
    glGetShaderInfoLog(shader, sizeof log, NULL, log);
    Die(log);
  }
  return shader;
}

static GLuint texture(int width, int height, GLenum internal) {
  GLuint t;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  glTexStorage2D(GL_TEXTURE_2D, 1, internal, width, height);
  const GLint p[] = { GL_TEXTURE_MIN_FILTER, GL_NEAREST, GL_TEXTURE_MAG_FILTER, GL_NEAREST,
                      GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE };
  for (int i = 0; i < 8; i += 2) glTexParameteri(GL_TEXTURE_2D, (GLenum)p[i], p[i + 1]);
  return t;
}

static void open_gl(const char *folder) {
  EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
  if (!eglInitialize(d, NULL, NULL) || !eglBindAPI(EGL_OPENGL_API)) Die("no EGL");
  const EGLint want[] = { EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 5, EGL_NONE };
  EGLContext c = eglCreateContext(d, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, want);
  if (!c || !eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c)) Die("no OpenGL 4.5");
  const char *names[SMW_LINE_KINDS] = { "ppu_tiles.frag", "ppu_mode7.frag", "ppu_pixels.frag" };
  const GLuint vertex = compile(GL_VERTEX_SHADER, read_shader(folder, "ppu.vert"));
  for (int i = 0; i < SMW_LINE_KINDS; i++) {
    programs[i] = glCreateProgram();
    glAttachShader(programs[i], vertex);
    glAttachShader(programs[i], compile(GL_FRAGMENT_SHADER, read_shader(folder, names[i])));
    glLinkProgram(programs[i]);
  }
  for (int i = 0; i < SMW_VRAM_COPIES; i++) video[i] = texture(256, 128, GL_RG8);
  lines = texture(SMW_LINE_TEXELS, 256, GL_RGBA8);
  sprites = texture(256, 256, GL_RG8), masks = texture(256, 256, GL_RG8);
  palettes = texture(256, 256, GL_RGB5_A1), pixels = texture(256, 256, GL_RGBA8);
  GLuint target, frame, array, buffer;
  target = texture(SMW_WIDTH, SMW_HEIGHT, GL_RGBA8);
  glGenFramebuffers(1, &frame), glBindFramebuffer(GL_FRAMEBUFFER, frame);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target, 0);
  glViewport(0, 0, SMW_WIDTH, SMW_HEIGHT);
  glGenVertexArrays(1, &array), glBindVertexArray(array);
  glGenBuffers(1, &buffer), glBindBuffer(GL_ARRAY_BUFFER, buffer);
  glEnableVertexAttribArray(0), glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);
}

static void put(GLuint t, int width, int rows, GLenum format, GLenum type, const void *data) {
  glBindTexture(GL_TEXTURE_2D, t);
  if (rows) glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, rows, format, type, data);
}
static void use(int unit, GLuint t) { glActiveTexture(GL_TEXTURE0 + (GLenum)unit), glBindTexture(GL_TEXTURE_2D, t); }

static void draw(const SmwPicture *p, uint32_t *out) {
  // Words as bytes, low then high, whatever the PC's byte order
  glActiveTexture(GL_TEXTURE0);
  for (int i = 0; i < SMW_VRAM_COPIES; i++) put(video[i], 256, 128, GL_RG, GL_UNSIGNED_BYTE, p->video[i]);
  put(lines, SMW_LINE_TEXELS, SMW_LINES, GL_RGBA, GL_UNSIGNED_BYTE, p->lines);
  put(sprites, 256, p->sprite_rows, GL_RG, GL_UNSIGNED_BYTE, p->sprites);
  put(masks, 256, p->mask_rows, GL_RG, GL_UNSIGNED_BYTE, p->masks);
  put(palettes, 256, p->palette_rows, GL_RGBA, GL_UNSIGNED_SHORT_1_5_5_5_REV, p->palettes);
  put(pixels, 256, SMW_LINES, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, p->pixels);
  for (int y = 0, end; y < SMW_LINES; y = end) {
    for (end = y + 1; end < SMW_LINES && p->kind[end] == p->kind[y] && p->vram[end] == p->vram[y]; end++) {}
    glUseProgram(programs[p->kind[y]]);
    if (p->kind[y] == SMW_LINE_PIXELS) use(0, pixels);
    else use(0, video[p->vram[y]]), use(1, lines), use(2, sprites), use(3, masks), use(4, palettes);
    // OpenGL's row 0 is clip space's -1; the console's is 1 (video_xenos.c)
    const float top = (float)y / 112.f - 1.f, bottom = (float)end / 112.f - 1.f;
    const float quad[] = { -1, top, 1, top, -1, bottom, 1, bottom };
    glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  }
  glReadPixels(0, 0, SMW_WIDTH, SMW_HEIGHT, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, out);
}

static int failures, pictures, kinds[SMW_LINE_KINDS], colors;

static void compare(const uint32_t *want, int number) {
  static uint32_t got[SMW_WIDTH * SMW_HEIGHT];
  const SmwPicture *p = &g_smw_picture;
  draw(p, got);
  pictures++;
  int wrong = 0, first = -1, changes = 0;
  for (int i = 0; i < SMW_WIDTH * SMW_HEIGHT; i++) {
    if (i && want[i] != want[i - 1]) changes++;
    if ((want[i] & 0xffffff) != (got[i] & 0xffffff) && !wrong++) first = i;
  }
  colors += changes > 1000;
  for (int y = 0; y < SMW_LINES; y++) kinds[p->kind[y]]++;
  if (wrong) {
    const int y = first / SMW_WIDTH;
    if (failures++ < 12) {
      printf("picture %d: %d pixels differ, the first at %d,%d: %06x, not %06x; kind %d, line", number, wrong,
             first % SMW_WIDTH, y, got[first] & 0xffffff, want[first] & 0xffffff, p->kind[y]);
      for (int i = 0; i < 40; i++) printf("%s%02x", i % 4 ? "" : " ", p->lines[y][i / 4][i % 4]);
      printf("\n");
    }
  }
  if (dump) {
    char path[1024];
    snprintf(path, sizeof path, "%s/%d.bin", dump, number);
    FILE *f = fopen(path, "wb");
    if (!f) Die(path);
    fwrite(p->kind, sizeof p->kind, 1, f), fwrite(p->vram, sizeof p->vram, 1, f);
    fwrite(p->lines, sizeof p->lines, 1, f), fwrite(p->sprites, sizeof p->sprites, 1, f);
    fwrite(p->masks, sizeof p->masks, 1, f), fwrite(p->palettes, sizeof p->palettes, 1, f);
    fwrite(p->video, sizeof p->video, 1, f), fwrite(want, 4, SMW_WIDTH * SMW_HEIGHT, f);
    fclose(f);
  }
}

static uint32_t state = 1;
static uint32_t rnd(uint32_t n) {
  state ^= state << 13, state ^= state >> 17, state ^= state << 5;
  return (uint32_t)((uint64_t)state * n >> 32);
}

static void random_registers(Ppu *p) {
  static const uint8_t modes[] = { 1, 1, 1, 1, 7, 7, 0, 3 };
  const bool seven = rnd(3) == 0;
  p->inidisp = (uint8_t)(rnd(12) == 0 ? 0x80 : rnd(3) ? 15 : rnd(16));
  p->bgmode = (uint8_t)((seven ? 7 : modes[rnd(8)]) | rnd(2) << 3 | (rnd(3) ? 0 : rnd(8) << 4));
  p->mosaic = (uint8_t)(rnd(4) ? 0 : rnd(256));
  p->bgTileAdr = (uint16_t)rnd(0x10000), p->m7sel = (uint8_t)((rnd(4) << 6) | rnd(4));
  p->setini = 0, p->obsel = (uint8_t)rnd(256);
  for (int i = 0; i < 4; i++) {
    p->bgXsc[i] = (uint8_t)rnd(256);
    p->hScroll[i] = (uint16_t)rnd(1024), p->vScroll[i] = (uint16_t)rnd(1024);
    p->m7matrix[i] = (int16_t)(rnd(4) ? (int)rnd(1024) - 512 : (int)rnd(65536) - 32768);
    p->m7matrix[i + 4] = (int16_t)rnd(0x2000);
  }
  if (rnd(2)) for (int i = 4; i < 8; i++) p->m7matrix[i] = (int16_t)(i < 6 ? rnd(1024) : rnd(1024));
  p->fixedColor = (uint16_t)(rnd(4) ? rnd(0x8000) : 0);
  p->windowsel = rnd(3) ? rnd(0x1000000) : 0, p->wbgobjlog = (uint16_t)rnd(0x1000);
  p->window1left = (uint8_t)rnd(256), p->window1right = (uint8_t)rnd(256);
  p->window2left = (uint8_t)rnd(256), p->window2right = (uint8_t)rnd(256);
  for (int i = 0; i < 2; i++) p->screenEnabled[i] = (uint8_t)(rnd(4) ? 0x17 : rnd(32)), p->screenWindowed[i] = (uint8_t)(rnd(2) ? rnd(32) : 0);
  p->cgadsub = (uint8_t)rnd(256), p->cgwsel = (uint8_t)(rnd(4) ? rnd(128) << 1 & 0x32 : rnd(128) << 1);
  // The engine starts a mosaic over at a window's edge in mode 7 and nowhere else; the chip does not
  if (PPU_mode(p) == 7 && p->mosaic & 1 && p->mosaic >> 4) p->screenWindowed[0] = p->screenWindowed[1] = 0;
}

static void random_memory(Ppu *p) {
  for (int i = 0; i < 0x8000; i++) p->vram[i] = (uint16_t)(rnd(3) ? rnd(0x10000) : 0);
  p->vramWriteCount++;
}

static void random_pictures(int count) {
  static uint32_t want[SMW_WIDTH * 240];
  Ppu *p = ppu_init();
  ppu_reset(p);
  for (int n = 0; n < count; n++) {
    if (n % 4 == 0) random_memory(p);
    for (int i = 0; i < 256; i++) p->cgram[i] = (uint16_t)rnd(0x8000), p->oam[i] = (uint16_t)rnd(0x10000);
    for (int i = 0; i < 32; i++) p->highOam[i] = (uint8_t)rnd(256);
    PpuBeginDrawing(p, (uint8_t *)want, SMW_WIDTH * 4, kPpuRenderFlags_NewRenderer);
    random_registers(p);
    const uint32_t every = 1 + rnd(60);
    int writes = 1;
    for (int line = 0; line <= SMW_LINES; line++) {
      if (line && rnd(every) == 0) switch (rnd(8)) {
        case 0: case 1: random_registers(p); break;
        case 2: p->cgram[rnd(256)] = (uint16_t)rnd(0x8000); break;
        case 3: p->fixedColor = (uint16_t)rnd(0x8000); break;
        case 4: p->window1left = (uint8_t)rnd(256), p->window1right = (uint8_t)rnd(256); break;
        case 5: p->hScroll[rnd(3)] = (uint16_t)rnd(1024); break;
        case 6: if (rnd(4) == 0 && line > 1 && writes < SMW_VRAM_COPIES) random_memory(p), writes++; break;
        case 7: p->vScroll[rnd(3)] = (uint16_t)rnd(1024); break;
      }
      smw_picture_run_line(p, line);
    }
    compare(want, n);
  }
}

int main(int argc, char **argv) {
  if (argc < 4) { fprintf(stderr, "picture_test SHADERS random PICTURES [SEED] | SHADERS ROM FRAMES [--any] [--dump DIR]\n"); return 2; }
  bool any = false;
  for (int i = 4; i < argc; i++) {
    if (!strcmp(argv[i], "--any")) any = true;
    else if (!strcmp(argv[i], "--dump") && i + 1 < argc) dump = argv[++i];
    else state = (uint32_t)strtoul(argv[i], NULL, 0) | 1;
  }
  open_gl(argv[1]);
  g_smw_picture_mode = SMW_PICTURE_BOTH;
  const int count = atoi(argv[3]);
  if (!strcmp(argv[2], "random")) random_pictures(count);
  else {
    char error[256] = "";
    size_t size = 0;
    uint8_t *rom;
    if (any) {
      FILE *f = fopen(argv[2], "rb");
      rom = malloc(8 << 20);
      if (!f || !rom) Die(argv[2]);
      size = fread(rom, 1, 8 << 20, f);
      fclose(f);
    } else if (!(rom = smw_host_read_rom(argv[2], &size, error, sizeof error))) Die(error);
    char dir[] = "/tmp/smw-picture-XXXXXX";
    if (!mkdtemp(dir) || chdir(dir)) Die("no temporary folder");
    if (!smw_host_start(rom, size, 48000, error, sizeof error)) Die(error);
    static int16_t sound[800 * 2];
    for (int f = 1; f <= count; f++) {
      const uint16_t pad = f < 400 ? (f % 60 < 4 ? SMW_START : 0)
          : (uint16_t)(SMW_Y | (f / 300 % 3 == 2 ? SMW_LEFT : SMW_RIGHT) | (f % 70 < 25 ? SMW_B : 0));
      smw_host_frame(pad, 0, 1);
      smw_host_audio(sound, 800);
      compare(smw_host_pixels(), f);
    }
  }
  printf("%d pictures, %d of them busy; lines: %d tiles, %d mode 7, %d the engine's; %d pictures differ\n", pictures,
         colors, kinds[0], kinds[1], kinds[2], failures);
  return failures != 0;
}
