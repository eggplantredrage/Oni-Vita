/* Replaces gl_sdl.c: brings up the screen and presents frames. */
#ifdef __ONADA__
#include "gl_engine.h"
#include "Oni_Platform.h"
#include "Oni_Persistance.h"
#include "psp_main.h"
#include "psp_gl.h"

/* The menus are made for 480 lines, so the engine draws for a screen of that
   height in the shape of the PSP's, and the graphics chip scales it down. */
#define WIDTH  848
#define HEIGHT 480

int GLgViewportWidth = WIDTH, GLgViewportHeight = HEIGHT;
int GLgGameWidth = WIDTH, GLgGameHeight = HEIGHT;
static int running;

void xb_gl_get_drawable_size(void *w, int *width, int *height) { (void)w; *width = WIDTH; *height = HEIGHT; }
void M3rSetGamma(float inGamma) { (void)inGamma; }

UUtBool gl_platform_initialize(void)
{
	if (!running) {
		if (psp_gl_init(WIDTH, HEIGHT) != 0) { xb_log("no memory for graphics"); return UUcFalse; }
		running = 1;
		xb_log_memory("after graphics");
	}
	gl->display_mode.width = GLgGameWidth;
	gl->display_mode.height = GLgGameHeight;
	gl->display_mode.bitDepth = 32;
	return UUcTrue;
}

void gl_platform_dispose(void) { if (running) psp_gl_shutdown(); running = 0; }

void psp_frame_done(void);
void gl_display_back_buffer(void)
{
	M3tGeomCamera *camera = NULL;
	float n, f;
	psp_gl_swap();
	M3rCamera_GetActive(&camera);
	if (camera) {
		M3rCamera_GetStaticData(camera, NULL, NULL, &n, &f);
		if (n > 0 && f > n) psp_gl_set_planes(n, f);
	}
	psp_frame_done();
}
void gl_matrox_display_back_buffer(void) { gl_display_back_buffer(); }

int gl_enumerate_valid_display_modes(M3tDisplayMode display_mode_list[M3cMaxDisplayModes])
{
	display_mode_list[0].width = WIDTH;
	display_mode_list[0].height = HEIGHT;
	display_mode_list[0].bitDepth = 32;
	display_mode_list[0].platformData = 0;
	return 1;
}
#endif
