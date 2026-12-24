/* Path handling: the engine uses '/' separated paths relative to the program.
   Kept free of Xbox headers so that it can be tested on a PC. */
#include "xb_main.h"
#include <string.h>

/* for_write (or a file that was written earlier): XB_SAVE_DIR\name
   otherwise: D:\name, D: being the folder or disc that default.xbe is on */
void xb_make_path(const char *path, int for_write, char *out, unsigned n)
{
	const char *root = for_write ? XB_SAVE_DIR "\\" : "D:\\";
	unsigned o = 0;
	int absolute = strchr(path, ':') != NULL;

	if (!n) return;
	if (!absolute) while (*root && o + 1 < n) out[o++] = *root++;

	while (*path) {
		/* skip "./" and doubled separators */
		int at_start = (o == 0) || out[o - 1] == '\\';
		if (at_start && path[0] == '.' && (path[1] == '/' || path[1] == '\\')) { path += 2; continue; }
		if (at_start && path[0] == '.' && path[1] == 0) { path++; continue; }
		if ((*path == '/' || *path == '\\') && at_start) { path++; continue; }
		if (o + 1 >= n) break;
		out[o++] = (*path == '/') ? '\\' : *path;
		path++;
	}
	/* a trailing separator is only right for a drive root */
	while (o > 3 && out[o - 1] == '\\') o--;
	out[o] = 0;
}
