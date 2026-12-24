/* Replaces pbkit's push buffer in a test link: decodes the commands that pbGL
   sends, checks their structure and draws them into the frame buffer. */
#include <windows.h>
#include <hal/video.h>
#include <pbkit/pbkit.h>
#include <pbkit/nv_regs.h>
#include <pbgl.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
void xb_log(const char *, ...);
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
static uint32_t *head, *put, *get; static uint32_t cap = 512 * 1024, high;
static uint32_t reg[0x2000 / 4]; static unsigned prim, nv, prims, tris, begins, resets, errors, tex_unbound;
typedef struct { float x, y, z, w, u, v, q, fog; float c[4]; } V;
static V vb[4096]; static float at[16][4]; static unsigned tri_left;
static float zb[640 * 480];
static float F(uint32_t v) { float f; memcpy(&f, &v, 4); return f; }
static void err(const char *s) { if (errors++ < 10) xb_log("GPU error: %s", s); }

typedef struct { int fmt, lw, lh, wrapu, wrapv; uint8_t *d; } Tex;

static uint32_t spread(uint32_t v) { v &= 0xFFF; v = (v | v << 8) & 0xF00FF; v = (v | v << 4) & 0xF0F0F0F; v = (v | v << 2) & 0x33333333; return (v | v << 1) & 0x55555555; }
static uint32_t swiz(uint32_t x, uint32_t y, int lw, int lh)
{
	int m = min(lw, lh); uint32_t k = (1u << m) - 1;
	return spread(x & k) | spread(y & k) << 1 | (lw > lh ? x >> m : y >> m) << (2 * m);
}
static void rgb16(uint32_t c, int g6, float *o) { if (g6) { o[0] = (c >> 11) / 31.f; o[1] = ((c >> 5) & 63) / 63.f; } else { o[0] = ((c >> 10) & 31) / 31.f; o[1] = ((c >> 5) & 31) / 31.f; } o[2] = (c & 31) / 31.f; }
static void texel(const Tex *t, float u, float v, float *o)
{
	uint32_t w = 1u << t->lw, h = 1u << t->lh, x, y, off;
	if (t->wrapu) u -= floorf(u); else u = u < 0 ? 0 : u > .9999f ? .9999f : u;
	if (t->wrapv) v -= floorf(v); else v = v < 0 ? 0 : v > .9999f ? .9999f : v;
	x = (uint32_t)(u * w) & (w - 1); y = (uint32_t)(v * h) & (h - 1); off = swiz(x, y, t->lw, t->lh); o[3] = 1;
	switch (t->fmt) {
		case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_Y8: o[0] = o[1] = o[2] = t->d[off] / 255.f; break;
		case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8: o[0] = o[1] = o[2] = 1; o[3] = t->d[off] / 255.f; break;
		case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8Y8: o[0] = o[1] = o[2] = t->d[off * 2] / 255.f; o[3] = t->d[off * 2 + 1] / 255.f; break;
		case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A1R5G5B5: o[3] = (float)(((uint16_t *)t->d)[off] >> 15); /* fall through */
		case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_X1R5G5B5: rgb16(((uint16_t *)t->d)[off], 0, o); break;
		case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_R5G6B5: rgb16(((uint16_t *)t->d)[off], 1, o); break;
		case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A4R4G4B4: { uint16_t p = ((uint16_t *)t->d)[off]; o[3] = (p >> 12) / 15.f; o[0] = ((p >> 8) & 15) / 15.f; o[1] = ((p >> 4) & 15) / 15.f; o[2] = (p & 15) / 15.f; break; }
		case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8: o[3] = t->d[off * 4 + 3] / 255.f; /* fall through */
		case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_X8R8G8B8: o[0] = t->d[off * 4 + 2] / 255.f; o[1] = t->d[off * 4 + 1] / 255.f; o[2] = t->d[off * 4] / 255.f; break;
		case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8B8G8R8: o[0] = t->d[off * 4] / 255.f; o[1] = t->d[off * 4 + 1] / 255.f; o[2] = t->d[off * 4 + 2] / 255.f; o[3] = t->d[off * 4 + 3] / 255.f; break;
		case NV097_SET_TEXTURE_FORMAT_COLOR_L_DXT1_A1R5G5B5: {
			uint8_t *k = t->d + ((y / 4) * max(w / 4, 1) + x / 4) * 8; uint32_t c0 = k[0] | k[1] << 8, c1 = k[2] | k[3] << 8, i = (k[4 + (y & 3)] >> ((x & 3) * 2)) & 3; int n; float a[3], e[3];
			rgb16(c0, 1, a); rgb16(c1, 1, e);
			for (n = 0; n < 3; n++) o[n] = i == 0 ? a[n] : i == 1 ? e[n] : c0 > c1 ? (i == 2 ? (2 * a[n] + e[n]) / 3 : (a[n] + 2 * e[n]) / 3) : (i == 2 ? (a[n] + e[n]) / 2 : 0);
			if (c0 <= c1 && i == 3) o[3] = 0;
			break; }
		default: err("unexpected texture format"); o[0] = o[2] = 1; o[1] = 0;
	}
}
static uint32_t level_size(const Tex *t)
{
	uint32_t n = 1u << (t->lw + t->lh);
	switch (t->fmt) {
		case NV097_SET_TEXTURE_FORMAT_COLOR_L_DXT1_A1R5G5B5: return max((1u << t->lw) / 4, 1) * max((1u << t->lh) / 4, 1) * 8;
		case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_Y8: case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8: return n;
		case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8R8G8B8: case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_X8R8G8B8: case NV097_SET_TEXTURE_FORMAT_COLOR_SZ_A8B8G8R8: return n * 4;
	}
	return n * 2;
}
static float cin(uint32_t b, int ch, const float *pc, const float *tx, const float *sp)
{
	uint32_t s = b & 15; const float *r = s == 4 ? pc : s == 8 ? tx : s == 12 ? sp : NULL; float v;
	if (s && !r) err("unexpected combiner input");
	v = !r ? 0 : (ch == 3) ? r[(b & 16) ? 3 : 2] : (b & 16) ? r[3] : r[ch];
	return (b >> 5) == 1 ? 1 - v : v;
}
static float bf(uint32_t f, int i, const float *s, const float *d)
{
	switch (f) { case GL_ZERO: return 0; case GL_ONE: return 1; case GL_SRC_COLOR: return s[i]; case GL_ONE_MINUS_SRC_COLOR: return 1 - s[i]; case GL_SRC_ALPHA: return s[3]; case GL_ONE_MINUS_SRC_ALPHA: return 1 - s[3]; case GL_DST_COLOR: return d[i]; case GL_ONE_MINUS_DST_COLOR: return 1 - d[i]; case GL_DST_ALPHA: return d[3]; case GL_ONE_MINUS_DST_ALPHA: return 1 - d[3]; }
	err("unexpected blend factor"); return 1;
}
static int cmp(uint32_t f, float a, float b) { switch (f & 7) { case 0: return 0; case 1: return a < b; case 2: return a == b; case 3: return a <= b; case 4: return a > b; case 5: return a != b; case 6: return a >= b; } return 1; }
static void tri(V *a, V *b, V *c)
{
	uint32_t *fb = (uint32_t *)XVideoGetFB(); int x, y, i; float ar = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y);
	int x0, x1, y0, y1; Tex t; int textured = (reg[NV097_SET_TEXTURE_CONTROL0 / 4] & 0x40000000) != 0, stages = reg[NV097_SET_COMBINER_CONTROL / 4] & 15, s;
	const uint32_t fmt = reg[NV097_SET_TEXTURE_FORMAT / 4], ad = reg[NV097_SET_TEXTURE_ADDRESS / 4], cm = reg[NV097_SET_COLOR_MASK / 4];
	int mips = ((reg[NV097_SET_TEXTURE_FILTER / 4] >> 16) & 255) >= 3 ? (fmt >> 16) & 15 : 1, wbuf = (reg[NV097_SET_CONTROL0 / 4] >> 16) & 1; float maxlod = ((reg[NV097_SET_TEXTURE_CONTROL0 / 4] >> 6) & 0xFFF) / 256.f;
	tris++; if (ar == 0 || !tri_left) return;
	if (!(ar == ar)) { err("vertex is not a number"); return; }
	tri_left--;
	x0 = max(0, (int)min(a->x, min(b->x, c->x))); x1 = min(639, (int)max(a->x, max(b->x, c->x)) + 1); y0 = max(0, (int)min(a->y, min(b->y, c->y))); y1 = min(479, (int)max(a->y, max(b->y, c->y)) + 1);
	t.fmt = (fmt >> 8) & 0x7F; t.lw = (fmt >> 20) & 15; t.lh = (fmt >> 24) & 15; t.wrapu = (ad & 15) == 1; t.wrapv = ((ad >> 8) & 15) == 1; t.d = (uint8_t *)(0x80000000 | reg[NV097_SET_TEXTURE_OFFSET / 4]);
	if (textured && !reg[NV097_SET_TEXTURE_OFFSET / 4]) { if (tex_unbound++ < 12) xb_log("no texture: (%.0f,%.0f) (%.0f,%.0f) (%.0f,%.0f) colour %.2f %.2f %.2f %.2f blend %u", a->x, a->y, b->x, b->y, c->x, c->y, a->c[0], a->c[1], a->c[2], a->c[3], reg[NV097_SET_BLEND_ENABLE / 4]); return; }
	for (y = y0; y <= y1; y++) for (x = x0; x <= x1; x++) {
		float px = x + .5f, py = y + .5f, w0 = ((b->x - px) * (c->y - py) - (c->x - px) * (b->y - py)) / ar, w1 = ((c->x - px) * (a->y - py) - (a->x - px) * (c->y - py)) / ar, w2 = 1 - w0 - w1, p[4], z, tx[4] = { 0, 0, 0, 1 }, sp[4] = { 0, 0, 0, 0 }, d[4], r[4];
		uint32_t old;
		if (w0 < 0 || w1 < 0 || w2 < 0) continue;
		z = w0 * a->z + w1 * b->z + w2 * c->z;
		if (z < 0 || z > (float)0xFFFFFF + 1) continue;
		if (wbuf) z = w0 * a->w + w1 * b->w + w2 * c->w; /* the depth buffer holds W in this mode */
		if (reg[NV097_SET_DEPTH_TEST_ENABLE / 4] && !cmp(reg[NV097_SET_DEPTH_FUNC / 4], floorf(z), floorf(zb[y * 640 + x]))) continue;
		for (i = 0; i < 4; i++) p[i] = w0 * a->c[i] + w1 * b->c[i] + w2 * c->c[i];
		if (textured) { float q = w0 * a->q + w1 * b->q + w2 * c->q; float tu = (w0 * a->u + w1 * b->u + w2 * c->u) / q, tv = (w0 * a->v + w1 * b->v + w2 * c->v) / q; Tex m = t;
			if (mips > 1) { /* the level from how far the coordinates move to the next pixel */
				float r = 0, l; int k;
				for (k = 0; k < 2; k++) { float qx = px + !k, qy = py + k, v0 = ((b->x - qx) * (c->y - qy) - (c->x - qx) * (b->y - qy)) / ar, v1 = ((c->x - qx) * (a->y - qy) - (a->x - qx) * (c->y - qy)) / ar, v2 = 1 - v0 - v1, q2 = v0 * a->q + v1 * b->q + v2 * c->q, du = ((v0 * a->u + v1 * b->u + v2 * c->u) / q2 - tu) * (1 << t.lw), dv = ((v0 * a->v + v1 * b->v + v2 * c->v) / q2 - tv) * (1 << t.lh); r = max(r, sqrtf(du * du + dv * dv)); }
				l = r > 1 ? log(r) * 1.442695f : 0; l = min(l, maxlod); k = min((int)(l + .5f), mips - 1);
				while (k-- > 0) { m.d += level_size(&m); if (m.lw) m.lw--; if (m.lh) m.lh--; }
			}
			texel(&m, tu, tv, tx); }
		for (s = 0; s < stages; s++) {
			uint32_t ci = reg[NV097_SET_COMBINER_COLOR_ICW / 4 + s], ai = reg[NV097_SET_COMBINER_ALPHA_ICW / 4 + s], co = reg[NV097_SET_COMBINER_COLOR_OCW / 4 + s], ao = reg[NV097_SET_COMBINER_ALPHA_OCW / 4 + s];
			float n[4]; memcpy(n, sp, 16);
			for (i = 0; i < 4; i++) { uint32_t in = i == 3 ? ai : ci, out = i == 3 ? ao : co; float ab = cin(in >> 24, i, p, tx, sp) * cin((in >> 16) & 255, i, p, tx, sp), cd = cin((in >> 8) & 255, i, p, tx, sp) * cin(in & 255, i, p, tx, sp);
				if (((out >> 4) & 15) == 12) n[i] = ab; if ((out & 15) == 12) n[i] = cd; if (((out >> 8) & 15) == 12) n[i] = ab + cd; n[i] = n[i] < 0 ? 0 : n[i] > 1 ? 1 : n[i]; }
			memcpy(sp, n, 16);
		}
		if (((reg[NV097_SET_COMBINER_SPECULAR_FOG_CW0 / 4] >> 24) & 15) == 3) { float f = w0 * a->fog + w1 * b->fog + w2 * c->fog; uint32_t fc = reg[NV097_SET_FOG_COLOR / 4]; if (!reg[NV097_SET_FOG_ENABLE / 4]) err("fog combiner without fog"); f = f < 0 ? 0 : f > 1 ? 1 : f; for (i = 0; i < 3; i++) sp[i] = sp[i] * f + (1 - f) * ((fc >> (8 * i)) & 255) / 255.f; }
		if (reg[NV097_SET_ALPHA_TEST_ENABLE / 4] && !cmp(reg[NV097_SET_ALPHA_FUNC / 4], sp[3], reg[NV097_SET_ALPHA_REF / 4] / 255.f)) continue;
		if (reg[NV097_SET_DEPTH_MASK / 4]) zb[y * 640 + x] = z;
		old = fb[y * 640 + x]; d[0] = ((old >> 16) & 255) / 255.f; d[1] = ((old >> 8) & 255) / 255.f; d[2] = (old & 255) / 255.f; d[3] = (old >> 24) / 255.f;
		for (i = 0; i < 4; i++) { r[i] = reg[NV097_SET_BLEND_ENABLE / 4] ? sp[i] * bf(reg[NV097_SET_BLEND_FUNC_SFACTOR / 4], i, sp, d) + d[i] * bf(reg[NV097_SET_BLEND_FUNC_DFACTOR / 4], i, sp, d) : sp[i]; r[i] = r[i] > 1 ? 1 : r[i] < 0 ? 0 : r[i]; }
		if (!(cm & 0x10000)) r[0] = d[0]; if (!(cm & 0x100)) r[1] = d[1]; if (!(cm & 1)) r[2] = d[2]; if (!(cm & 0x1000000)) r[3] = d[3];
		fb[y * 640 + x] = (uint32_t)(r[3] * 255 + .5f) << 24 | (uint32_t)(r[0] * 255 + .5f) << 16 | (uint32_t)(r[1] * 255 + .5f) << 8 | (uint32_t)(r[2] * 255 + .5f);
	}
}
static void vertex(float x, float y, float z, float w)
{
	const float *m = (float *)&reg[NV097_SET_COMPOSITE_MATRIX / 4], *mv = (float *)&reg[NV097_SET_MODEL_VIEW_MATRIX / 4], *pl = (float *)&reg[NV097_SET_FOG_PLANE / 4], *fp = (float *)&reg[NV097_SET_FOG_PARAMS / 4]; float p[4] = { x, y, z, w }, r[4], e[4]; int i, k; V *v;
	if (!prim) { err("vertex outside of begin/end"); return; }
	if (nv >= 4096) { err("too many vertices in a test primitive"); return; }
	v = &vb[nv];
	for (i = 0; i < 4; i++) for (r[i] = e[i] = 0, k = 0; k < 4; k++) { r[i] += m[i * 4 + k] * p[k]; e[i] += mv[i * 4 + k] * p[k]; }
	v->x = r[0] / r[3]; v->y = r[1] / r[3]; v->z = r[2] / r[3]; v->w = r[3]; v->u = at[9][0]; v->v = at[9][1]; v->q = at[9][3]; memcpy(v->c, at[3], 16);
	v->fog = fp[0] + fp[1] * (e[0] * pl[0] + e[1] * pl[1] + e[2] * pl[2] + pl[3]) - 1;
	nv++;
	if (prim == GL_TRIANGLES + 1 && nv == 3) { tri(&vb[0], &vb[1], &vb[2]); prims++; nv = 0; }
	else if (prim == GL_QUADS + 1 && nv == 4) { tri(&vb[0], &vb[1], &vb[2]); tri(&vb[0], &vb[2], &vb[3]); prims++; nv = 0; }
}
static void method(uint32_t m, uint32_t d)
{
	int i;
	if (m >= 0x2000) { err("bad method"); return; }
	reg[m / 4] = d;
	if (prim && !(m >= 0x1500 && m < 0x1530) && !(m >= 0x1940 && m < 0x1980) && !(m >= 0x1A00 && m < 0x1B00) && m != NV097_SET_BEGIN_END) err("state change inside begin/end");
	if (m == NV097_SET_BEGIN_END) { if (d && prim) err("begin inside begin"); if (!d && !prim) err("end without begin"); if (!d && (prim == GL_POLYGON + 1 || prim == GL_TRIANGLE_FAN + 1)) { for (i = 2; i < (int)nv; i++) tri(&vb[0], &vb[i - 1], &vb[i]); prims++; } else if (!d && prim == GL_TRIANGLE_STRIP + 1) { for (i = 2; i < (int)nv; i++) tri(&vb[i - 2], &vb[i - 1], &vb[i]); prims++; } else if (!d && nv && prim != GL_LINES + 1 && prim != GL_LINE_STRIP + 1 && prim != GL_LINE_LOOP + 1 && prim != GL_POINTS + 1) err("incomplete primitive"); if (d) begins++; prim = d; nv = 0; }
	else if (m >= 0x1940 && m < 0x1980) for (i = 0; i < 4; i++) at[(m - 0x1940) / 4][i] = ((d >> (8 * i)) & 255) / 255.f;
	else if (m >= 0x1A00 && m < 0x1B00) at[(m - 0x1A00) / 16][((m - 0x1A00) / 4) & 3] = F(d);
	else if (m == NV097_SET_VERTEX3F + 8) vertex(F(reg[m / 4 - 2]), F(reg[m / 4 - 1]), F(d), 1);
	else if (m == NV097_SET_VERTEX4F + 12) vertex(F(reg[m / 4 - 3]), F(reg[m / 4 - 2]), F(reg[m / 4 - 1]), F(d));
	else if (m == NV097_CLEAR_SURFACE) { uint32_t *fb = (uint32_t *)XVideoGetFB(); float z = (float)(reg[NV097_SET_ZSTENCIL_CLEAR_VALUE / 4] >> 8); for (i = 0; i < 640 * 480; i++) { if (d & 0xF0) fb[i] = reg[NV097_SET_COLOR_CLEAR_VALUE / 4] & 0xFFFFFF; if (d & 1) zb[i] = z; } }
}
static int draw_now = 1;
void pb_size(DWORD n) { cap = n; }
int pb_init(void) { head = put = get = calloc(1, cap + 8192); return head ? 0 : -1; }
uint32_t *pb_begin(void) { return put; }
void pb_end(uint32_t *e)
{
	put = e; if ((uint32_t)((char *)put - (char *)head) > high) high = (char *)put - (char *)head;
	if ((char *)put > (char *)head + cap) { err("push buffer overflow"); }
	while (get < put) { uint32_t h = *get++, n = (h >> 18) & 0x7FF, m = h & 0x1FFC; while (n--) { method(m, *get++); if (!(h & 0x40000000)) m += 4; } }
	if (get != put) err("truncated command");
}
void pb_reset(void) { put = get = head; resets++; }
int pb_busy(void) { return 0; } void pb_kill(void) {}
DWORD pb_back_buffer_width(void) { return 640; } DWORD pb_back_buffer_height(void) { return 480; }
void pb_target_back_buffer(void) { reg[NV097_SET_CONTROL0 / 4] = 0x00110001; } /* as the real one does */ void pb_show_front_screen(void) {} void pb_show_debug_screen(void) {}
