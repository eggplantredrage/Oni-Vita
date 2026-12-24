#ifndef _PBGL_PBGL_H
#define _PBGL_PBGL_H

#ifdef __cplusplus
extern "C" {
#endif

#define PBGL_MAXRAM 0x03FFAFFF
#define PBGL_ALLOCFLAGS 0x404

/* Texture formats for pbgl_tex_upload(): the data is what Direct3D would call
 * these formats, so nothing gets converted. GL_ALPHA8, GL_LUMINANCE8, GL_RGBA8
 * (bytes R,G,B,A), GL_RGBA4 (as A4R4G4B4), GL_RGB5_A1 (as A1R5G5B5) and GL_RGB5
 * (as X1R5G5B5) are accepted as well. */
#define PBGL_D3D_DXT1     0x1D3D0001
#define PBGL_D3D_A8R8G8B8 0x1D3D0002
#define PBGL_D3D_X8R8G8B8 0x1D3D0003
#define PBGL_D3D_R5G6B5   0x1D3D0004
int pbgl_tex_upload(unsigned int format, unsigned int w, unsigned int h, int mips, const void *chain);

int pbgl_init(int init_pbkit);
void pbgl_set_swap_interval(int interval);
int pbgl_get_swap_interval(void);
void pbgl_swap_buffers(void);
void *pbgl_alloc(unsigned int size, int dynamic);
void pbgl_free(void *addr);
void pbgl_shutdown(void);

#ifdef __cplusplus
}
#endif

#endif // _PBGL_PBGL_H
