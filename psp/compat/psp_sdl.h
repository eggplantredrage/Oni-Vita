/* The few SDL calls that the engine itself makes. See src/psp_platform.c. */
#ifndef PSP_SDL_H
#define PSP_SDL_H
#include <stdint.h>
typedef uint8_t Uint8; typedef uint16_t Uint16; typedef uint32_t Uint32; typedef uint64_t Uint64;
typedef int32_t Sint32; typedef int64_t Sint64;
typedef struct SDL_Window SDL_Window;
typedef int SDL_TimerID;
typedef void *SDL_GLContext;
typedef Uint32 (*SDL_TimerCallback)(Uint32 interval, void *param);
SDL_TimerID SDL_AddTimer(Uint32 interval, SDL_TimerCallback cb, void *param);
int    SDL_RemoveTimer(SDL_TimerID id);
Uint32 SDL_GetTicks(void);
void   SDL_Delay(Uint32 ms);
Uint64 SDL_GetPerformanceCounter(void);
Uint64 SDL_GetPerformanceFrequency(void);
static inline const char *SDL_GetError(void) { return ""; }
#define SDL_WINDOW_METAL 0
#define SDL_BUTTON_LEFT 1
#endif
