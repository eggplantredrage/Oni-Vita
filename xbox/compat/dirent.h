#ifndef XB_DIRENT_H
#define XB_DIRENT_H
#define DT_DIR 4
#define DT_REG 8
struct dirent { unsigned char d_type; char d_name[256]; };
typedef struct XbDir DIR;
DIR *opendir(const char *path);
struct dirent *readdir(DIR *d);
int closedir(DIR *d);
#endif
