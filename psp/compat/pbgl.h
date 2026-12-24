/* Texture upload interface shared with the Xbox build's pbGL. */
#ifndef PBGL_H
#define PBGL_H
#define PBGL_D3D_DXT1     0x1D3D0001
#define PBGL_D3D_A8R8G8B8 0x1D3D0002
#define PBGL_D3D_X8R8G8B8 0x1D3D0003
#define PBGL_D3D_R5G6B5   0x1D3D0004
int pbgl_tex_upload(unsigned int format, unsigned int w, unsigned int h, int has_mips, const void *chain);
#endif
