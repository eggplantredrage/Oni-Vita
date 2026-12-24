/* Program entry for the Xbox build. */
#include "xbox_compat.h"
#include "xb_main.h"
#include "xb_vm.h"
#include <windows.h>
#include <xboxkrnl/xboxkrnl.h>
#include <hal/video.h>
#include <hal/xbox.h>
#include <hal/debug.h>
#include <nxdk/mount.h>
#include <pbkit/pbkit.h>
#include <SDL.h>

#define GAME_STACK_SIZE (512 * 1024)

extern int ONrXbox_GameMain(int argc, char *argv[]);
extern void xb_text_visible(void);
extern int xb_gl_is_running(void);
extern int xb_gl_was_started(void);

void xb_show_text_screen(void)
{
	if (xb_gl_is_running()) {
		pb_show_debug_screen();
		debugClearScreen();
	}
	xb_text_visible();
}

static int game(void *unused)
{
	static char *args[] = { "oni", NULL };
	(void)unused;
	return ONrXbox_GameMain(1, args);
}

static DWORD WINAPI game_thread(void *unused)
{
	(void)unused;
	return xb_guarded_call(game, NULL);
}

int main(void)
{
	HANDLE t;
	const char *v;

	XVideoSetMode(640, 480, 32, REFRESH_DEFAULT);

	if (!nxIsDriveMounted('E')) nxMountDrive('E', "\\Device\\Harddisk0\\Partition1\\");
	CreateDirectoryA("E:\\UDATA", NULL);
	CreateDirectoryA(XB_SAVE_DIR, NULL);

	xb_log("Oni for Xbox");
	xb_log_memory("start");

	v = xb_getenv("ONI_RAW_CACHE_MB");
	xb_vm_set_cache_size((v && atoi(v) > 0 ? atoi(v) : 8) * 1024 * 1024);

	SDL_SetMainReady();
	if (SDL_Init(SDL_INIT_TIMER | SDL_INIT_GAMECONTROLLER) != 0)
		xb_log("SDL_Init: %s", SDL_GetError());

	/* The engine needs more stack than the 64 KB that threads get here. */
	t = CreateThread(NULL, GAME_STACK_SIZE, game_thread, NULL, 0, NULL);
	if (t) {
		WaitForSingleObject(t, INFINITE);
	} else {
		xb_log("could not start the game thread");
	}

	/* Getting here before anything was drawn means that startup failed: leave
	   the messages on screen long enough to read them. */
	if (!xb_gl_was_started()) {
		xb_log("Oni could not start. The reason should be above. The folder GameDataFolder");
		xb_log("(from a PC copy of Oni) has to be next to default.xbe.");
		xb_log("Returning to the dashboard in 20 seconds.");
		xb_log_close();
		Sleep(20000);
	}
	xb_log_close();
	HalReturnToFirmware(HalQuickRebootRoutine);
	return 0;
}
