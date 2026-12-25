/* Replaces Oni_Platform_SDL.c, and the bits of SDL that the engine calls. */
#include "BFW.h"
#include "Oni_Platform.h"
#include "vita_main.h"
#include "psp_sdl.h"
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>

UUtError ONrPlatform_Initialize(ONtPlatformData *outPlatformData)
{
	/* There is no window. The engine only checks that this is not NULL. */
	outPlatformData->gameWindow = (UUtWindow)outPlatformData;
	return UUcError_None;
}
UUtBool ONrPlatform_IsForegroundApp(void) { return UUcTrue; }
void ONrPlatform_Terminate(void) {}
void ONrPlatform_Update(void) {}
void ONrPlatform_ErrorHandler(UUtError theError, char *debugDescription, UUtInt32 userDescriptionRef, char *message)
{
	(void)userDescriptionRef;
	xb_log("Oni error %d: %s, %s", (int)theError, debugDescription, message);
}
void ONrPlatform_CopyAkiraToScreen(UUtUns16 w, UUtUns16 h, UUtUns16 rb, UUtUns16 *base) { (void)w; (void)h; (void)rb; (void)base; }

Uint64 SDL_GetPerformanceCounter(void) { return sceKernelGetProcessTimeWide(); }
Uint64 SDL_GetPerformanceFrequency(void) { return 1000000; }
Uint32 SDL_GetTicks(void) { return (Uint32)(sceKernelGetProcessTimeWide() / 1000); }
void SDL_Delay(Uint32 ms) { sceKernelDelayThread(ms ? ms * 1000 : 100); }

void vita_yield(void) { sceKernelDelayThread(20); }

/* The engine has one timer: it reads the controls 60 times a second. */
static struct { SDL_TimerCallback call; void *param; Uint32 interval; SceUID thread; volatile int run; } timer;
static int timer_thread(SceSize n, void *p)
{
	SceInt64 next = sceKernelGetProcessTimeWide();
	(void)n; (void)p;
	while (timer.run) {
		SceInt64 now;
		Uint32 i = timer.call(timer.interval, timer.param);
		if (!i) break;
		next += i * 1000;
		now = sceKernelGetProcessTimeWide();
		if (next < now - 100000) next = now;   /* the Vita was asleep */
		if (next > now) sceKernelDelayThread((SceUInt)(next - now));
	}
	return 0;
}
SDL_TimerID SDL_AddTimer(Uint32 interval, SDL_TimerCallback cb, void *param)
{
	timer.call = cb;
	timer.param = param;
	timer.interval = interval;
	timer.run = 1;
	timer.thread = sceKernelCreateThread("controls", timer_thread, 130, 64 * 1024, 0, 0, NULL);
	if (timer.thread < 0) { xb_log("no controls (%08x)", (unsigned)timer.thread); return 0; }
	sceKernelStartThread(timer.thread, 0, NULL);
	return 1;
}
int SDL_RemoveTimer(SDL_TimerID id)
{
	(void)id;
	timer.run = 0;
	sceKernelWaitThreadEnd(timer.thread, NULL, NULL);
	sceKernelDeleteThread(timer.thread);
	return 1;
}
