/* The few SDL names the shared engine's headers and its host-independent sources use, for a console with no SDL:
 * types, key numbers, a lock and a clock. compat/sdl_xbox360.c has the functions; there is no window, renderer or
 * event queue behind these, and nothing that needs one is in the console build (../engine_sources.cmake). */
#ifndef SMW_X360_SDL_H
#define SMW_X360_SDL_H

/* The engine's own SDL boundary (desktop/sdl_compat.h) is for a desktop; this file, force-included, stands in for it. */
#define SNESRECOMP_DESKTOP_SDL_COMPAT_H
#define SDL_SCANCODE_COUNT SDL_NUM_SCANCODES

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <limits.h>

#ifndef SSIZE_MAX  // POSIX's, which newlib leaves out; recomp-persistence-core uses it
#define SSIZE_MAX LONG_MAX
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef uint8_t Uint8;
typedef uint16_t Uint16;
typedef int16_t Sint16;
typedef uint32_t Uint32;
typedef int32_t Sint32;
typedef uint64_t Uint64;
typedef Sint32 SDL_Keycode;
typedef int SDL_Keymod;
typedef Uint32 SDL_WindowFlags;
typedef Sint32 SDL_JoystickID;

typedef struct SDL_Window SDL_Window;
typedef struct SDL_Renderer SDL_Renderer;
typedef struct SDL_Texture SDL_Texture;
typedef struct SDL_GameController SDL_GameController;
typedef struct SDL_mutex SDL_mutex;
typedef struct SDL_Rect { int x, y, w, h; } SDL_Rect;

/* A-Z and the named keys, in USB HID order as SDL numbers them. */
typedef enum SDL_Scancode {
  SDL_SCANCODE_UNKNOWN = 0,
  SDL_SCANCODE_A = 4, SDL_SCANCODE_B, SDL_SCANCODE_C, SDL_SCANCODE_D, SDL_SCANCODE_E, SDL_SCANCODE_F,
  SDL_SCANCODE_G, SDL_SCANCODE_H, SDL_SCANCODE_I, SDL_SCANCODE_J, SDL_SCANCODE_K, SDL_SCANCODE_L,
  SDL_SCANCODE_M, SDL_SCANCODE_N, SDL_SCANCODE_O, SDL_SCANCODE_P, SDL_SCANCODE_Q, SDL_SCANCODE_R,
  SDL_SCANCODE_S, SDL_SCANCODE_T, SDL_SCANCODE_U, SDL_SCANCODE_V, SDL_SCANCODE_W, SDL_SCANCODE_X,
  SDL_SCANCODE_Y, SDL_SCANCODE_Z,
  SDL_SCANCODE_RETURN = 40, SDL_SCANCODE_ESCAPE, SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_TAB, SDL_SCANCODE_SPACE,
  SDL_SCANCODE_BACKSLASH = 49,
  SDL_SCANCODE_RIGHT = 79, SDL_SCANCODE_LEFT, SDL_SCANCODE_DOWN, SDL_SCANCODE_UP,
  SDL_SCANCODE_LCTRL = 224, SDL_SCANCODE_LSHIFT, SDL_SCANCODE_LALT,
  SDL_SCANCODE_RCTRL = 228, SDL_SCANCODE_RSHIFT, SDL_SCANCODE_RALT,
  SDL_NUM_SCANCODES = 512
} SDL_Scancode;

SDL_mutex *SDL_CreateMutex(void);
void SDL_DestroyMutex(SDL_mutex *mutex);
int SDL_LockMutex(SDL_mutex *mutex);
int SDL_UnlockMutex(SDL_mutex *mutex);
Uint32 SDL_GetTicks(void);
Uint64 SDL_GetPerformanceCounter(void);
Uint64 SDL_GetPerformanceFrequency(void);
void SDL_Delay(Uint32 ms);

#ifdef __cplusplus
}
#endif
#endif
