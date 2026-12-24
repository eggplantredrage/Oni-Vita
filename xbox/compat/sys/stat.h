#ifndef XB_SYS_STAT_H
#define XB_SYS_STAT_H
#include <sys/types.h>
#include <time.h>
struct stat { mode_t st_mode; off_t st_size; time_t st_mtime; };
#define S_IFMT  0170000
#define S_IFDIR 0040000
#define S_IFREG 0100000
#define S_ISDIR(m) (((m)&S_IFMT)==S_IFDIR)
#define S_ISREG(m) (((m)&S_IFMT)==S_IFREG)
int xb_stat(const char *path, struct stat *st);
int xb_mkdir(const char *path);
#define stat(p,s)   xb_stat((p),(s))
#define lstat(p,s)  xb_stat((p),(s))
#define mkdir(p,m)  xb_mkdir((p))
#endif
