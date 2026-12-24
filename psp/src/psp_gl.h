/* Drawing for the engine's OpenGL code, on top of sceGu. */
#ifndef PSP_DRAW_H
#define PSP_DRAW_H
#include <stdint.h>

typedef struct { float u, v; uint32_t color; float x, y, z; } PspVertex;

extern PspVertex *psp_gl_next;      /* where the next vertex goes */
extern float psp_gl_depth_a, psp_gl_depth_b;   /* screen z = a + b / w */

/* Makes room for a polygon; the vertices are then written to psp_gl_next. */
void psp_gl_polygon_begin(void);
/* n vertices were written: a convex polygon, as a fan */
void psp_gl_polygon_end(int n);
void psp_gl_line(const PspVertex *a, const PspVertex *b);

/* x, y in screen pixels. The engine has already projected everything, but the
   graphics chip can only draw textures in perspective if it does the division
   itself, so the projection is undone here: (x w, y w, -w). */
static inline void psp_gl_vertex(float u, float v, uint32_t color, float x, float y, float w)
{
	PspVertex *p = psp_gl_next++;
	p->u = u; p->v = v; p->color = color;
	p->x = x * w; p->y = y * w; p->z = -w;
}

/* the w that belongs to a screen z */
static inline float psp_gl_w_from_z(float z)
{
	if (z < 0.001f) z = 0.001f;
	if (z > 0.9995f) z = 0.9995f;
	return psp_gl_depth_b / (z - psp_gl_depth_a);
}

int  psp_gl_init(int width, int height);     /* the size the engine draws for */
void psp_gl_shutdown(void);
void psp_gl_set_planes(float z_near, float z_far);
void psp_gl_swap(void);
void psp_gl_wait(void);                      /* until nothing is being drawn */
typedef struct { uint32_t frames, triangles, draws, texture_bytes, waited_us; } PspGlStats;
extern PspGlStats psp_gl_stats;
#endif
