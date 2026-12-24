/* Replaces gl_sdl.c: brings up pbGL and presents frames. */
#ifdef __ONADA__
#include "gl_engine.h"
#include "Oni_Platform.h"
#include "Oni_Persistance.h"
#include "xb_main.h"
#include <windows.h>
#include <hal/video.h>
#include <pbgl.h>

int GLgViewportWidth = 640;
int GLgViewportHeight = 480;
int GLgGameWidth = 640;
int GLgGameHeight = 480;

static int running = 0;
static int started = 0;

int xb_gl_is_running(void) { return running; }
int xb_gl_was_started(void) { return started; }

void *xb_gl_get_proc_address(const char *name)
{
	/* The engine only looks up optional extensions this way. It does
	   environment maps in two passes, so it needs none of them. */
	(void)name;
	return NULL;
}

int xb_gl_set_swap_interval(int interval) { pbgl_set_swap_interval(interval); return 0; }

void xb_gl_get_drawable_size(SDL_Window *w, int *width, int *height)
{
	(void)w;
	*width = GLgViewportWidth;
	*height = GLgViewportHeight;
}

void M3rSetGamma(float inGamma)
{
	GAMMA_RAMP_ENTRY ramp[256];
	int i;
	float g = inGamma + 0.5f; /* 0.5 in the options screen is neutral */
	if (g < 0.1f) g = 0.1f;
	for (i = 0; i < 256; i++) {
		int v = (int)(powf(i / 255.0f, 1.0f / g) * 255.0f + 0.5f);
		if (v > 255) v = 255;
		ramp[i].red = ramp[i].green = ramp[i].blue = (unsigned char)v;
	}
	XVideoSetGammaRamp(0, ramp, 256);
}

UUtBool gl_platform_initialize(void)
{
	if (!running) {
		int err;
		xb_log_memory("before GL");
		err = pbgl_init(TRUE);
		if (err != 0) {
			xb_log("pbgl_init failed (%d)", err);
			return UUcFalse;
		}
		pbgl_set_swap_interval(1);
		running = started = 1;
		xb_gl_started();
		xb_log_memory("after GL");
	}
	gl->display_mode.width = GLgGameWidth;
	gl->display_mode.height = GLgGameHeight;
	gl->display_mode.bitDepth = 32;
	M3rSetGamma(ONrPersist_GetGamma());
	return UUcTrue;
}

void gl_platform_dispose(void)
{
	if (running) pbgl_shutdown();
	running = 0;
}

void gl_display_back_buffer(void) { pbgl_swap_buffers(); }
void gl_matrox_display_back_buffer(void) { pbgl_swap_buffers(); }

int gl_enumerate_valid_display_modes(M3tDisplayMode display_mode_list[M3cMaxDisplayModes])
{
	display_mode_list[0].width = 640;
	display_mode_list[0].height = 480;
	display_mode_list[0].bitDepth = 32;
	display_mode_list[0].platformData = 0;
	return 1;
}
#endif
