// compat/SDL.h's functions over POSIX threads and clocks, which the console's SDK and the PC both have.
#include <pthread.h>
#include <stdlib.h>
#include <time.h>

#include "compat/SDL.h"

struct SDL_mutex { pthread_mutex_t lock; };

SDL_mutex *SDL_CreateMutex(void) {
  SDL_mutex *mutex = malloc(sizeof(*mutex));
  pthread_mutexattr_t recursive;  // as SDL's are
  if (!mutex) return NULL;
  pthread_mutexattr_init(&recursive);
  pthread_mutexattr_settype(&recursive, PTHREAD_MUTEX_RECURSIVE);
  if (pthread_mutex_init(&mutex->lock, &recursive)) { free(mutex); mutex = NULL; }
  pthread_mutexattr_destroy(&recursive);
  return mutex;
}
void SDL_DestroyMutex(SDL_mutex *mutex) {
  if (!mutex) return;
  pthread_mutex_destroy(&mutex->lock);
  free(mutex);
}
int SDL_LockMutex(SDL_mutex *mutex) { return mutex ? pthread_mutex_lock(&mutex->lock) : -1; }
int SDL_UnlockMutex(SDL_mutex *mutex) { return mutex ? pthread_mutex_unlock(&mutex->lock) : -1; }

Uint64 SDL_GetPerformanceFrequency(void) { return 1000000000u; }
Uint64 SDL_GetPerformanceCounter(void) {
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  return (Uint64)now.tv_sec * 1000000000u + (Uint64)now.tv_nsec;
}
Uint32 SDL_GetTicks(void) { return (Uint32)(SDL_GetPerformanceCounter() / 1000000u); }
void SDL_Delay(Uint32 ms) {
  struct timespec wait = { (time_t)(ms / 1000), (long)(ms % 1000) * 1000000 };
  nanosleep(&wait, NULL);
}

#ifdef __XSDK__
// newlib's clock() asks times(), which xsdk does not have. The engine only takes differences of it.
clock_t clock(void) {
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  return (clock_t)((uint64_t)now.tv_sec * CLOCKS_PER_SEC + (uint64_t)now.tv_nsec / (1000000000u / CLOCKS_PER_SEC));
}
#endif
