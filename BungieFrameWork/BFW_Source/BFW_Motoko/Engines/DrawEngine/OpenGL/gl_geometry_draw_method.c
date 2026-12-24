/*
	gl_geometry_draw_method.c
	Tuesday Aug. 15, 2000 8:51 pm
	Stefan
*/

#ifdef __ONADA__

/*---------- includes */

#include "gl_engine.h"

/*---------- macromania */

// 09/01/2000 ripped out all the conditional vertex array code since Oni will never use it.

#if defined(GEOM_TYPE) && defined(GEOM_SPLIT_TYPE) && defined(NUM_VERTICES) && defined(GEOMETRY_MODE) && defined(FUNCTION_NAME)

#ifdef COUNTER_NAME
UUtUns32 COUNTER_NAME = 0;
#endif

#if ONI_PSP || ONI_VITA
// Straight into the vertex buffer (psp/src/psp_gl.h, which the Vita shares): everything goes through here.
#undef SUBMIT_POINT
#undef SUBMIT_COLOR
#undef SUBMIT_COLOR_SPLIT
#undef SUBMIT_BASE_QRST
#undef SUBMIT_BASE_QRST_SPLIT
#undef SUBMIT_ENV_QRST
#define PSP_ARGB(c)	(((c) & 0x0000FF00) | (((c) >> 16) & 0xFF) | (((c) & 0xFF) << 16) | alpha)
#define SUBMIT_COLOR(G,j)				color= PSP_ARGB(vertex_shades[G->indices[j]]);
#define SUBMIT_COLOR_SPLIT(G,j)			color= PSP_ARGB(G->shades[j]);
#define SUBMIT_BASE_QRST(G,j)			uv= base_texture_coords + G->indices[j];
#define SUBMIT_BASE_QRST_SPLIT(G,j)		uv= base_texture_coords + G->baseUVIndices.indices[j];
#define SUBMIT_ENV_QRST(G,j)			uv= env_texture_coords + G->indices[j];
#define SUBMIT_POINT(j)	psp_gl_vertex(uv->u, uv->v, color, our_screen_points[j]->x, our_screen_points[j]->y, flat ? flat_w : 1.f / our_screen_points[j]->invW);
#undef SUBMIT_ENV_QRST0
#undef SUBMIT_BASE_QRST1
#define SUBMIT_ENV_QRST0(G,j)			// one texture at a time: this mode is not used
#define SUBMIT_BASE_QRST1(G,j)
#undef GEOM_BEGIN
#undef GEOM_END
#define GEOM_BEGIN()	psp_gl_polygon_begin()
#define GEOM_END()		psp_gl_polygon_end(NUM_VERTICES)
#else
#define GEOM_BEGIN()	GL_FXN(glBegin)(GEOMETRY_MODE)
#define GEOM_END()		GL_FXN(glEnd)()
#define SUBMIT_POINT(j)			GL_FXN(glVertex3f)(our_screen_points[j]->x, our_screen_points[j]->y, ZCOORD(our_screen_points[j]->z));

#define SUBMIT_COLOR(G,j) { \
    const unsigned long c= vertex_shades[G->indices[j]]; \
    GL_FXN(glColor4ub)((byte)((c&0x00FF0000)>>16), \
    (byte)((c&0x0000FF00)>>8), \
    (byte)(c&0x000000FF), \
    gl->constant_color.a); \
}

#define SUBMIT_COLOR_SPLIT(G,j)	{ \
    const unsigned long c= G->shades[j]; \
    GL_FXN(glColor4ub)((byte)((c&0x00FF0000)>>16), \
    (byte)((c&0x0000FF00)>>8), \
    (byte)(c&0x000000FF), \
    gl->constant_color.a); \
}

#define SUBMIT_BASE_QRST(G,j)	{ \
    const float oow= our_screen_points[j]->invW; \
    GL_FXN(glTexCoord4f)(base_texture_coords[G->indices[j]].u * oow, \
                         base_texture_coords[G->indices[j]].v * oow, \
                         0.f, oow); \
}

#define SUBMIT_BASE_QRST_SPLIT(G,j)	{ \
    const float oow= our_screen_points[j]->invW; \
    GL_FXN(glTexCoord4f)(base_texture_coords[G->baseUVIndices.indices[j]].u * oow, \
                         base_texture_coords[G->baseUVIndices.indices[j]].v * oow, \
                         0.f, oow); \
}

#define SUBMIT_ENV_QRST(G,j)	{ \
    const float oow= our_screen_points[j]->invW; \
    GL_FXN(glTexCoord4f)(env_texture_coords[G->indices[j]].u * oow, \
         		env_texture_coords[G->indices[j]].v * oow, \
		        0.f, oow); \
}
#define SUBMIT_BASE_QRST1(G,j)	{ \
        const float oow= our_screen_points[j]->invW; \
        GL_EXT(glMultiTexCoord4fARB)(GL_TEXTURE1_ARB, base_texture_coords[G->indices[j]].u * oow, \
              			     base_texture_coords[G->indices[j]].v * oow, \
			             0.f, oow); \
}
#define SUBMIT_ENV_QRST0(G,j)	{ \
        const float oow= our_screen_points[j]->invW; \
        GL_EXT(glMultiTexCoord4fARB)(GL_TEXTURE0_ARB, env_texture_coords[G->indices[j]].u * oow, \
        env_texture_coords[G->indices[j]].v * oow, \
        0.f, oow); \
}

#endif // ONI_PSP || ONI_VITA

/*---------- code */

static void FUNCTION_NAME (
	GEOM_TYPE *in_geom)
{
	const M3tPointScreen *screen_points= gl->state_ptr[M3cDrawStatePtrType_ScreenPointArray];
	const UUtUns32 *vertex_shades= gl->state_ptr[M3cDrawStatePtrType_ScreenShadeArray_DC];
	const M3tPointScreen *our_screen_points[NUM_VERTICES];
	const M3tTextureCoord *base_texture_coords= gl->state_ptr[M3cDrawStatePtrType_TextureCoordArray];
	int i;
#if ONI_PSP || ONI_VITA
	extern UUtUns32 psp_gl_color(void);
	static const M3tTextureCoord no_uv= {0.f, 0.f};
	const M3tTextureCoord *uv= &no_uv;
	const UUtUns32 alpha= (UUtUns32)gl->constant_color.a << 24;
	UUtUns32 color= psp_gl_color();
	boolean flat;
	float flat_w= 1.f;
#endif

	/* because we know that we will always be in 2D mode, we can avoid calling this
	gl_camera_update(_camera_mode_2d);*/

#ifdef COUNTER_NAME
        COUNTER_NAME++;
#endif

	for (i=0; i<NUM_VERTICES; i++)
	{
		our_screen_points[i]= screen_points + in_geom->indices[i];
	}
#if ONI_PSP || ONI_VITA
	// polygons that face the screen (the interface) only have a proper z
	flat= (our_screen_points[0]->invW == our_screen_points[1]->invW) && (our_screen_points[1]->invW == our_screen_points[2]->invW);
	if (flat) flat_w= psp_gl_w_from_z(our_screen_points[0]->z);
#endif

	switch (gl->geom_draw_mode)
	{
		case _geom_draw_mode_default:
			// diffuse color + base texture
			gl_set_textures(gl->texture0, NULL, NONE, NONE); // this will flush buffers if needed
			GEOM_BEGIN();
			for (i=0; i<NUM_VERTICES; i++)
			{
				SUBMIT_COLOR(in_geom, i)
				SUBMIT_BASE_QRST(in_geom, i)
				SUBMIT_POINT(i)
			}
			GEOM_END();
			break;

		case _geom_draw_mode_wireframe:
		#if ONI_PSP || ONI_VITA
			break;	// only for debugging
		#endif
			gl_set_textures(NULL, NULL, GL_ONE, GL_ZERO); // this will flush buffers if needed
			GL_FXN(glBegin)(GL_LINE_STRIP);
			for (i=0; i<NUM_VERTICES; i++)
			{
				SUBMIT_POINT(i)
			}
			SUBMIT_POINT(0)
			GL_FXN(glEnd)();
			break;

		case _geom_draw_mode_gourand:
			// diffuse color only
			gl_set_textures(NULL, NULL, GL_ONE, GL_ZERO); // this will flush buffers if needed
			GEOM_BEGIN();
			for (i=0; i<NUM_VERTICES; i++)
			{
				SUBMIT_COLOR(in_geom, i)
				SUBMIT_POINT(i)
			}
			GEOM_END();
			break;

		case _geom_draw_mode_flat:
			// single texture only
			gl_set_textures(gl->texture0, NULL, NONE, NONE); // this will flush buffers if needed
			GEOM_BEGIN();
			for (i=0; i<NUM_VERTICES; i++)
			{
				SUBMIT_BASE_QRST(in_geom, i)
				SUBMIT_POINT(i)
			}
			GEOM_END();
			break;

		case _geom_draw_mode_split:
			// diffuse color + base texture
			{
				GEOM_SPLIT_TYPE *in_geom_split= (GEOM_SPLIT_TYPE *)in_geom;

				gl_set_textures(gl->texture0, NULL, NONE, NONE); // this will flush buffers if needed
				GEOM_BEGIN();
				for (i=0; i<NUM_VERTICES; i++)
				{
					SUBMIT_COLOR_SPLIT(in_geom_split, i)
					SUBMIT_BASE_QRST_SPLIT(in_geom_split, i)
					SUBMIT_POINT(i)
				}
				GEOM_END();
			}
			break;

		case _geom_draw_mode_environment_map_multipass:
			// diffuse + texture, src blend= 1, dst blend= 0
			{
				const M3tTextureCoord *env_texture_coords= gl->state_ptr[M3cDrawStatePtrType_EnvTextureCoordArray];

				gl_set_textures(gl->texture0, NULL, GL_ONE, GL_ZERO); // this will flush buffers if needed
				GEOM_BEGIN();
				for (i=0; i<NUM_VERTICES; i++)
				{
					SUBMIT_COLOR(in_geom, i)
					SUBMIT_ENV_QRST(in_geom, i)
					SUBMIT_POINT(i)
				}
				GEOM_END();
			}
			break;

		case _geom_draw_mode_base_map_multipass:
			// diffuse + texture, src blend= 1, dst blend= src alpha
			gl_set_textures(gl->texture1, NULL, GL_ONE, GL_SRC_ALPHA); // this will flush buffers if needed
			GEOM_BEGIN();
			for (i=0; i<NUM_VERTICES; i++)
			{
				SUBMIT_COLOR(in_geom, i)
				SUBMIT_BASE_QRST(in_geom, i)
				SUBMIT_POINT(i)
			}
			GEOM_END();
			break;

		case _geom_draw_mode_environment_map:
			// diffuse color, base texture & enviroment map texture
			{
				const M3tTextureCoord *env_texture_coords= gl->state_ptr[M3cDrawStatePtrType_EnvTextureCoordArray];

				if (gl->multitexture)
				{
					gl_set_textures(gl->texture0, gl->texture1, NONE, NONE); // this will flush buffers if needed
					GEOM_BEGIN();
					for (i=0; i<NUM_VERTICES; i++)
					{
						SUBMIT_COLOR(in_geom, i)
						SUBMIT_ENV_QRST0(in_geom, i)
						SUBMIT_BASE_QRST1(in_geom, i)
						SUBMIT_POINT(i)
					}
					GEOM_END();
				}
				else // no multitexture; multipass per-poly, yuck (should be using the above multipass modes)
				{
					UUmAssert(0); // why are you not using the above multipass modes?

					// render first pass
					gl_set_textures(gl->texture0, NULL, GL_ONE, GL_ZERO); // this will flush buffers if needed
					GEOM_BEGIN();
					for (i=0; i<NUM_VERTICES; i++)
					{
						SUBMIT_COLOR(in_geom, i)
						SUBMIT_ENV_QRST(in_geom, i)
						SUBMIT_POINT(i)
					}
					GEOM_END();
					// render second pass
					gl_set_textures(gl->texture1, NULL, GL_ONE, GL_SRC_ALPHA); // this will flush buffers if needed
					GEOM_BEGIN();
					for (i=0; i<NUM_VERTICES; i++)
					{
						SUBMIT_COLOR(in_geom, i)
						SUBMIT_BASE_QRST(in_geom, i)
						SUBMIT_POINT(i)
					}
					GEOM_END();
				}
			}
			break;

		case _geom_draw_mode_environment_map_low_quality:
			// base map rgb & ignore alpha channel
			gl_set_textures(gl->texture1, NULL, GL_ONE, GL_ZERO); // this will flush buffers if needed
			GEOM_BEGIN();
			for (i=0; i<NUM_VERTICES; i++)
			{
				SUBMIT_COLOR(in_geom, i)
				SUBMIT_BASE_QRST(in_geom, i)
				SUBMIT_POINT(i)
			}
			GEOM_END();
			break;

		default:
			UUmAssert(0);
			break;
	}

	UUmAssert(gl_GetError() == GL_NO_ERROR);

	return;
}

#endif // defined(GEOM_TYPE) && (GEOM_SPLIT_TYPE) && (NUM_VERTICES) && (GEOMETRY_MODE) && (FUNCTION_NAME)

#undef GEOM_TYPE
#undef GEOM_SPLIT_TYPE
#undef NUM_VERTICES
#undef GEOMETRY_MODE
#undef GEOM_BEGIN
#undef GEOM_END
#undef FUNCTION_NAME
#undef COUNTER_NAME

#endif // __ONADA__

