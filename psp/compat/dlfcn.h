#ifndef XB_DLFCN_H
#define XB_DLFCN_H
/* No dynamic symbol lookup on Xbox; only used for trace logging. */
typedef struct { const char *dli_fname; void *dli_fbase; const char *dli_sname; void *dli_saddr; } Dl_info;
static inline int dladdr(const void *a, Dl_info *i) { (void)a; i->dli_fname=i->dli_sname=0; i->dli_fbase=i->dli_saddr=0; return 0; }
#endif
