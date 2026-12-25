/* The OpenGL that Oni uses, on sceGxm. The interface is that of the PSP version
   (psp/src/psp_gl.h): the engine writes its polygons straight into a vertex buffer.
   One pair of shaders draws everything; see shaders/README.md. */
#include "psp_gl.h"
#include "vita_main.h"
#include <psp2/gxm.h>
#include <psp2/display.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/processmgr.h>
#include <malloc.h>
#include <string.h>
#include <stdlib.h>
#include "xbox_gl.h"
#include "../shaders/texture2d_rgba_v.h"
#include "../shaders/texture2d_rgba_f.h"

#define SCREEN_W 960
#define SCREEN_H 544
#define STRIDE   960
#define BUFFERS  3
#define FRAMES   3                        /* that the GPU can be behind */
#define MAX_VERTICES 65535
#define MAX_INDICES  (3 * 65536)
#define TEXTURE_POOL (80 * 1024 * 1024)
#define ALIGN(v, a)  (((v) + (a) - 1) & ~((a) - 1))
#define CHECK(what, call) do { int r_; STEP(what, 0); r_ = (call); if (r_ < 0) { xb_log("[gxm] %s: %08x", what, (unsigned)r_); return -1; } } while (0)

typedef struct { PspVertex *vertices; uint16_t *indices; SceGxmNotification done; } Frame;
static Frame frames[FRAMES];
static int current, started, in_scene;
static uint32_t frame_number;

static SceGxmContext *ctx;
static SceGxmRenderTarget *target;
static SceGxmShaderPatcher *patcher;
static SceGxmShaderPatcherId vertex_id, fragment_id;
static SceGxmVertexProgram *vertex_program;
static struct { void *pixels; SceGxmColorSurface surface; SceGxmSyncObject *sync; } screens[BUFFERS];
static int back, front;
static SceGxmDepthStencilSurface depth;
static const SceGxmProgramParameter *u_wvp, *u_texmat, *u_modelview, *u_clip, *u_clip_eq;
static const SceGxmProgramParameter *u_alpha_cut, *u_alpha_op, *u_tex_env, *u_fog_mode, *u_fog_color, *u_env_color, *u_fog_near, *u_fog_far, *u_fog_density;
static SceGxmMultisampleMode msaa = SCE_GXM_MULTISAMPLE_NONE;

PspVertex *psp_gl_next;
static PspVertex *batch_start;
static uint16_t *index_next, *index_start;
float psp_gl_depth_a = 1.004f, psp_gl_depth_b = -4.008f;
static float z_near = 2.0f, z_far = 1000.0f;
static int logical_w = 640, logical_h = 480;
PspGlStats psp_gl_stats;

typedef struct {
	uint8_t *data;
	uint32_t bytes;
	uint8_t  used, wrap_s, wrap_t, levels;
	uint16_t width, height;
	uint32_t format, opaque_format;       /* the second one gives an alpha of 1 */
} Texture;
#define MAX_TEXTURES 4096
static Texture textures[MAX_TEXTURES];
static int bound, texturing;
static struct { uint32_t *pixel; SceGxmTexture tex; } white;
static struct { void *p; uint32_t frame; } dying[MAX_TEXTURES];
static int dying_count;

static struct { int blend_src, blend_dst, depth_test, depth_func, depth_mask, fog; uint8_t constant; } st;
static uint32_t color = 0xFFFFFFFF;
static float clear_color[4];
static float fog_start = 0.975f, fog_end = 1.0f, fog_color[4];
/* what the GPU has to be told again before the next draw */
enum { D_BLEND = 1, D_DEPTH = 2, D_FOG = 4, D_TEXTURE = 8, D_MATRIX = 16, D_ALL = 31 };
static int dirty = D_ALL;

/* ------------------------------------------------------------------ memory */
static void *gpu_alloc(const char *name, SceKernelMemBlockType type, uint32_t size, int attributes)
{
	uint32_t unit = type == SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW ? 256 * 1024 : 4096;
	void *p = NULL;
	SceUID id;
	size = ALIGN(size, unit);
	id = sceKernelAllocMemBlock(name, type, size, NULL);
	if (id < 0) { xb_log("[gxm] no memory for %s: %08x", name, (unsigned)id); return NULL; }
	sceKernelGetMemBlockBase(id, &p);
	if (sceGxmMapMemory(p, size, attributes) < 0) { xb_log("[gxm] cannot map %s", name); return NULL; }
	return p;
}
#define RAM   SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE
#define VRAM  SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW

/* Video memory for textures. The bookkeeping is kept outside, since the CPU reads
   video memory very slowly. Blocks are in the order of their addresses. */
typedef struct Block { struct Block *next, *prev; uint32_t offset, size; int used; } Block;
static uint8_t *pool;
static Block *pool_blocks;

static void *pool_alloc(uint32_t size)
{
	Block *b, *best = NULL;
	size = ALIGN(size, 256);
	for (b = pool_blocks; b; b = b->next)
		if (!b->used && b->size >= size && (!best || b->size < best->size)) best = b;
	if (!best) return NULL;
	if (best->size > size) {
		b = malloc(sizeof(*b));
		if (!b) return NULL;
		b->offset = best->offset + size;
		b->size = best->size - size;
		b->used = 0;
		b->prev = best;
		b->next = best->next;
		if (b->next) b->next->prev = b;
		best->next = b;
		best->size = size;
	}
	best->used = 1;
	return pool + best->offset;
}
static void pool_free(void *p)
{
	uint32_t offset = (uint8_t *)p - pool;
	Block *b = pool_blocks, *n;
	while (b && b->offset != offset) b = b->next;
	if (!b) return;
	b->used = 0;
	if ((n = b->next) && !n->used) { b->size += n->size; b->next = n->next; if (n->next) n->next->prev = b; free(n); }
	if ((n = b->prev) && !n->used) { n->size += b->size; n->next = b->next; if (b->next) b->next->prev = n; free(b); }
}

static void *patcher_alloc(void *u, unsigned int n) { (void)u; return malloc(n); }
static void patcher_free(void *u, void *p) { (void)u; free(p); }

/* ------------------------------------------------------------------- state */
static int blend_factor(int f)
{
	switch (f) {
		case GL_ZERO:                return SCE_GXM_BLEND_FACTOR_ZERO;
		case GL_SRC_COLOR:           return SCE_GXM_BLEND_FACTOR_SRC_COLOR;
		case GL_ONE_MINUS_SRC_COLOR: return SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
		case GL_DST_COLOR:           return SCE_GXM_BLEND_FACTOR_DST_COLOR;
		case GL_ONE_MINUS_DST_COLOR: return SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
		/* there is no constant: flush() puts it into the vertices instead */
		case GL_CONSTANT_ALPHA:
		case GL_SRC_ALPHA:           return SCE_GXM_BLEND_FACTOR_SRC_ALPHA;
		case GL_ONE_MINUS_CONSTANT_ALPHA:
		case GL_ONE_MINUS_SRC_ALPHA: return SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
		case GL_DST_ALPHA:           return SCE_GXM_BLEND_FACTOR_DST_ALPHA;
		case GL_ONE_MINUS_DST_ALPHA: return SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
	}
	return SCE_GXM_BLEND_FACTOR_ONE;
}
static int constant_blend(void) { return st.blend_src == GL_CONSTANT_ALPHA || st.blend_dst == GL_ONE_MINUS_CONSTANT_ALPHA; }

/* Blending is part of the program on this GPU: one program for each kind. */
static SceGxmFragmentProgram *program_for(int src, int dst)
{
	static SceGxmFragmentProgram *made[16][16];
	SceGxmBlendInfo b;
	int s = blend_factor(src), d = blend_factor(dst), r;
	if (made[s][d]) return made[s][d];
	memset(&b, 0, sizeof(b));
	b.colorMask = SCE_GXM_COLOR_MASK_ALL;
	b.colorFunc = b.alphaFunc = SCE_GXM_BLEND_FUNC_ADD;
	b.colorSrc = b.alphaSrc = s;
	b.colorDst = b.alphaDst = d;
	r = sceGxmShaderPatcherCreateFragmentProgram(patcher, fragment_id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, msaa,
		s == SCE_GXM_BLEND_FACTOR_ONE && d == SCE_GXM_BLEND_FACTOR_ZERO ? NULL : &b, (const SceGxmProgram *)texture2d_rgba_v, &made[s][d]);
	if (r < 0) { xb_log("[gxm] blending %d, %d: %08x", s, d, (unsigned)r); made[s][d] = NULL; }
	return made[s][d];
}

static void send_fragment_uniforms(int fog)
{
	float zero[4] = { 0, 0, 0, 0 }, off_alpha = 7.0f, modulate = 0.0f, mode = fog ? 0.0f : 3.0f;
	void *b;
	if (sceGxmReserveFragmentDefaultUniformBuffer(ctx, &b) < 0) return;
	sceGxmSetUniformDataF(b, u_alpha_cut, 0, 1, zero);
	sceGxmSetUniformDataF(b, u_alpha_op, 0, 1, &off_alpha);
	sceGxmSetUniformDataF(b, u_tex_env, 0, 1, &modulate);
	sceGxmSetUniformDataF(b, u_env_color, 0, 4, zero);
	sceGxmSetUniformDataF(b, u_fog_mode, 0, 1, &mode);
	sceGxmSetUniformDataF(b, u_fog_color, 0, 4, fog_color);
	sceGxmSetUniformDataF(b, u_fog_near, 0, 1, &fog_start);
	sceGxmSetUniformDataF(b, u_fog_far, 0, 1, &fog_end);
	sceGxmSetUniformDataF(b, u_fog_density, 0, 1, zero);
}

static void send_vertex_uniforms(void)
{
	static const float one[16] = { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1 }, off[4];
	/* from (x w, y w, -w) to clip space, as rows: x becomes 2 x w / W - w, y becomes
	   w - 2 y w / H, z goes from -w to w */
	float m[16] = {
		2.0f / logical_w, 0, 1.0f, 0,
		0, -2.0f / logical_h, -1.0f, 0,
		0, 0, -(2.0f * psp_gl_depth_a - 1.0f), 2.0f * psp_gl_depth_b,
		0, 0, -1.0f, 0
	};
	void *b;
	if (sceGxmReserveVertexDefaultUniformBuffer(ctx, &b) < 0) return;
	sceGxmSetUniformDataF(b, u_wvp, 0, 16, m);
	sceGxmSetUniformDataF(b, u_texmat, 0, 16, one);
	if (u_modelview) sceGxmSetUniformDataF(b, u_modelview, 0, 16, one);
	if (u_clip) sceGxmSetUniformDataF(b, u_clip, 0, 1, off);
	if (u_clip_eq) sceGxmSetUniformDataF(b, u_clip_eq, 0, 4, off);
}

static void send_depth(int test, int always, int write)
{
	SceGxmDepthFunc f = !test || always ? SCE_GXM_DEPTH_FUNC_ALWAYS : SCE_GXM_DEPTH_FUNC_LESS_EQUAL;
	sceGxmSetFrontDepthFunc(ctx, f);
	/* without the test, nothing is written in GL either */
	sceGxmSetFrontDepthWriteEnable(ctx, test && write ? SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED);
}

static void send_texture(void)
{
	const Texture *t = &textures[bound];
	SceGxmTexture g;
	if (!texturing || !bound || !t->data) { sceGxmSetFragmentTexture(ctx, 0, &white.tex); return; }
	sceGxmTextureInitSwizzled(&g, t->data, constant_blend() ? t->opaque_format : t->format, t->width, t->height, t->levels);
	sceGxmTextureSetMinFilter(&g, SCE_GXM_TEXTURE_FILTER_LINEAR);
	sceGxmTextureSetMagFilter(&g, SCE_GXM_TEXTURE_FILTER_LINEAR);
	sceGxmTextureSetMipFilter(&g, t->levels > 1 ? SCE_GXM_TEXTURE_MIP_FILTER_ENABLED : SCE_GXM_TEXTURE_MIP_FILTER_DISABLED);
	sceGxmTextureSetUAddrMode(&g, t->wrap_s ? SCE_GXM_TEXTURE_ADDR_CLAMP : SCE_GXM_TEXTURE_ADDR_REPEAT);
	sceGxmTextureSetVAddrMode(&g, t->wrap_t ? SCE_GXM_TEXTURE_ADDR_CLAMP : SCE_GXM_TEXTURE_ADDR_REPEAT);
	sceGxmSetFragmentTexture(ctx, 0, &g);
}

static void send_state(void)
{
	if (dirty & D_BLEND) {
		SceGxmFragmentProgram *p = program_for(st.blend_src, st.blend_dst);
		if (p) sceGxmSetFragmentProgram(ctx, p);
		dirty |= D_FOG | D_TEXTURE;
	}
	if (dirty & D_DEPTH) send_depth(st.depth_test, st.depth_func == GL_ALWAYS, st.depth_mask);
	if (dirty & D_MATRIX) send_vertex_uniforms();
	if (dirty & D_FOG) send_fragment_uniforms(st.fog && fog_end > fog_start);
	if (dirty & D_TEXTURE) send_texture();
	dirty = 0;
}

/* ---------------------------------------------------------------- drawing */
static void draw(SceGxmPrimitiveType type, int n)
{
#ifdef VITA_TRACE
	static uint32_t seen[512]; static int count; int k;
	uint32_t key = bound | (st.blend_src & 15) << 12 | (st.blend_dst & 15) << 16 | texturing << 20 | st.depth_test << 21 | st.depth_mask << 22 | st.fog << 23;
	for (k = 0; k < count && seen[k] != key; k++) ;
	if (k == count && count < 512) { seen[count++] = key; xb_log("[draw] tex %d on %d blend %x %x depth %d %x %d fog %d first color %08x z %f", bound, texturing, st.blend_src, st.blend_dst, st.depth_test, st.depth_func, st.depth_mask, st.fog, batch_start->color, batch_start->z); }
#endif
	send_state();
	if (constant_blend()) {
		PspVertex *v;
		for (v = batch_start; v < psp_gl_next; v++) v->color = (v->color & 0xFFFFFF) | (uint32_t)st.constant << 24;
	}
	sceGxmSetVertexStream(ctx, 0, batch_start);
	sceGxmDraw(ctx, type, SCE_GXM_INDEX_FORMAT_U16, index_start, n);
	psp_gl_stats.draws++;
	psp_gl_stats.triangles += n / 3;
}
static void flush(void)
{
	int n = index_next - index_start;
	if (n && in_scene) draw(SCE_GXM_PRIMITIVE_TRIANGLES, n);
	batch_start = psp_gl_next;
	index_start = index_next;
}
static void change(int what) { flush(); dirty |= what; }

static void begin_scene(void)
{
	Frame *f = &frames[current];
	int r = sceGxmBeginScene(ctx, 0, target, NULL, NULL, screens[back].sync, &screens[back].surface, &depth);
	if (r < 0) { xb_log("[gxm] scene: %08x", (unsigned)r); return; }
	in_scene = 1;
	psp_gl_next = batch_start = f->vertices;
	index_next = index_start = f->indices;
	sceGxmSetVertexProgram(ctx, vertex_program);
	sceGxmSetCullMode(ctx, SCE_GXM_CULL_NONE);
	sceGxmSetTwoSidedEnable(ctx, SCE_GXM_TWO_SIDED_DISABLED);
	sceGxmSetFrontPolygonMode(ctx, SCE_GXM_POLYGON_MODE_TRIANGLE_FILL);
	sceGxmSetFrontStencilFunc(ctx, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, 0, 0);
	sceGxmSetViewport(ctx, SCREEN_W / 2.0f, SCREEN_W / 2.0f, SCREEN_H / 2.0f, -SCREEN_H / 2.0f, 0.5f, 0.5f);
	dirty = D_ALL;
}

static void free_dying(uint32_t age)
{
	int i, n = 0;
	for (i = 0; i < dying_count; i++) {
		if (frame_number - dying[i].frame >= age) pool_free(dying[i].p);
		else dying[n++] = dying[i];
	}
	dying_count = n;
}

/* The buffers are full: draw what there is and go on in the same picture. That
   needs the depths again, which are normally thrown away. */
static void split_frame(void)
{
	flush();
	if (!in_scene) return;
	sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
	sceGxmEndScene(ctx, NULL, NULL);
	in_scene = 0;
	STEP("split: waiting for the graphics chip", frame_number);
	sceGxmFinish(ctx);
	STEP("game", frame_number);
	free_dying(0);
	sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
	begin_scene();
	sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
}
void psp_gl_wait(void) { if (started) split_frame(); }

static void show_callback(const void *data)
{
	SceDisplayFrameBuf fb;
	memset(&fb, 0, sizeof(fb));
	fb.size = sizeof(fb);
	fb.base = *(void *const *)data;
	fb.pitch = STRIDE;
	fb.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
	fb.width = SCREEN_W;
	fb.height = SCREEN_H;
	{
		static int shown;
		int e = sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
		if (shown < 3 || (e < 0 && shown < 6)) { shown++; xb_log("[gxm] picture on the screen (%08x)", (unsigned)e); }
	}
	sceDisplayWaitSetFrameBuf();
}

void psp_gl_swap(void)
{
	Frame *f = &frames[current];
	uint32_t t;
	STEP("swap: last polygons", frame_number);
	flush();
	STEP("swap: end of the scene", frame_number);
	if (in_scene) {
		f->done.value = ++frame_number;
		sceGxmEndScene(ctx, NULL, &f->done);
		in_scene = 0;
	} else frame_number++;
	STEP("swap: display queue", frame_number);
	sceGxmPadHeartbeat(&screens[back].surface, screens[back].sync);
	sceGxmDisplayQueueAddEntry(screens[front].sync, screens[back].sync, &screens[back].pixels);
	front = back;
	back = (back + 1) % BUFFERS;
	current = (current + 1) % FRAMES;
	/* the vertices that will be overwritten now must have been drawn */
	t = sceKernelGetProcessTimeLow();
	STEP("swap: waiting for the graphics chip", frame_number);
	if (frames[current].done.value) sceGxmNotificationWait(&frames[current].done);
	psp_gl_stats.waited_us += sceKernelGetProcessTimeLow() - t;
	psp_gl_stats.frames++;
	free_dying(FRAMES);
	STEP("swap: new scene", frame_number);
	begin_scene();
	STEP("game", frame_number);
}

void psp_gl_set_planes(float n, float f)
{
	if (n == z_near && f == z_far && frame_number > 1) return;
	z_near = n;
	z_far = f;
	psp_gl_depth_a = (f + n) / (f - n);
	psp_gl_depth_b = -2.0f * f * n / (f - n);
	change(D_MATRIX);
}

/* ---------------------------------------------------------------- polygons */
void psp_gl_polygon_begin(void)
{
	Frame *f = &frames[current];
	if (psp_gl_next - f->vertices > MAX_VERTICES - 16 || index_next - f->indices > MAX_INDICES - 48) split_frame();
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
	if (!in_scene) return;
	psp_gl_next[0] = *a;
	psp_gl_next[1] = *b;
	psp_gl_next += 2;
	index_next[0] = 0;
	index_next[1] = 1;
	index_next += 2;
	sceGxmSetFrontPolygonMode(ctx, SCE_GXM_POLYGON_MODE_LINE);
	draw(SCE_GXM_PRIMITIVE_LINES, 2);
	sceGxmSetFrontPolygonMode(ctx, SCE_GXM_POLYGON_MODE_TRIANGLE_FILL);
	batch_start = psp_gl_next;
	index_start = index_next;
}

/* ------------------------------- the GL calls that the engine makes itself */
static int prim, prim_count;
static float cur_u, cur_v;
static PspVertex line[2];

static uint32_t pack(const float *c)
{
	return (uint32_t)(c[0] * 255.0f) | (uint32_t)(c[1] * 255.0f) << 8 | (uint32_t)(c[2] * 255.0f) << 16 | (uint32_t)(c[3] * 255.0f) << 24;
}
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

static void set_cap(GLenum cap, int on)
{
	int *v = cap == GL_TEXTURE_2D ? &texturing : cap == GL_DEPTH_TEST ? &st.depth_test : cap == GL_FOG ? &st.fog : NULL;
	if (!v || *v == on) return;
	flush();
	*v = on;
	dirty |= cap == GL_TEXTURE_2D ? D_TEXTURE : cap == GL_DEPTH_TEST ? D_DEPTH : D_FOG;
}
void glEnable(GLenum cap) { set_cap(cap, 1); }
void glDisable(GLenum cap) { set_cap(cap, 0); }
void glDepthFunc(GLenum f) { if ((int)f != st.depth_func) { change(D_DEPTH); st.depth_func = f; } }
void glDepthMask(GLboolean m) { if (m != st.depth_mask) { change(D_DEPTH); st.depth_mask = m; } }
void glBlendFunc(GLenum s, GLenum d)
{
	if ((int)s == st.blend_src && (int)d == st.blend_dst) return;
	change(D_BLEND);
	st.blend_src = s;
	st.blend_dst = d;
}
static void blend_color(GLclampf r, GLclampf g, GLclampf b, GLclampf a)
{
	uint8_t c = (uint8_t)(a * 255.0f + 0.5f);
	(void)r; (void)g; (void)b;
	if (c == st.constant) return;
	flush();
	st.constant = c;
}
void *xb_gl_get_proc_address(const char *name) { return strcmp(name, "glBlendColor") == 0 ? (void *)blend_color : NULL; }

void glClearColor(GLclampf r, GLclampf g, GLclampf b, GLclampf a) { clear_color[0] = r; clear_color[1] = g; clear_color[2] = b; clear_color[3] = a; }
/* a rectangle over the whole screen, at the greatest depth */
void glClear(GLbitfield mask)
{
	int i, with_color = (mask & GL_COLOR_BUFFER_BIT) != 0;
	float w = 0.5f * (z_near + z_far);
	uint32_t c = with_color ? pack(clear_color) : 0;
	psp_gl_polygon_begin();
	flush();
	if (!in_scene) return;
	for (i = 0; i < 4; i++)
		psp_gl_vertex(0, 0, c, i == 1 || i == 2 ? logical_w : 0, i >= 2 ? logical_h : 0, w);
	psp_gl_polygon_end(4);
	sceGxmSetFragmentProgram(ctx, program_for(with_color ? GL_ONE : GL_ZERO, with_color ? GL_ZERO : GL_ONE));
	send_vertex_uniforms();
	send_fragment_uniforms(0);
	sceGxmSetFragmentTexture(ctx, 0, &white.tex);
	send_depth(1, 1, (mask & GL_DEPTH_BUFFER_BIT) != 0);
	sceGxmSetViewport(ctx, SCREEN_W / 2.0f, SCREEN_W / 2.0f, SCREEN_H / 2.0f, -SCREEN_H / 2.0f, 1.0f, 0.0f);
	sceGxmSetVertexStream(ctx, 0, batch_start);
	sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, index_start, 6);
	sceGxmSetViewport(ctx, SCREEN_W / 2.0f, SCREEN_W / 2.0f, SCREEN_H / 2.0f, -SCREEN_H / 2.0f, 0.5f, 0.5f);
	batch_start = psp_gl_next;
	index_start = index_next;
	dirty = D_ALL;
}
void glFogf(GLenum p, GLfloat v)
{
	float *f = p == GL_FOG_START ? &fog_start : p == GL_FOG_END ? &fog_end : NULL;
	if (!f || *f == v) return;
	change(D_FOG);
	*f = v;
}
void glFogfv(GLenum p, const GLfloat *v)
{
	if (p != GL_FOG_COLOR || memcmp(v, fog_color, 3 * sizeof(float)) == 0) return;
	change(D_FOG);
	memcpy(fog_color, v, 3 * sizeof(float));
}
void glFogi(GLenum p, GLint v) { (void)p; (void)v; }

/* ---------------------------------------------------------------- textures */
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
		if ((int)*names == bound) { change(D_TEXTURE); bound = 0; }
		drop_data(&textures[*names]);
		textures[*names].used = 0;
	}
}
GLboolean glIsTexture(GLuint t) { return t && t < MAX_TEXTURES && textures[t].used; }
void glBindTexture(GLenum target_, GLuint name)
{
	(void)target_;
	if ((int)name == bound || name >= MAX_TEXTURES) return;
	change(D_TEXTURE);
	bound = name;
}
void glTexParameteri(GLenum target_, GLenum p, GLint v)
{
	Texture *t = &textures[bound];
	uint8_t *w = p == GL_TEXTURE_WRAP_S ? &t->wrap_s : p == GL_TEXTURE_WRAP_T ? &t->wrap_t : NULL;
	(void)target_;
	if (!w || *w == (v != GL_REPEAT)) return;
	change(D_TEXTURE);
	*w = v != GL_REPEAT;
}

static uint32_t spread(uint32_t x)
{
	x = (x | x << 8) & 0x00FF00FF;
	x = (x | x << 4) & 0x0F0F0F0F;
	x = (x | x << 2) & 0x33333333;
	return (x | x << 1) & 0x55555555;
}
/* The GPU keeps textures in Z-order: the bits of x and y alternate, y first. What
   the longer side has more of comes on top. w, h are powers of two. */
static void swizzle(uint8_t *dst, const uint8_t *src, unsigned w, unsigned h, unsigned size)
{
	unsigned small = w < h ? w : h, k = __builtin_ctz(small), x, y;
	static uint32_t xs[4096];
	for (x = 0; x < w; x++) xs[x] = spread(x & (small - 1)) << 1 | (x >> k) << 2 * k;
	for (y = 0; y < h; y++) {
		uint32_t ys = spread(y & (small - 1)) | (y >> k) << 2 * k;
		/* one of the two high parts is always 0 */
		switch (size) {
			case 1: for (x = 0; x < w; x++) dst[xs[x] + ys] = *src++; break;
			case 2: for (x = 0; x < w; x++, src += 2) memcpy(dst + 2 * (xs[x] + ys), src, 2); break;
			case 4: for (x = 0; x < w; x++, src += 4) memcpy(dst + 4 * (xs[x] + ys), src, 4); break;
			case 8: for (x = 0; x < w; x++, src += 8) memcpy(dst + 8 * (xs[x] + ys), src, 8); break;
		}
	}
}

/* Same contract as the Xbox version: 0 is success, -2 is out of memory. The
   levels follow each other in chain, down to 1x1. */
int pbgl_tex_upload(unsigned int format, unsigned int width, unsigned int height, int has_mips, const void *chain)
{
	Texture *t = &textures[bound];
	const uint8_t *src = chain;
	uint8_t *data, *dst;
	unsigned w, h, levels = 0, size = 0, total = 0, n;
	int dxt = format == PBGL_D3D_DXT1;
	void *row = NULL;

	if (!bound || width > 4096 || height > 4096 || (width & (width - 1)) || (height & (height - 1))) return -1;
#define F(a, b, s) t->format = SCE_GXM_TEXTURE_FORMAT_##a; t->opaque_format = SCE_GXM_TEXTURE_FORMAT_##b; size = s; break
	switch (format) {
		case PBGL_D3D_DXT1:     F(UBC1_1BGR, UBC1_1BGR, 8);
		case GL_LUMINANCE8:     F(U8_1RRR, U8_1RRR, 1);
		case GL_ALPHA8:         F(U8_R111, U8_R111, 1);
		/* The 16-bit formats with alpha are converted. The Vita has them too, but the
		   Vita3K emulator mixes up their colours, and there is enough memory. */
		case GL_RGB5:           F(U5U6U5_RGB, U5U6U5_RGB, 2);
		case GL_RGBA4:
		case GL_RGB5_A1:        F(U8U8U8U8_ARGB, X8U8U8U8_1RGB, 4);
		case PBGL_D3D_R5G6B5:   F(U5U6U5_RGB, U5U6U5_RGB, 2);
		case GL_RGBA8:          F(U8U8U8U8_ABGR, X8U8U8U8_1BGR, 4);
		case PBGL_D3D_A8R8G8B8: F(U8U8U8U8_ARGB, X8U8U8U8_1RGB, 4);
		case PBGL_D3D_X8R8G8B8: F(X8U8U8U8_1RGB, X8U8U8U8_1RGB, 4);
		default: return -1;
	}
#undef F
	/* levels smaller than 4 pixels are left out: nobody would see them */
	for (w = width, h = height; ; w /= 2, h /= 2) {
		if (levels && (w < 4 || h < 4)) break;
		total += dxt ? ((w + 3) / 4) * ((h + 3) / 4) * 8 : w * h * size;
		levels++;
		if (!has_mips || w < 2 || h < 2) break;
	}
#ifdef VITA_TRACE
	xb_log("[tex] %d: format %x %ux%u, %u levels", bound, format, width, height, levels);
#endif
	change(D_TEXTURE);
	drop_data(t);
	data = pool_alloc(total);
	if (!data && dying_count) { psp_gl_wait(); data = pool_alloc(total); }
	if (!data) return -2;
	if (format == GL_RGB5 || format == GL_RGB5_A1 || format == GL_RGBA4) {
		row = malloc(width * height * size);
		if (!row) { pool_free(data); return -2; }
	}
	for (n = 0, w = width, h = height, dst = data; n < levels; n++, w /= 2, h /= 2) {
		unsigned bw = dxt ? (w + 3) / 4 : w, bh = dxt ? (h + 3) / 4 : h;
		if (row) {
			const uint16_t *in = (const uint16_t *)src;
			unsigned i;
			for (i = 0; i < w * h; i++) {
				uint32_t c = in[i];
				if (format == GL_RGB5) ((uint16_t *)row)[i] = (c & 0x7FE0) << 1 | (c & 0x0200) >> 4 | (c & 31);
				else if (format == GL_RGBA4) ((uint32_t *)row)[i] = ((c & 0xF000) << 12 | (c & 0x0F00) << 8 | (c & 0x00F0) << 4 | (c & 15)) * 0x11;
				else ((uint32_t *)row)[i] = (c & 0x8000 ? 0xFF000000 : 0) | (c & 0x7C00) << 9 | (c & 0x7000) << 4 |
					(c & 0x03E0) << 6 | (c & 0x0380) << 1 | (c & 31) << 3 | (c & 0x1C) >> 2;
			}
			swizzle(dst, (const uint8_t *)row, w, h, size);
			src += w * h * 2;
		} else {
			swizzle(dst, src, bw, bh, size);
			src += bw * bh * size;
		}
		dst += bw * bh * size;
	}
	free(row);
	t->data = data;
	t->bytes = total;
	t->width = width;
	t->height = height;
	t->levels = levels;
	psp_gl_stats.texture_bytes += total;
	return 0;
}

/* ------------------------------------------------------------------- start */
int psp_gl_init(int width, int height)
{
	const SceGxmProgram *vp = (const SceGxmProgram *)texture2d_rgba_v, *fp = (const SceGxmProgram *)texture2d_rgba_f;
	const char *v;
	uint32_t samples_w, samples_h, *notify;
	void *ring_vdm, *ring_vertex, *ring_fragment, *ring_usse, *patch, *patch_v, *patch_f, *depth_data;
	unsigned usse_offset, v_offset, f_offset;
	int i;
	if (started) return 0;
	logical_w = width;
	logical_h = height;
	if ((v = vita_getenv("ONI_ANTIALIAS")) != NULL)
		msaa = atoi(v) >= 4 ? SCE_GXM_MULTISAMPLE_4X : atoi(v) == 2 ? SCE_GXM_MULTISAMPLE_2X : SCE_GXM_MULTISAMPLE_NONE;

	{
		SceGxmInitializeParams p;
		memset(&p, 0, sizeof(p));
		p.displayQueueMaxPendingCount = BUFFERS - 1;
		p.displayQueueCallback = show_callback;
		p.displayQueueCallbackDataSize = sizeof(void *);
		p.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
		CHECK("start", sceGxmInitialize(&p));
	}
	{
		SceGxmContextParams p;
		memset(&p, 0, sizeof(p));
		ring_vdm = gpu_alloc("vdm", RAM, SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE * 4, SCE_GXM_MEMORY_ATTRIB_READ);
		ring_vertex = gpu_alloc("vertex ring", RAM, SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE, SCE_GXM_MEMORY_ATTRIB_READ);
		ring_fragment = gpu_alloc("fragment ring", RAM, SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE * 4, SCE_GXM_MEMORY_ATTRIB_READ);
		if (!ring_vdm || !ring_vertex || !ring_fragment) return -1;
		{
			SceUID id = sceKernelAllocMemBlock("usse ring", RAM, SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE, NULL);
			if (id < 0) return -1;
			sceKernelGetMemBlockBase(id, &ring_usse);
			CHECK("usse ring", sceGxmMapFragmentUsseMemory(ring_usse, SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE, &usse_offset));
		}
		p.hostMem = malloc(SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE);
		p.hostMemSize = SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE;
		p.vdmRingBufferMem = ring_vdm;
		p.vdmRingBufferMemSize = SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE * 4;
		p.vertexRingBufferMem = ring_vertex;
		p.vertexRingBufferMemSize = SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE;
		p.fragmentRingBufferMem = ring_fragment;
		p.fragmentRingBufferMemSize = SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE * 4;
		p.fragmentUsseRingBufferMem = ring_usse;
		p.fragmentUsseRingBufferMemSize = SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE;
		p.fragmentUsseRingBufferOffset = usse_offset;
		CHECK("context", sceGxmCreateContext(&p, &ctx));
	}
	{
		SceGxmRenderTargetParams p;
		memset(&p, 0, sizeof(p));
		p.width = SCREEN_W;
		p.height = SCREEN_H;
		p.scenesPerFrame = 2;
		p.multisampleMode = msaa;
		p.driverMemBlock = -1;
		CHECK("render target", sceGxmCreateRenderTarget(&p, &target));
	}
	for (i = 0; i < BUFFERS; i++) {
		screens[i].pixels = gpu_alloc("screen", VRAM, STRIDE * SCREEN_H * 4, SCE_GXM_MEMORY_ATTRIB_RW);
		if (!screens[i].pixels) return -1;
		memset(screens[i].pixels, 0, STRIDE * SCREEN_H * 4);
		CHECK("screen", sceGxmColorSurfaceInit(&screens[i].surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
			msaa ? SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE : SCE_GXM_COLOR_SURFACE_SCALE_NONE,
			SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SCREEN_W, SCREEN_H, STRIDE, screens[i].pixels));
		CHECK("sync", sceGxmSyncObjectCreate(&screens[i].sync));
	}
	samples_w = ALIGN(SCREEN_W, 32) * (msaa == SCE_GXM_MULTISAMPLE_4X ? 2 : 1);
	samples_h = ALIGN(SCREEN_H, 32) * (msaa ? 2 : 1);
	depth_data = gpu_alloc("depth", VRAM, samples_w * samples_h * 4, SCE_GXM_MEMORY_ATTRIB_RW);
	if (!depth_data) return -1;
	CHECK("depth", sceGxmDepthStencilSurfaceInit(&depth, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, samples_w, depth_data, NULL));

	{
		SceGxmShaderPatcherParams p;
		SceUID id;
		enum { BUFFER = 64 * 1024, USSE = 256 * 1024 };
		memset(&p, 0, sizeof(p));
		patch = gpu_alloc("patcher", RAM, BUFFER, SCE_GXM_MEMORY_ATTRIB_RW);
		if (!patch) return -1;
		id = sceKernelAllocMemBlock("vertex usse", RAM, USSE, NULL);
		if (id < 0) return -1;
		sceKernelGetMemBlockBase(id, &patch_v);
		CHECK("vertex usse", sceGxmMapVertexUsseMemory(patch_v, USSE, &v_offset));
		id = sceKernelAllocMemBlock("fragment usse", RAM, USSE, NULL);
		if (id < 0) return -1;
		sceKernelGetMemBlockBase(id, &patch_f);
		CHECK("fragment usse", sceGxmMapFragmentUsseMemory(patch_f, USSE, &f_offset));
		p.hostAllocCallback = patcher_alloc;
		p.hostFreeCallback = patcher_free;
		p.bufferMem = patch;
		p.bufferMemSize = BUFFER;
		p.vertexUsseMem = patch_v;
		p.vertexUsseMemSize = USSE;
		p.vertexUsseOffset = v_offset;
		p.fragmentUsseMem = patch_f;
		p.fragmentUsseMemSize = USSE;
		p.fragmentUsseOffset = f_offset;
		CHECK("patcher", sceGxmShaderPatcherCreate(&p, &patcher));
	}
	CHECK("vertex shader", sceGxmShaderPatcherRegisterProgram(patcher, vp, &vertex_id));
	CHECK("fragment shader", sceGxmShaderPatcherRegisterProgram(patcher, fp, &fragment_id));
	{
		SceGxmVertexAttribute a[3];
		SceGxmVertexStream s;
		memset(a, 0, sizeof(a));
		a[0].offset = offsetof(PspVertex, x);     a[0].format = SCE_GXM_ATTRIBUTE_FORMAT_F32; a[0].componentCount = 3;
		a[1].offset = offsetof(PspVertex, u);     a[1].format = SCE_GXM_ATTRIBUTE_FORMAT_F32; a[1].componentCount = 2;
		a[2].offset = offsetof(PspVertex, color); a[2].format = SCE_GXM_ATTRIBUTE_FORMAT_U8N; a[2].componentCount = 4;
		a[0].regIndex = sceGxmProgramParameterGetResourceIndex(sceGxmProgramFindParameterByName(vp, "position"));
		a[1].regIndex = sceGxmProgramParameterGetResourceIndex(sceGxmProgramFindParameterByName(vp, "texcoord"));
		a[2].regIndex = sceGxmProgramParameterGetResourceIndex(sceGxmProgramFindParameterByName(vp, "color"));
		s.stride = sizeof(PspVertex);
		s.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
		CHECK("vertex program", sceGxmShaderPatcherCreateVertexProgram(patcher, vertex_id, a, 3, &s, 1, &vertex_program));
	}
#define V(n) sceGxmProgramFindParameterByName(vp, n)
#define P(n) sceGxmProgramFindParameterByName(fp, n)
	u_wvp = V("wvp"); u_texmat = V("texmat"); u_modelview = V("modelview"); u_clip = V("clip_plane0"); u_clip_eq = V("clip_plane0_eq");
	u_alpha_cut = P("alphaCut"); u_alpha_op = P("alphaOp"); u_tex_env = P("texEnv"); u_env_color = P("texEnvColor");
	u_fog_mode = P("fog_mode"); u_fog_color = P("fogColor"); u_fog_near = P("fog_near"); u_fog_far = P("fog_far"); u_fog_density = P("fog_density");
#undef V
#undef P
	if (!u_wvp || !u_texmat || !u_alpha_cut || !u_alpha_op || !u_tex_env || !u_env_color || !u_fog_mode || !u_fog_color || !u_fog_near || !u_fog_far || !u_fog_density) {
		xb_log("[gxm] the shaders are not the right ones");
		return -1;
	}

	notify = (uint32_t *)sceGxmGetNotificationRegion();
	for (i = 0; i < FRAMES; i++) {
		frames[i].vertices = gpu_alloc("vertices", RAM, MAX_VERTICES * sizeof(PspVertex), SCE_GXM_MEMORY_ATTRIB_READ);
		frames[i].indices = gpu_alloc("indices", RAM, MAX_INDICES * sizeof(uint16_t), SCE_GXM_MEMORY_ATTRIB_READ);
		if (!frames[i].vertices || !frames[i].indices) return -1;
		frames[i].done.address = notify + i;
		frames[i].done.value = 0;
		notify[i] = 0;
	}
	pool = gpu_alloc("textures", VRAM, TEXTURE_POOL, SCE_GXM_MEMORY_ATTRIB_READ);
	pool_blocks = calloc(1, sizeof(*pool_blocks));
	if (!pool || !pool_blocks) return -1;
	pool_blocks->size = TEXTURE_POOL;
	/* 8x8, white */
	white.pixel = pool_alloc(8 * 8 * 4);
	for (i = 0; i < 64; i++) white.pixel[i] = 0xFFFFFFFF;
	CHECK("white", sceGxmTextureInitSwizzled(&white.tex, white.pixel, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 8, 8, 1));

	st.blend_src = GL_ONE;
	st.blend_dst = GL_ZERO;
	st.depth_func = GL_LEQUAL;
	st.depth_mask = 1;
	back = 1;
	started = 1;
	STEP("first scene", 0);
	begin_scene();
	STEP("game, no picture yet", 0);
	return in_scene ? 0 : -1;
}

void psp_gl_shutdown(void)
{
	if (!started) return;
	flush();
	if (in_scene) sceGxmEndScene(ctx, NULL, NULL);
	in_scene = started = 0;
	sceGxmFinish(ctx);
	sceGxmDisplayQueueFinish();
}

/* ------------------------------------------------------------ not needed */
const GLubyte *glGetString(GLenum n) { return (const GLubyte *)(n == GL_EXTENSIONS ? "" : n == GL_VERSION ? "1.1" : "PS Vita"); }
void glGetIntegerv(GLenum p, GLint *v) { *v = p == GL_MAX_TEXTURE_SIZE ? 4096 : p == GL_DOUBLEBUFFER ? 1 : p == GL_MAX_TEXTURE_UNITS_ARB ? 1 : 0; }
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
	(void)x; (void)y; (void)t;
	memset(p, 0, f == GL_DEPTH_COMPONENT ? sizeof(float) * w * h : 3 * w * h);
}
int xb_gl_set_swap_interval(int i) { (void)i; return 0; }
