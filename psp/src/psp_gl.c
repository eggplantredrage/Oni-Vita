#include "psp_gl.h"
#include "psp_main.h"
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <malloc.h>
#include <string.h>
#include <stdlib.h>
#include "xbox_gl.h"

#define SCREEN_W 480
#define SCREEN_H 272
#define STRIDE   512
#define FB_BYTES (STRIDE * SCREEN_H * 4)

/* Three screen buffers and the depth buffer just fit into the 2 MB of VRAM. So
   one is shown, one is ready or being drawn, and nothing waits for the beam. */
#define FB(n)    ((void *)((n) * FB_BYTES))
#define DEPTH    ((void *)(3 * FB_BYTES))

#define MAX_VERTICES 22000
#define MAX_INDICES  48000
#define LIST_BYTES   (192 * 1024)

/* One is filled by the CPU while the GPU draws the other. */
typedef struct { uint32_t *list; PspVertex *vertices; uint16_t *indices; } Frame;
static Frame frames[2];
static int current, drawing_to = 1, shown = 0, started;

PspVertex *psp_gl_next;
static PspVertex *batch_start;
static uint16_t *index_next, *index_start;
float psp_gl_depth_a = 1.004f, psp_gl_depth_b = -4.008f;
static float z_near = 2.0f, z_far = 1000.0f;
static int logical_w = 640, logical_h = 480;
PspGlStats psp_gl_stats;
static uint32_t frame_number;

/* ---------------------------------------------------------------- textures */
typedef struct {
	uint8_t *data;
	uint32_t bytes;
	uint16_t width, height;
	uint8_t  used, format, levels, swizzled, has_alpha, is_alpha;
	uint8_t  wrap_s, wrap_t, min_filter;
	struct { uint32_t offset; uint16_t w, h, stride; } level[8];
} Texture;

#define MAX_TEXTURES 1024
static Texture textures[MAX_TEXTURES];
static int bound, texturing;
static int applied = -1;                  /* texture that the GPU is set to */
static int uploads;

/* memory that the GPU may still be reading */
static struct { void *p; uint32_t frame; } dying[MAX_TEXTURES];
static int dying_count;

static uint32_t __attribute__((aligned(16))) clut_gray[256], clut_alpha[256];

/* ------------------------------------------------------------------- state */
static struct {
	int blend_src, blend_dst, depth_test, depth_func, depth_mask, fog, texture;
	uint32_t constant;
} st;
static uint32_t color = 0xFFFFFFFF;
static uint32_t clear_color;
static float fog_start = 0.975f, fog_end = 1.0f;
static uint32_t fog_color = 0x404040;

static void flush(void)
{
	int n = index_next - index_start;
	if (n) {
		sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_INDEX_16BIT | GU_TRANSFORM_3D,
			n, index_start, batch_start);
		psp_gl_stats.draws++;
		psp_gl_stats.triangles += n / 3;
	}
	batch_start = psp_gl_next;
	index_start = index_next;
}

static int blend_factor(int f, int src, uint32_t *fix)
{
	*fix = 0;
	switch (f) {
		case GL_ZERO:                return GU_FIX;
		case GL_ONE:                 *fix = 0xFFFFFF; return GU_FIX;
		case GL_SRC_ALPHA:           return GU_SRC_ALPHA;
		case GL_ONE_MINUS_SRC_ALPHA: return GU_ONE_MINUS_SRC_ALPHA;
		case GL_DST_ALPHA:           return GU_DST_ALPHA;
		case GL_ONE_MINUS_DST_ALPHA: return GU_ONE_MINUS_DST_ALPHA;
		case GL_SRC_COLOR:
		case GL_DST_COLOR:           return 0;          /* "the other color" */
		case GL_ONE_MINUS_SRC_COLOR:
		case GL_ONE_MINUS_DST_COLOR: return 1;
		case GL_CONSTANT_ALPHA:           *fix = st.constant; return GU_FIX;
		case GL_ONE_MINUS_CONSTANT_ALPHA: *fix = 0xFFFFFF - st.constant; return GU_FIX;
	}
	(void)src;
	*fix = 0xFFFFFF;
	return GU_FIX;
}

static void apply_blend(void)
{
	uint32_t a, b;
	int s = blend_factor(st.blend_src, 1, &a), d = blend_factor(st.blend_dst, 0, &b);
	sceGuBlendFunc(GU_ADD, s, d, a, b);
}

static void apply_depth(void)
{
	if (st.depth_test) sceGuEnable(GU_DEPTH_TEST); else sceGuDisable(GU_DEPTH_TEST);
	sceGuDepthFunc(st.depth_func == GL_ALWAYS ? GU_ALWAYS : GU_LEQUAL);
	/* without the test, nothing is written in GL either */
	sceGuDepthMask(st.depth_mask && st.depth_test ? GU_FALSE : GU_TRUE);
}

static float w_at(float z) { return z >= psp_gl_depth_a - 1e-5f ? 1e6f : psp_gl_depth_b / (z - psp_gl_depth_a); }

static void apply_fog(void)
{
	if (st.fog && fog_end > fog_start) {
		/* Oni's fog is linear in screen z, that of the PSP in distance. This line
		   meets the original curve at 0 and 75 percent. */
		float a = w_at(fog_start), b = w_at(fog_start + 0.75f * (fog_end - fog_start));
		sceGuFog(a, a + (b - a) / 0.75f, fog_color);
		sceGuEnable(GU_FOG);
	} else sceGuDisable(GU_FOG);
}

static void apply_projection(void)
{
	/* from (x w, y w, -w) to clip space */
	ScePspFMatrix4 m;
	memset(&m, 0, sizeof(m));
	m.x.x = 2.0f / logical_w;
	m.y.y = -2.0f / logical_h;
	m.z.x = 1.0f;
	m.z.y = -1.0f;
	m.z.z = -(2.0f * psp_gl_depth_a - 1.0f);
	m.w.z = 2.0f * psp_gl_depth_b;
	m.z.w = -1.0f;
	sceGuSetMatrix(GU_PROJECTION, &m);
}

static void apply_texture(void)
{
	const Texture *t = &textures[bound];
	int i, max;
	if (!texturing || !bound || !t->data) {
		if (applied != 0) { sceGuDisable(GU_TEXTURE_2D); applied = 0; }
		return;
	}
	if (applied == bound) return;
	if (applied <= 0) sceGuEnable(GU_TEXTURE_2D);
	max = t->levels - 1;
	sceGuTexMode(t->format, max, 0, t->swizzled);
	for (i = 0; i <= max; i++)
		sceGuTexImage(i, t->level[i].w, t->level[i].h, t->level[i].stride, t->data + t->level[i].offset);
	if (t->format == GU_PSM_T8) {
		sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
		sceGuClutLoad(256 / 8, t->is_alpha ? clut_alpha : clut_gray);
	}
	sceGuTexFunc(GU_TFX_MODULATE, t->has_alpha ? GU_TCC_RGBA : GU_TCC_RGB);
	sceGuTexFilter(max > 0 ? GU_LINEAR_MIPMAP_NEAREST : GU_LINEAR, GU_LINEAR);
	sceGuTexWrap(t->wrap_s ? GU_CLAMP : GU_REPEAT, t->wrap_t ? GU_CLAMP : GU_REPEAT);
	if (uploads) { sceGuTexFlush(); uploads = 0; }
	applied = bound;
}

static void apply_all(void)
{
	static ScePspFMatrix4 one = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } };
	sceGuDrawBufferList(GU_PSM_8888, FB(drawing_to), STRIDE);
	sceGuDepthBuffer(DEPTH, STRIDE);
	sceGuOffset(2048 - SCREEN_W / 2, 2048 - SCREEN_H / 2);
	sceGuViewport(2048, 2048, SCREEN_W, SCREEN_H);
	sceGuDepthRange(0, 65535);
	sceGuScissor(0, 0, SCREEN_W, SCREEN_H);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuEnable(GU_CLIP_PLANES);
	sceGuDisable(GU_CULL_FACE);
	sceGuDisable(GU_LIGHTING);
	sceGuDisable(GU_ALPHA_TEST);
	sceGuDisable(GU_DITHER);
	sceGuShadeModel(GU_SMOOTH);
	sceGuEnable(GU_BLEND);
	sceGuTexScale(1.0f, 1.0f);
	sceGuTexOffset(0.0f, 0.0f);
	sceGuTexLevelMode(GU_TEXTURE_AUTO, 0.0f);
	sceGuSetMatrix(GU_VIEW, &one);
	sceGuSetMatrix(GU_MODEL, &one);
	sceGuSetMatrix(GU_TEXTURE, &one);
	apply_projection();
	apply_blend();
	apply_depth();
	apply_fog();
	sceGuDisable(GU_TEXTURE_2D);
	applied = 0;
	uploads = 1;
}

/* ------------------------------------------------------------------ frames */
static void begin_list(void)
{
	Frame *f = &frames[current];
	sceGuStart(GU_SEND, f->list);
	psp_gl_next = batch_start = f->vertices;
	index_next = index_start = f->indices;
	apply_all();
}

static void send_list(void)
{
	flush();
	sceGuFinish();
	/* vertices, textures and palettes were written through the cache */
	sceKernelDcacheWritebackAll();
	sceGuSendList(GU_TAIL, frames[current].list, NULL);
}

static void free_dying(int all)
{
	int i, n = 0;
	for (i = 0; i < dying_count; i++) {
		if (all || frame_number - dying[i].frame >= 2) free(dying[i].p);
		else dying[n++] = dying[i];
	}
	dying_count = n;
}

/* The buffers are full: draw what there is and go on in the same picture. */
static void split_frame(void)
{
	send_list();
	sceGeDrawSync(0);
	free_dying(1);
	begin_list();
}

void psp_gl_wait(void)
{
	if (!started) return;
	split_frame();
}

void psp_gl_swap(void)
{
	uint32_t t = sceKernelGetSystemTimeLow();
	static int ready = -1;

	flush();
	sceGuFinish();
	sceGeDrawSync(0);                 /* the picture before this one */
	psp_gl_stats.waited_us += sceKernelGetSystemTimeLow() - t;
	if (ready >= 0) {
		/* no faster than the screen */
		static unsigned last;
		if (sceDisplayGetVcount() == last) sceDisplayWaitVblankStart();
		last = sceDisplayGetVcount();
		sceDisplaySetFrameBuf((uint8_t *)sceGeEdramGetAddr() + (uint32_t)FB(ready), STRIDE, PSP_DISPLAY_PIXEL_FORMAT_8888, PSP_DISPLAY_SETBUF_NEXTFRAME);
		shown = ready;
	}
	sceKernelDcacheWritebackAll();
	sceGuSendList(GU_TAIL, frames[current].list, NULL);
	ready = drawing_to;
	drawing_to = (drawing_to + 1) % 3;
	current ^= 1;
	frame_number++;
	psp_gl_stats.frames++;
	free_dying(0);
	begin_list();
}

int psp_gl_init(int width, int height)
{
	int i;
	if (started) return 0;
	logical_w = width;
	logical_h = height;
	for (i = 0; i < 2; i++) {
		frames[i].list = memalign(64, LIST_BYTES);
		frames[i].vertices = memalign(64, MAX_VERTICES * sizeof(PspVertex));
		frames[i].indices = memalign(64, MAX_INDICES * sizeof(uint16_t));
		if (!frames[i].list || !frames[i].vertices || !frames[i].indices) return -1;
		sceKernelDcacheWritebackInvalidateRange(frames[i].list, LIST_BYTES);
	}
	for (i = 0; i < 256; i++) {
		clut_gray[i] = 0xFF000000 | i * 0x010101;
		clut_alpha[i] = (uint32_t)i << 24 | 0xFFFFFF;
	}
	st.blend_src = GL_ONE;
	st.blend_dst = GL_ZERO;
	st.depth_func = GL_LEQUAL;
	st.depth_mask = 1;

	sceGuInit();
	memset((uint8_t *)sceGeEdramGetAddr() + 0x40000000, 0, 3 * FB_BYTES);
	sceDisplaySetMode(0, SCREEN_W, SCREEN_H);
	sceDisplaySetFrameBuf(sceGeEdramGetAddr(), STRIDE, PSP_DISPLAY_PIXEL_FORMAT_8888, PSP_DISPLAY_SETBUF_NEXTFRAME);
	started = 1;
	begin_list();
	return 0;
}

void psp_gl_shutdown(void)
{
	if (!started) return;
	send_list();
	sceGeDrawSync(0);
	sceGuTerm();
	started = 0;
}

void psp_gl_set_planes(float n, float f)
{
	if (n == z_near && f == z_far && frame_number > 1) return;
	z_near = n;
	z_far = f;
	psp_gl_depth_a = (f + n) / (f - n);
	psp_gl_depth_b = -2.0f * f * n / (f - n);
	flush();
	apply_projection();
	apply_fog();
}

/* ---------------------------------------------------------------- polygons */
void psp_gl_polygon_begin(void)
{
	Frame *f = &frames[current];
	apply_texture();
	if (psp_gl_next - f->vertices > MAX_VERTICES - 16 || index_next - f->indices > MAX_INDICES - 48 ||
	    sceGuCheckList() > LIST_BYTES - 4096) {
		split_frame();
		apply_texture();
	}
}

void psp_gl_polygon_end(int n)
{
	int base = psp_gl_next - n - batch_start, i;
	uint16_t *p = index_next;
	for (i = 2; i < n; i++) {
		p[0] = base;
		p[1] = base + i - 1;
		p[2] = base + i;
		p += 3;
	}
	index_next = p;
}

void psp_gl_line(const PspVertex *a, const PspVertex *b)
{
	flush();
	psp_gl_next[0] = *a;
	psp_gl_next[1] = *b;
	sceGuDrawArray(GU_LINES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 2, NULL, psp_gl_next);
	psp_gl_next += 2;
	batch_start = psp_gl_next;
}

/* ------------------------------- the GL calls that the engine makes itself */
static int prim, prim_count;
static float cur_u, cur_v;
static PspVertex line[2];

void glBegin(GLenum mode) { prim = mode; prim_count = 0; psp_gl_polygon_begin(); }
void glTexCoord2f(GLfloat u, GLfloat v) { cur_u = u; cur_v = v; }
void glTexCoord4f(GLfloat s, GLfloat t, GLfloat r, GLfloat q) { (void)r; cur_u = s / q; cur_v = t / q; }
void glColor4ub(GLubyte r, GLubyte g, GLubyte b, GLubyte a) { color = r | g << 8 | b << 16 | (uint32_t)a << 24; }
void glVertex3f(GLfloat x, GLfloat y, GLfloat z)
{
	float w = psp_gl_w_from_z(-z);        /* ZCOORD() turned the sign around */
	if (prim == GL_LINES || prim == GL_LINE_STRIP || prim == GL_POINTS) {
		PspVertex v = { cur_u, cur_v, color, x * w, y * w, -w };
		if (prim_count++ > 0 && prim != GL_POINTS) { line[1] = v; psp_gl_line(&line[0], &line[1]); }
		line[0] = v;
		if (prim == GL_LINES && prim_count == 2) prim_count = 0;
		return;
	}
	psp_gl_vertex(cur_u, cur_v, color, x, y, w);
	if (++prim_count == 4 && prim == GL_QUADS) { psp_gl_polygon_end(4); prim_count = 0; }
	else if (prim_count == 3 && prim == GL_TRIANGLES) { psp_gl_polygon_end(3); prim_count = 0; }
}
void glEnd(void) { if (prim_count > 2 && (prim == GL_POLYGON || prim == GL_TRIANGLE_FAN)) psp_gl_polygon_end(prim_count); prim_count = 0; }
uint32_t psp_gl_color(void) { return color; }

void glEnable(GLenum cap)
{
	switch (cap) {
		case GL_TEXTURE_2D: if (!texturing) { flush(); texturing = 1; } break;
		case GL_DEPTH_TEST: if (!st.depth_test) { flush(); st.depth_test = 1; apply_depth(); } break;
		case GL_FOG:        if (!st.fog) { flush(); st.fog = 1; apply_fog(); } break;
		default: break;
	}
}
void glDisable(GLenum cap)
{
	switch (cap) {
		case GL_TEXTURE_2D: if (texturing) { flush(); texturing = 0; } break;
		case GL_DEPTH_TEST: if (st.depth_test) { flush(); st.depth_test = 0; apply_depth(); } break;
		case GL_FOG:        if (st.fog) { flush(); st.fog = 0; apply_fog(); } break;
		default: break;
	}
}
void glDepthFunc(GLenum f) { if (f != (GLenum)st.depth_func) { flush(); st.depth_func = f; apply_depth(); } }
void glDepthMask(GLboolean m) { if (m != st.depth_mask) { flush(); st.depth_mask = m; apply_depth(); } }
void glBlendFunc(GLenum s, GLenum d)
{
	if ((int)s == st.blend_src && (int)d == st.blend_dst) return;
	flush();
	st.blend_src = s;
	st.blend_dst = d;
	apply_blend();
}
static void blend_color(GLclampf r, GLclampf g, GLclampf b, GLclampf a)
{
	uint32_t c = (uint32_t)(a * 255.0f + 0.5f) * 0x010101;
	(void)r; (void)g; (void)b;
	if (c == st.constant) return;
	flush();
	st.constant = c;
	apply_blend();
}
void *xb_gl_get_proc_address(const char *name) { return strcmp(name, "glBlendColor") == 0 ? (void *)blend_color : NULL; }

static uint32_t pack(float r, float g, float b, float a)
{
	return (uint32_t)(r * 255.0f) | (uint32_t)(g * 255.0f) << 8 | (uint32_t)(b * 255.0f) << 16 | (uint32_t)(a * 255.0f) << 24;
}
void glClearColor(GLclampf r, GLclampf g, GLclampf b, GLclampf a) { clear_color = pack(r, g, b, a); }
void glClear(GLbitfield mask)
{
	flush();
	sceGuClearColor(clear_color);
	sceGuClearDepth(65535);
	sceGuClear(((mask & GL_COLOR_BUFFER_BIT) ? GU_COLOR_BUFFER_BIT : 0) | ((mask & GL_DEPTH_BUFFER_BIT) ? GU_DEPTH_BUFFER_BIT : 0));
}
void glFogf(GLenum p, GLfloat v)
{
	float *f = p == GL_FOG_START ? &fog_start : p == GL_FOG_END ? &fog_end : NULL;
	if (!f || *f == v) return;
	flush();
	*f = v;
	apply_fog();
}
void glFogfv(GLenum p, const GLfloat *v)
{
	uint32_t c = pack(v[0], v[1], v[2], 0);
	if (p != GL_FOG_COLOR || c == fog_color) return;
	flush();
	fog_color = c;
	apply_fog();
}
void glFogi(GLenum p, GLint v) { (void)p; (void)v; }

void glGenTextures(GLsizei n, GLuint *out)
{
	static int last;
	int i;
	while (n-- > 0) {
		*out = 0;
		for (i = 0; i < MAX_TEXTURES - 1; i++) {
			last = last % (MAX_TEXTURES - 1) + 1;
			if (textures[last].used) continue;
			memset(&textures[last], 0, sizeof(textures[last]));
			textures[last].used = 1;
			*out = last;
			break;
		}
		out++;
	}
}
static void drop_data(Texture *t)
{
	if (!t->data) return;
	if (dying_count == MAX_TEXTURES) psp_gl_wait();
	dying[dying_count].p = t->data;
	dying[dying_count++].frame = frame_number;
	psp_gl_stats.texture_bytes -= t->bytes;
	t->data = NULL;
}
void glDeleteTextures(GLsizei n, const GLuint *names)
{
	for (; n-- > 0; names++) {
		if (*names == 0 || *names >= MAX_TEXTURES) continue;
		if ((int)*names == bound) { flush(); bound = 0; }
		if ((int)*names == applied) { flush(); applied = -1; }
		drop_data(&textures[*names]);
		textures[*names].used = 0;
	}
}
GLboolean glIsTexture(GLuint t) { return t && t < MAX_TEXTURES && textures[t].used; }
void glBindTexture(GLenum target, GLuint name)
{
	(void)target;
	if ((int)name == bound || name >= MAX_TEXTURES) return;
	flush();
	bound = name;
}
void glTexParameteri(GLenum target, GLenum p, GLint v)
{
	Texture *t = &textures[bound];
	(void)target;
	if (p == GL_TEXTURE_WRAP_S) t->wrap_s = v != GL_REPEAT;
	if (p == GL_TEXTURE_WRAP_T) t->wrap_t = v != GL_REPEAT;
	if (applied == bound) { flush(); applied = -1; }
}

/* ------------------------------------------------------- texture conversion */
static void *get_memory(uint32_t bytes)
{
	void *p = memalign(16, bytes);
	if (!p) { psp_gl_wait(); p = memalign(16, bytes); }
	return p;
}

/* DXT1 on the PSP has the pixel indices before the two colors. Those keep the
   usual order, although red comes first in every other format. */
static uint16_t swap565(uint16_t c) { return (uint16_t)(c << 11 | (c & 0x07E0) | c >> 11); }

static void dxt1_block_to_565(const uint16_t *b, uint16_t out[16])
{
	uint32_t bits = b[2] | (uint32_t)b[3] << 16;
	int c[4][3], i, k;
	uint16_t p[4];
	for (i = 0; i < 2; i++) { c[i][0] = b[i] >> 11; c[i][1] = b[i] >> 5 & 63; c[i][2] = b[i] & 31; }
	for (k = 0; k < 3; k++) {
		if (b[0] > b[1]) { c[2][k] = (2 * c[0][k] + c[1][k]) / 3; c[3][k] = (c[0][k] + 2 * c[1][k]) / 3; }
		else { c[2][k] = (c[0][k] + c[1][k]) / 2; c[3][k] = 0; }
	}
	for (i = 0; i < 4; i++) p[i] = c[i][0] | c[i][1] << 5 | c[i][2] << 11;
	for (i = 0; i < 16; i++, bits >>= 2) out[i] = p[bits & 3];
}

static void swizzle(uint8_t *out, const uint8_t *in, uint32_t width, uint32_t height)
{
	uint32_t bx, by, row;
	for (by = 0; by < height; by += 8)
		for (bx = 0; bx < width; bx += 16)
			for (row = 0; row < 8; row++, out += 16)
				memcpy(out, in + (by + row) * width + bx, 16);
}

static void convert_row(unsigned format, const uint8_t *src, uint8_t *dst, unsigned w)
{
	const uint16_t *s = (const uint16_t *)src;
	const uint32_t *l = (const uint32_t *)src;
	uint16_t *d = (uint16_t *)dst;
	uint32_t *e = (uint32_t *)dst;
	unsigned i;
	switch (format) {
		case GL_LUMINANCE8: case GL_ALPHA8: memcpy(dst, src, w); break;
		case GL_RGBA4:   for (i = 0; i < w; i++) d[i] = (s[i] & 0xF0F0) | (s[i] & 0x0F00) >> 8 | (s[i] & 0x000F) << 8; break;
		case GL_RGB5:    for (i = 0; i < w; i++) d[i] = 0x8000 | (s[i] & 0x03E0) | (s[i] >> 10 & 31) | (s[i] & 31) << 10; break;
		case GL_RGB5_A1: for (i = 0; i < w; i++) d[i] = (s[i] & 0x83E0) | (s[i] >> 10 & 31) | (s[i] & 31) << 10; break;
		case PBGL_D3D_R5G6B5: for (i = 0; i < w; i++) d[i] = swap565(s[i]); break;
		case GL_RGBA8:   memcpy(dst, src, w * 4); break;
		case PBGL_D3D_X8R8G8B8: for (i = 0; i < w; i++) e[i] = 0xFF000000 | (l[i] & 0xFF00) | (l[i] >> 16 & 0xFF) | (l[i] & 0xFF) << 16; break;
		case PBGL_D3D_A8R8G8B8: for (i = 0; i < w; i++) e[i] = (l[i] & 0xFF00FF00) | (l[i] >> 16 & 0xFF) | (l[i] & 0xFF) << 16; break;
	}
}

/* Same contract as the Xbox version: 0 is success, -2 is out of memory. The
   levels follow each other in chain, down to 1x1. */
int pbgl_tex_upload(unsigned int format, unsigned int width, unsigned int height, int has_mips, const void *chain)
{
	Texture *t = &textures[bound];
	const uint8_t *src = chain;
	uint8_t *data, *line;
	unsigned w, h, n, levels = 0, bytes, total = 0;
	int dxt = format == PBGL_D3D_DXT1 && width >= 8 && height >= 8;

	if (!bound || width > 512 || height > 512) return -1;
	switch (format) {
		case PBGL_D3D_DXT1:   t->format = dxt ? GU_PSM_DXT1 : GU_PSM_5650; bytes = 2; break;
		case GL_LUMINANCE8: case GL_ALPHA8: t->format = GU_PSM_T8; bytes = 1; break;
		case GL_RGBA4:        t->format = GU_PSM_4444; bytes = 2; break;
		case GL_RGB5: case GL_RGB5_A1: t->format = GU_PSM_5551; bytes = 2; break;
		case PBGL_D3D_R5G6B5: t->format = GU_PSM_5650; bytes = 2; break;
		case GL_RGBA8: case PBGL_D3D_X8R8G8B8: case PBGL_D3D_A8R8G8B8: t->format = GU_PSM_8888; bytes = 4; break;
		default: return -1;
	}
	t->has_alpha = format == GL_ALPHA8 || format == GL_RGBA4 || format == GL_RGB5_A1 || format == GL_RGBA8 || format == PBGL_D3D_A8R8G8B8;
	t->is_alpha = format == GL_ALPHA8;
	t->swizzled = !dxt;

	/* levels smaller than 8 pixels are left out */
	for (w = width, h = height; levels < 8; w = w > 1 ? w / 2 : 1, h = h > 1 ? h / 2 : 1) {
		unsigned stride = w;
		if (levels && (w < 8 || h < 8)) break;
		if (stride * bytes < 16) stride = 16 / bytes;
		t->level[levels].w = w;
		t->level[levels].h = h;
		t->level[levels].stride = stride;
		t->level[levels].offset = total;
		total += dxt ? (stride / 4) * (h / 4) * 8 : stride * bytes * ((h + 7) & ~7u);
		total = (total + 15) & ~15u;
		levels++;
		if (!has_mips) break;
	}

	if (applied == bound) { flush(); applied = -1; }
	drop_data(t);
	data = get_memory(total);
	if (!data) return -2;
	line = dxt ? NULL : malloc(t->level[0].stride * bytes * ((height + 7) & ~7u) + 16);
	if (!dxt && !line) { free(data); return -2; }

	for (n = 0, w = width, h = height; n < levels; n++, w /= 2, h /= 2) {
		uint8_t *dst = data + t->level[n].offset;
		unsigned stride = t->level[n].stride, y, x;
		if (dxt) {
			const uint16_t *s = (const uint16_t *)src;
			uint16_t *d = (uint16_t *)dst;
			unsigned blocks = (w / 4) * (h / 4);
			for (y = 0; y < blocks; y++, s += 4, d += 4) {
				d[0] = s[2]; d[1] = s[3];
				d[2] = s[0]; d[3] = s[1];
			}
			src = (const uint8_t *)s;
		} else {
			unsigned rows = (h + 7) & ~7u;
			memset(line, 0, stride * bytes * rows);
			if (format == PBGL_D3D_DXT1) {
				uint16_t px[16], *d = (uint16_t *)line;
				for (y = 0; y < h; y += 4)
					for (x = 0; x < w; x += 4, src += 8) {
						unsigned i;
						dxt1_block_to_565((const uint16_t *)src, px);
						for (i = 0; i < 16; i++) if (x + i % 4 < w && y + i / 4 < h) d[(y + i / 4) * stride + x + i % 4] = px[i];
					}
			} else {
				for (y = 0; y < h; y++, src += w * bytes) convert_row(format, src, line + y * stride * bytes, w);
			}
			swizzle(dst, line, stride * bytes, rows);
		}
	}
	free(line);
	t->data = data;
	t->bytes = total;
	t->width = width;
	t->height = height;
	t->levels = levels;
	psp_gl_stats.texture_bytes += total;
	uploads = 1;
	return 0;
}

/* ------------------------------------------------------------ not needed */
const GLubyte *glGetString(GLenum n) { return (const GLubyte *)(n == GL_EXTENSIONS ? "" : n == GL_VERSION ? "1.1" : "PSP"); }
void glGetIntegerv(GLenum p, GLint *v) { *v = p == GL_MAX_TEXTURE_SIZE ? 512 : p == GL_DOUBLEBUFFER ? 1 : p == GL_MAX_TEXTURE_UNITS_ARB ? 1 : 0; }
GLenum glGetError(void) { return GL_NO_ERROR; }
void glHint(GLenum a, GLenum b) { (void)a; (void)b; }
void glEnableClientState(GLenum a) { (void)a; }
void glPixelStorei(GLenum a, GLint b) { (void)a; (void)b; }
void glViewport(GLint x, GLint y, GLsizei w, GLsizei h) { (void)x; (void)y; (void)w; (void)h; }
void glDepthRange(GLclampd a, GLclampd b) { (void)a; (void)b; }
void glMatrixMode(GLenum m) { (void)m; }
void glLoadIdentity(void) {}
void glOrtho(GLdouble a, GLdouble b, GLdouble c, GLdouble d, GLdouble e, GLdouble f) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; }
void glPolygonMode(GLenum a, GLenum b) { (void)a; (void)b; }
void glPolygonOffset(GLfloat a, GLfloat b) { (void)a; (void)b; }
void glTexEnvi(GLenum a, GLenum b, GLint c) { (void)a; (void)b; (void)c; }
void glTexEnvf(GLenum a, GLenum b, GLfloat c) { (void)a; (void)b; (void)c; }
void glTexImage2D(GLenum t, GLint l, GLint i, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum ty, const GLvoid *p) { (void)t; (void)l; (void)i; (void)w; (void)h; (void)b; (void)f; (void)ty; (void)p; }
void glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum t, GLvoid *p)
{
	(void)x; (void)y;
	memset(p, 0, f == GL_DEPTH_COMPONENT ? sizeof(float) * w * h : 3 * w * h);
	(void)t;
}
int xb_gl_set_swap_interval(int i) { (void)i; return 0; }
