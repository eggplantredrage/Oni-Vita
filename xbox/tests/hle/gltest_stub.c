/* Draws known shapes through pbGL and the test GPU in softgpu.h. */
#include "softgpu.h"
#include "xb_main.h"
int pb_finished(void) { return 0; }
DWORD pb_get_vbl_counter(void) { static DWORD v; return ++v; } DWORD pb_wait_for_vbl(void) { return pb_get_vbl_counter(); }

static void quad(float x0, float y0, float x1, float y1, float z, float q0, float q1, unsigned rgba)
{
	/* like the engine: screen space, z negated, texture coordinates over w */
	float X[4] = { x0, x1, x1, x0 }, Y[4] = { y0, y0, y1, y1 }, U[4] = { 0, 2, 2, 0 }, Vv[4] = { 0, 0, 2, 2 }, Q[4] = { q0, q0, q1, q1 }; int i;
	glBegin(GL_QUADS);
	for (i = 0; i < 4; i++) { glColor4ub(rgba >> 24, rgba >> 16, rgba >> 8, rgba); glTexCoord4f(U[i] * Q[i], Vv[i] * Q[i], 0, Q[i]); glVertex3f(X[i], Y[i], -z); }
	glEnd();
}
static int gltest(void *u)
{
	static uint16_t t4[64 * 64 + 32 * 32 + 16 * 16 + 8 * 8 + 4 * 4 + 2 * 2 + 1]; static uint8_t dxt[16 * 16 * 8]; int x, y, i, f; GLuint id[2]; float fc[4] = { .25f, .25f, .25f, 0 };
	for (y = 0; y < 64; y++) for (x = 0; x < 64; x++) t4[y * 64 + x] = (x < 4 || y < 4) ? 0xFFFF : (x < 32) == (y < 32) ? 0xFC30 : (0xF000 | (x / 4) << 4 | (y / 4)); /* A R G B */
	for (y = 0; y < 16; y++) for (x = 0; x < 16; x++) { uint8_t *k = dxt + (y * 16 + x) * 8; int a = (x + y) & 1; k[1] = a ? 0xF8 : 0x07; k[0] = a ? 0 : 0xE0; k[2] = k[3] = 0; k[4] = 0; k[5] = 0; k[6] = 0x55; k[7] = 0x55; }
	i = pbgl_init(1); xb_log("GLTEST: pbgl_init %d", i);
	glViewport(0, 0, 640, 480); glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, 640, 480, 0, 0, 1); glMatrixMode(GL_MODELVIEW); glLoadIdentity();
	glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL);
	glGenTextures(2, id); glBindTexture(GL_TEXTURE_2D, id[0]); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	i = pbgl_tex_upload(GL_RGBA4, 64, 64, 1, t4); if (i) err("upload 4444"); glBindTexture(GL_TEXTURE_2D, id[1]); i = pbgl_tex_upload(PBGL_D3D_DXT1, 64, 64, 0, dxt); if (i) err("upload dxt1");
	for (f = 0; f < 2; f++) {
		tri_left = 100000; glClearColor(.1f, .1f, .2f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, id[0]); quad(20, 20, 200, 200, .5f, 1, 1, 0xFFFFFFFF);          /* plain    */
		quad(220, 20, 400, 200, .5f, .2f, 1, 0xFFFFFFFF);                                                                      /* perspective */
		glBindTexture(GL_TEXTURE_2D, id[1]); quad(420, 20, 600, 200, .5f, 1, 1, 0xFFFFFFFF);                                    /* DXT1     */
		glDisable(GL_TEXTURE_2D); quad(20, 220, 120, 320, .3f, 1, 1, 0xFF0000FF); quad(60, 260, 160, 360, .4f, 1, 1, 0x00FF00FF); quad(90, 230, 190, 300, .2f, 1, 1, 0x3060FF80); /* depth, alpha */
		glFogi(GL_FOG_MODE, GL_LINEAR); glFogf(GL_FOG_START, .975f); glFogf(GL_FOG_END, 1.f); glFogfv(GL_FOG_COLOR, fc); glEnable(GL_FOG);
		for (i = 0; i < 6; i++) quad(220 + i * 64, 220, 280 + i * 64, 320, .97f + i * .006f, 1, 1, 0xFFC000FF);                   /* more and more fog */
		glDisable(GL_FOG);
		glBegin(GL_POLYGON); for (i = 0; i < 5; i++) { glColor4ub(255, i * 60, 255 - i * 60, 255); glVertex3f(500 + 60 * cosf(i * 1.2566f), 400 + 60 * sinf(i * 1.2566f), -.1f); } glEnd();
		tri_left = 0; begins = prims = 0;
		for (i = 0; i < 30000; i++) { glBegin(GL_TRIANGLES); glColor4ub(1, 2, 3, 4); glTexCoord4f(0, 0, 0, 1); glVertex3f(1, 1, 0); glVertex3f(2, 1, 0); glVertex3f(1, 2, 0); glEnd(); } /* a heavy frame */
		glBegin(GL_QUADS); for (i = 0; i < 40000; i++) glVertex3f(1, 1, 0); glEnd();
		pbgl_swap_buffers();
		if (prims != 40000) err("lost primitives");
	}
	xb_log("GLTEST: %u errors, %u primitives in %u batches, %u rewinds, at most %u of %u KB used", errors, prims, begins, resets, high / 1024, cap / 1024);
	Sleep(5000); return 0;
}
int SDL_Init(unsigned f) { xb_guarded_call(gltest, 0); return 0; }
