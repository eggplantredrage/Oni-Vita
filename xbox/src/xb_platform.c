/* Replaces Oni_Platform_SDL.c. */
#include "BFW.h"
#include "Oni_Platform.h"
#include "xb_main.h"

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

void ONrPlatform_CopyAkiraToScreen(UUtUns16 w, UUtUns16 h, UUtUns16 rb, UUtUns16 *base)
{
	(void)w; (void)h; (void)rb; (void)base;
}
