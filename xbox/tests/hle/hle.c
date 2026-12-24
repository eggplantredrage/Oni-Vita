/* Runs the Xbox executable on a minimal imitation of the Xbox kernel, as a
   32-bit Linux process. It covers startup, files, threads, memory and page
   faults. There is no GPU, sound or USB: device registers are plain memory,
   and the stubs in this folder stand in for them. */
#define _GNU_SOURCE
#include <asm/ldt.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <ucontext.h>
#include <unistd.h>

#define K  __attribute__((stdcall, force_align_arg_pointer))
#define F  __attribute__((fastcall, force_align_arg_pointer))
#define LOG(...) do { fprintf(stderr, __VA_ARGS__); fflush(stderr); } while (0)
typedef uint32_t U; typedef uint16_t W; typedef uint8_t B;
typedef struct { W len, max; char *buf; } STR;
typedef struct { void *root; STR *name; U attr; } OA;
typedef struct { U status, info; } IOSB;
#define ST_NOTFOUND 0xC0000034

static const char *root;
static int trace;

/* --------------------------------------------------------------- handles */
enum { H_FILE = 1, H_EVENT, H_SEM, H_THREAD, H_LINK, H_MUTANT };
typedef struct { int type, fd, manual, set, count; pthread_mutex_t m; pthread_cond_t c; pthread_t owner; DIR *dir; char path[512]; } Obj;
static Obj *obj(int type) { Obj *o = calloc(1, sizeof *o); o->type = type; o->fd = -1; pthread_mutex_init(&o->m, 0); pthread_cond_init(&o->c, 0); return o; }

/* ----------------------------------------------------------------- files */
static char links[8][2][128]; static int nlinks;
static void host_path(const OA *o, char *out)
{
	char p[300], q[300]; int i; size_t n = o->name->len;
	if (o->root) { strcpy(p, "\\??\\"); memcpy(p + 4, o->name->buf, n); n += 4; } else memcpy(p, o->name->buf, n);
	p[n] = 0;
	for (i = 0; i < nlinks; i++) { size_t l = strlen(links[i][0]); if (!strncasecmp(p, links[i][0], l)) { char *r = p + l; while (*r == '\\') r++; snprintf(q, sizeof q, "%s%s", links[i][1], r); strcpy(p, q); break; } }
	if (!strncasecmp(p, "\\Device\\CdRom0\\", 15)) sprintf(out, "%s/D/%s", root, p + 15);
	else if (!strncasecmp(p, "\\Device\\Harddisk0\\Partition1\\", 29)) sprintf(out, "%s/E/%s", root, p + 29);
	else sprintf(out, "/nonexistent%s", p);
	for (; *out; out++) if (*out == '\\') *out = '/';
	while (out[-1] == '/') *--out = 0;
}
static U K k_CreateFile(Obj **h, U access, OA *oa, IOSB *io, void *sz, U fa, U share, U disp, U opt)
{
	char p[600]; struct stat st; int fl = 0, ex; Obj *o;
	host_path(oa, p); ex = stat(p, &st) == 0;
	*h = NULL;
	if (opt & 1) { /* directory */
		if (!ex && disp != 1) mkdir(p, 0755); else if (!ex) return ST_NOTFOUND;
		else if (disp == 2) return 0xC0000035;
	} else {
		if ((disp == 1 || disp == 4) && !ex) { if (trace) LOG("  [open] %s: not found\n", p); return ST_NOTFOUND; }
		if (disp == 2 && ex) return 0xC0000035;
		if (ex && S_ISDIR(st.st_mode) && (opt & 0x40)) return 0xC00000BA;
		if (disp != 1) fl |= O_CREAT;
		if (disp == 0 || disp == 4 || disp == 5) fl |= O_TRUNC;
		fl |= (access & 0x40000000 || access & 0x10000 || access & 2) ? O_RDWR : O_RDONLY;
	}
	o = obj(H_FILE); strcpy(o->path, p);
	o->fd = (opt & 1) || (ex && S_ISDIR(st.st_mode)) ? open(p, O_RDONLY | O_DIRECTORY) : open(p, fl, 0644);
	if (trace) LOG("  [open] %s access %08x disp %u: %s\n", p, access, disp, o->fd < 0 ? strerror(errno) : "ok");
	if (o->fd < 0) { free(o); return 0xC0000022; }
	if (io) io->status = 0, io->info = 1;
	*h = o; return 0;
}
static U K k_OpenFile(Obj **h, U a, OA *oa, IOSB *io, U sh, U opt) { return k_CreateFile(h, a, oa, io, 0, 0, sh, 1, opt); }
static U K k_ReadFile(Obj *o, void *e, void *ar, void *ac, IOSB *io, void *b, U n, int64_t *pos)
{
	ssize_t r = pos ? pread(o->fd, b, n, *pos) : read(o->fd, b, n);
	if (r < 0) { LOG("  [read] %s: %s\n", o->path, strerror(errno)); return 0xC0000005; }
	io->info = r; return io->status = (r == 0 && n) ? 0xC0000011 : 0;
}
static U K k_WriteFile(Obj *o, void *e, void *ar, void *ac, IOSB *io, void *b, U n, int64_t *pos) { if (!o || o == (void *)-1 || (U)o == 0xFFFFFFFE) { if (io) io->info = 0; return 0xC0000008; } ssize_t r = pos ? pwrite(o->fd, b, n, *pos) : write(o->fd, b, n); io->info = r < 0 ? 0 : r; return io->status = r < 0 ? 0xC0000022 : 0; }
static U K k_QueryInfo(Obj *o, IOSB *io, void *b, U n, U cls)
{
	struct stat st; fstat(o->fd, &st); memset(b, 0, n);
	if (cls == 14) *(int64_t *)b = lseek(o->fd, 0, SEEK_CUR);
	else if (cls == 5) { ((int64_t *)b)[0] = ((int64_t *)b)[1] = st.st_size; ((U *)b)[4] = 1; ((B *)b)[21] = S_ISDIR(st.st_mode); }
	else if (cls == 34) { ((int64_t *)b)[5] = st.st_size; ((U *)b)[12] = S_ISDIR(st.st_mode) ? 16 : 128; }
	else { LOG("query class %u\n", cls); return 0xC0000003; }
	return 0;
}
static U K k_SetInfo(Obj *o, IOSB *io, void *b, U n, U cls)
{
	if (cls == 14) lseek(o->fd, *(int64_t *)b, SEEK_SET);
	else if (cls == 20 || cls == 19) return ftruncate(o->fd, *(int64_t *)b) ? 0xC0000022 : 0;
	else if (cls == 13) { if (*(B *)b && remove(o->path)) return 0xC0000022; }
	else if (cls == 10) { struct { B rep; void *r; STR s; } *ri = b; OA a = { 0, &ri->s, 0 }; char p[600]; host_path(&a, p); return rename(o->path, p) ? 0xC0000022 : 0; }
	else if (cls != 4) { LOG("set class %u\n", cls); return 0xC0000003; }
	return 0;
}
typedef struct { int64_t t[4], alloc, eof; U attr, res; } NETOPEN;
static U K k_QueryFullAttr(OA *oa, NETOPEN *i) { char p[600]; struct stat st; host_path(oa, p); if (stat(p, &st)) return ST_NOTFOUND; memset(i, 0, sizeof *i); i->eof = st.st_size; i->attr = S_ISDIR(st.st_mode) ? 16 : 128; return 0; }
typedef struct { U next, idx; int64_t t[4], eof, alloc; U attr, nlen; char name[1]; } DIRINFO;
static U K k_QueryDir(Obj *o, void *e, void *a, void *c, IOSB *io, DIRINFO *d, U len, U cls, STR *mask, U restart)
{
	struct dirent *de; struct stat st; char p[1024];
	if (!o->dir) o->dir = opendir(o->path);
	do de = readdir(o->dir); while (de && de->d_name[0] == '.');
	if (!de) return 0x80000006;
	snprintf(p, sizeof p, "%s/%s", o->path, de->d_name); stat(p, &st);
	memset(d, 0, sizeof *d); d->eof = st.st_size; d->attr = S_ISDIR(st.st_mode) ? 16 : 128; d->nlen = strlen(de->d_name); memcpy(d->name, de->d_name, d->nlen); return 0;
}
static U K k_Close(Obj *o) { if (o->type == H_FILE) { if (o->dir) closedir(o->dir); close(o->fd); free(o); } return 0; }
static U K k_LinkCreate(STR *a, STR *b) { memcpy(links[nlinks][0], a->buf, a->len); memcpy(links[nlinks][1], b->buf, b->len); LOG("  [link] %s = %s\n", links[nlinks][0], links[nlinks][1]); nlinks++; return 0; }
static U K k_LinkOpen(Obj **h, OA *oa) { int i; for (i = 0; i < nlinks; i++) if (!strncasecmp(oa->name->buf, links[i][0], oa->name->len)) { *h = obj(H_LINK); return 0; } return ST_NOTFOUND; }

/* ---------------------------------------------------------------- memory */
/* A retail console: 64 MB in all. RAM_KB is what the log of a real Xbox shows as
   free when the game starts. */
#define RAM_KB 59724
static struct { char *p; U n; } regions[2048];
static B pages[1 << 20]; /* 1 = committed */
static long used_pages, used_max; static pthread_mutex_t vm = PTHREAD_MUTEX_INITIALIZER;
static int take(long n) { if ((used_pages + n) * 4 > RAM_KB) { LOG("  [memory] out of memory: %ld KB used, %ld KB more wanted\n", used_pages * 4, n * 4); return 0; } used_pages += n; if (used_pages > used_max) used_max = used_pages; return 1; }
static long count(U a, U n, int set) { long c = 0; U p; for (p = a >> 12; p < (a + n + 4095) >> 12; p++) { if (pages[p] != set) c++; } return c; }
static void mark(U a, U n, int set) { memset(pages + (a >> 12), set, ((a + n + 4095) >> 12) - (a >> 12)); }
static int prot_of(U p) { return p & 1 ? PROT_NONE : p & 2 ? PROT_READ : PROT_READ | PROT_WRITE; }
static U K k_AllocVM(char **b, U z, U *n, U type, U prot)
{
	U sz = (*n + ((U)*b & 4095) + 4095) & ~4095u, r = 0; int i;
	pthread_mutex_lock(&vm);
	if (type & 0x2000 || !*b) {
		char *p = mmap(NULL, sz + 65536, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
		if (p == MAP_FAILED) { r = 0xC0000017; goto done; }
		p = (char *)(((U)p + 65535) & ~65535u);
		for (i = 0; regions[i].p; i++) if (i == 2046) { LOG("too many regions\n"); _exit(5); }
		regions[i].p = p; regions[i].n = sz; *b = p;
	} else *b = (char *)((U)*b & ~4095u);
	if (type & 0x1000) { if (!take(count((U)*b, sz, 1))) r = 0xC0000017; else { mark((U)*b, sz, 1); mprotect(*b, sz, prot_of(prot)); } }
	*n = sz;
done:
	pthread_mutex_unlock(&vm); return r;
}
static U K k_FreeVM(char **b, U *n, U type)
{
	int i; U r = 0;
	pthread_mutex_lock(&vm);
	if (type & 0x8000) { for (i = 0; i < 2047; i++) if (regions[i].p == *b) { used_pages -= count((U)*b, regions[i].n, 0); mark((U)*b, regions[i].n, 0); munmap(*b, regions[i].n); regions[i].p = 0; break; } if (i == 2047) { LOG("bad free %p\n", *b); r = 0xC0000045; } }
	else { used_pages -= count((U)*b, *n, 0); mark((U)*b, *n, 0); madvise(*b, *n, MADV_DONTNEED); mprotect(*b, *n, PROT_NONE); }
	pthread_mutex_unlock(&vm); return r;
}
static U K k_QueryVM(char *a, U *i) /* MEMORY_BASIC_INFORMATION */
{
	int k; U p = (U)a & ~4095u, e, st;
	pthread_mutex_lock(&vm); memset(i, 0, 28); i[0] = p; i[4] = 0x10000; i[5] = 1; i[3] = 4096;
	for (k = 0; k < 2047; k++) if (regions[k].p && p - (U)regions[k].p < regions[k].n) {
		e = (U)regions[k].p + regions[k].n; st = pages[p >> 12]; i[1] = (U)regions[k].p; i[2] = 4; i[4] = st ? 0x1000 : 0x2000; i[5] = st ? 4 : 0; i[6] = 0x20000;
		for (i[3] = 0; p < e && pages[p >> 12] == st; p += 4096) i[3] += 4096;
		break; }
	pthread_mutex_unlock(&vm); return 0;
}
static U K k_ProtVM(char **b, U *n, U prot, U *old) { *old = 4; return mprotect((char *)((U)*b & ~4095u), (*n + 4095) & ~4095u, prot_of(prot)) ? 0xC0000045 : 0; }
static W phys[16384]; /* length of the block that starts at a page; 0xFFFF inside one */
static void *K k_Contig(U n, U lo, U hi, U al, U p)
{
	U need = (n + 4095) >> 12, a, i, step = al > 4096 ? al >> 12 : 1; void *r = 0;
	pthread_mutex_lock(&vm);
	for (a = 256; a + need <= 16384; a = (a + step) & ~(step - 1)) { for (i = 0; i < need && !phys[a + i]; i++) {} if (i == need) break; a += i; }
	if (a + need <= 16384 && take(need)) { for (i = 0; i < need; i++) phys[a + i] = 0xFFFF; phys[a] = need; r = (void *)(0x80000000u + (a << 12)); }
	pthread_mutex_unlock(&vm); return r;
}
static void *K k_Contig1(U n) { return k_Contig(n, 0, 0, 0, 0); }
static void K k_ContigFree(void *p) { U a = ((U)p & 0x03FFFFFF) >> 12, i, n; pthread_mutex_lock(&vm); n = phys[a]; if (!n || n == 0xFFFF) LOG("bad contiguous free %p\n", p); else { for (i = 0; i < n; i++) phys[a + i] = 0; used_pages -= n; } pthread_mutex_unlock(&vm); }
static U K k_Phys(void *p) { return (U)p & 0x0FFFFFFF; }
static B K k_Valid(void *p) { unsigned char v; return mincore((void *)((U)p & ~4095u), 1, &v) == 0; }
static U K k_Stats(U *s) { s[1] = 16384; s[2] = RAM_KB / 4 - used_pages; return 0; }

/* --------------------------------------------------- threads, exceptions */
typedef struct Seh { struct Seh *prev; int (*handler)(void *, void *, void *, void *); } Seh;
typedef struct { U tls; void (K *sys)(void *, void *); void *start, *ctx; Obj *self; } TS;
static __thread char *kthread;
static __thread Obj *self;

static void set_fs(void *teb)
{
	struct user_desc d; memset(&d, 0, sizeof d);
	static int entry = 13; /* threads inherit the slots of their parent, so always use the same one */
	d.entry_number = entry; d.base_addr = (U)teb; d.limit = 0xFFFFF; d.seg_32bit = 1; d.limit_in_pages = 1; d.useable = 1;
	if (syscall(SYS_set_thread_area, &d)) { perror("set_thread_area"); exit(1); }
	entry = d.entry_number;
	__asm__ volatile("movw %w0,%%fs" : : "q"(entry * 8 + 3));
}
static void __attribute__((noinline)) run_on(char *sp, TS *t) { __asm__ volatile("movl %0,%%esp\n\tpushl %1\n\tpushl %2\n\tcall *%3" :: "r"(sp), "r"(t->ctx), "r"(t->start), "r"(t->sys)); }
static void *thread_main(void *a)
{
	TS *t = a; U n = 1 << 20; char *st = mmap(0, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0), *top = st + n - 4096;
	U *teb = calloc(1, 4096);
	self = t->self; kthread = calloc(1, 0x200); *(void **)(kthread + 0x28) = top - t->tls;
	teb[0] = 0xFFFFFFFF; teb[1] = (U)top; teb[2] = (U)st; set_fs(teb);
	run_on((char *)(((U)top - t->tls - 64) & ~15u), t); return 0;
}
static U K k_Thread(Obj **h, U ext, U stack, U tls, U *id, void *start, void *ctx, U susp, U dbg, void *sys)
{ TS *t = calloc(1, sizeof *t); pthread_t p; t->tls = tls; t->sys = sys; t->start = start; t->ctx = ctx; LOG("  [thread] stack %u KB\n", stack / 1024); pthread_mutex_lock(&vm); take((stack + 4095) / 4096); pthread_mutex_unlock(&vm); *h = obj(H_THREAD); (*h)->manual = 1; t->self = *h; pthread_create(&p, 0, thread_main, t); if (id) *id = 1; return 0; }
static U K k_EventSet(Obj *o, U *p);
static U K k_ThreadExit(U s) { if (self) k_EventSet(self, 0); for (;;) pause(); }
static void *K k_CurThread(void) { return kthread; }

static long faults;
static void on_segv(int sig, siginfo_t *si, void *ucp)
{
	greg_t *g = ((ucontext_t *)ucp)->uc_mcontext.gregs;
	U rec[20] = { 0 }, ctx[0x100] = { 0 }; Seh *f;
	B *ip = (B *)g[REG_EIP];
	/* games run in ring 0: skip over the privileged instructions they may use */
	if (!si->si_addr) {
		if (ip[0] == 0x0F && ip[1] == 0x32) { g[REG_EAX] = 0x20202020; g[REG_EDX] = 0; g[REG_EIP] += 2; return; } /* rdmsr */
		if (ip[0] == 0x0F && (ip[1] == 0x30 || ip[1] == 0x09)) { g[REG_EIP] += 2; return; } /* wrmsr, wbinvd */
		if (ip[0] == 0xFA || ip[0] == 0xFB || ip[0] == 0xEE || ip[0] == 0xEF) { g[REG_EIP] += 1; return; } /* cli sti out */
		if (ip[0] == 0xEC || ip[0] == 0xED) { g[REG_EAX] = 0; g[REG_EIP] += 1; return; } /* in */
		if (ip[0] == 0x66 && ip[1] == 0xEF) { g[REG_EIP] += 2; return; }
	}
	faults++;
	rec[0] = sig == SIGILL ? 0xC000001D : 0xC0000005; rec[3] = g[REG_EIP]; rec[4] = 2; rec[5] = (g[REG_ERR] & 2) != 0; rec[6] = (U)si->si_addr;
	{ U *c = (U *)((char *)ctx + 4 + 536 - 0); (void)c; }
	/* the general registers follow the FXSAVE area in the Xbox CONTEXT */
	{ extern U ctx_gpr_offset; U *c = (U *)((char *)ctx + ctx_gpr_offset); c[0] = g[REG_EDI]; c[1] = g[REG_ESI]; c[2] = g[REG_EBX]; c[3] = g[REG_EDX]; c[4] = g[REG_ECX]; c[5] = g[REG_EAX]; c[6] = g[REG_EBP]; c[7] = g[REG_EIP]; c[8] = 8; c[9] = g[REG_EFL]; c[10] = g[REG_ESP]; }
	__asm__("movl %%fs:0,%0" : "=r"(f));
	for (; f != (Seh *)0xFFFFFFFF && f; f = f->prev) if (f->handler(rec, f, ctx, 0) == 0) return;
	LOG("UNHANDLED exception at %08x, address %08x\n", rec[3], rec[6]); _exit(4);
}
U ctx_gpr_offset;

static U K k_Wait(Obj *o, U al, int64_t *t)
{
	U r = 0; struct timespec ts; 
	if (t && *t <= 0) { clock_gettime(CLOCK_REALTIME, &ts); ts.tv_sec += -*t / 10000000; ts.tv_nsec += (-*t % 10000000) * 100; if (ts.tv_nsec >= 1000000000) { ts.tv_sec++; ts.tv_nsec -= 1000000000; } }
	pthread_mutex_lock(&o->m);
	while (!(o->type == H_SEM ? o->count > 0 : o->type == H_MUTANT ? (!o->count || pthread_equal(o->owner, pthread_self())) : o->set)) { if (o->type == H_FILE) break; if (t) { if (pthread_cond_timedwait(&o->c, &o->m, &ts) == ETIMEDOUT) { r = 0x102; break; } } else pthread_cond_wait(&o->c, &o->m); }
	if (!r) { if (o->type == H_SEM) o->count--; else if (o->type == H_MUTANT) { o->count++; o->owner = pthread_self(); } else if (!o->manual) o->set = 0; }
	pthread_mutex_unlock(&o->m); return r;
}
static U K k_WaitEx(Obj *o, U mode, U al, int64_t *t) { return k_Wait(o, al, t); }
static U K k_EventCreate(Obj **h, void *oa, U type, U init) { *h = obj(H_EVENT); (*h)->manual = (type & 255) == 0; (*h)->set = init & 255; return 0; }
static U K k_EventSet(Obj *o, U *p) { pthread_mutex_lock(&o->m); o->set = 1; pthread_cond_broadcast(&o->c); pthread_mutex_unlock(&o->m); return 0; }
static U K k_EventClear(Obj *o) { o->set = 0; return 0; }
static U K k_SemCreate(Obj **h, void *oa, U i, U m) { *h = obj(H_SEM); (*h)->count = i; return 0; }
static U K k_SemRel(Obj *o, U n, U *p) { pthread_mutex_lock(&o->m); o->count += n; pthread_cond_broadcast(&o->c); pthread_mutex_unlock(&o->m); return 0; }
static U K k_MutCreate(Obj **h, void *oa, U own) { *h = obj(H_MUTANT); if (own & 255) { (*h)->count = 1; (*h)->owner = pthread_self(); } return 0; }
static U K k_MutRel(Obj *o, U *p) { pthread_mutex_lock(&o->m); o->count--; pthread_cond_broadcast(&o->c); pthread_mutex_unlock(&o->m); return 0; }
static pthread_mutex_t big; /* stands in for every critical section */
static void K k_CsInit(void *c) {} static void K k_CsEnter(void *c) { pthread_mutex_lock(&big); } static void K k_CsLeave(void *c) { pthread_mutex_unlock(&big); } static U K k_CsTry(void *c) { return pthread_mutex_trylock(&big) == 0; }

/* ------------------------------------------------------------------ misc */
static U screen;
static long halts;
static void finish(const char *why)
{
	FILE *f = fopen("screen.raw", "wb"); U fb = *(volatile U *)0xFD600800 & 0x03FFFFFF; if (!fb) fb = screen;
	if (screen) fb = screen; LOG("frame buffer at %08x\n", fb);
	fwrite((void *)(0x80000000u + fb), 1, 640 * 480 * 4, f); fclose(f);
	LOG("END: %s (sound chip halted %ld times, %ld page faults, at most %ld KB of memory used)\n", why, halts, faults, used_max * 4); _exit(0);
}
static U K k_Delay(U mode, U al, int64_t *t) { long ms = -*t / 10000; if (ms > 900) finish("the program went into a long sleep"); usleep(ms * 1000); return 0; }
static void K k_Reboot(U r) { finish("return to the dashboard"); }
static void K k_Time(int64_t *t) { struct timeval tv; gettimeofday(&tv, 0); *t = (tv.tv_sec + 11644473600LL) * 10000000 + tv.tv_usec * 10; }
static void K k_InitStr(STR *s, char *b) { s->buf = b; s->len = b ? strlen(b) : 0; s->max = s->len + 1; }
static U __attribute__((force_align_arg_pointer)) k_DbgPrint(const char *f, ...) { va_list a; va_start(a, f); printf("ONI> "); vprintf(f, a); va_end(a); fflush(stdout); return 0; }
static U K k_Err(U s) { return s == ST_NOTFOUND || s == 0xC000000F ? 2 : s == 0xC0000035 ? 183 : s == 0xC0000011 ? 38 : s == 0x80000006 ? 18 : s == 0xC0000017 ? 8 : s ? 5 : 0; }
static U K k_NV(U idx, U *type, U *v, U n, U *rn) { memset(v, 0, n); if (type) *type = 4; if (rn) *rn = n; if (idx == 0x103) *v = 0x00400100; return 0; }
static void *K k_AvGet(void) { return 0; } static void K k_AvSet(void *a) {}
static void K k_AvSend(void *a, U o, U p, U *r) { if (r) *r = 0x00400101; } /* composite, NTSC, 60 Hz */
static U screen; static U K k_AvMode(void *r, U s, U m, U f, U p, U fb) { screen = fb & 0x03FFFFFF; return 0; }
static void K k_Two(U a, U b) {} static U K k_Three(U a, U b, U c) { return 0; } static U K k_One(U a) { return 0; }
static U K k_AllocSize(void *a) { return 640 * 480 * 4; } static B K k_Irql(void) { return 0; }
static U F k_Inc(U *p) { return __sync_add_and_fetch(p, 1); } static U F k_Dec(U *p) { return __sync_sub_and_fetch(p, 1); } static U F k_Xchg(U *p, U v) { return __sync_lock_test_and_set(p, v); }
static U K k_ObRef(void *h, void *t, void **o) { *o = calloc(1, 0x200); return 0; } static void F k_ObDeref(void *o) {}
static U K k_Prio(void *t, U p) { return 0; } static U K k_Yield(void) { sched_yield(); return 0; }
static U ticks, hw[4], launch; static STR xename = { 26, 27, "\\Device\\CdRom0\\default.xbe" };
static U K k_IntVec(U l, B *irql) { if (irql) *irql = 0; return 0; } static void K k_Pci(U b, U s, U r, void *d, U n, U w) { if (!(w & 255)) memset(d, 0, n); } static void K k_Seven(U a, U b, U c, U d, U e, U f, U g) {}
static void K k_ShaFinal(void *c, U *d) { memset(d, 0x5A, 20); }
static struct { int ord; void *f; } T[] = { {44,k_IntVec},{46,k_Pci},{98,k_One},{100,k_One},{107,k_Three},{109,k_Seven},{119,k_Three},{137,k_One},{335,k_One},{336,k_Three},{337,k_ShaFinal}, {1,k_AvGet},{2,k_AvSend},{3,k_AvMode},{4,k_AvSet},{8,k_DbgPrint},{24,k_NV},{47,k_Two},{49,k_Reboot},{52,k_Dec},{53,k_Inc},{54,k_Xchg},{67,k_LinkCreate},{99,k_Delay},{103,k_Irql},{104,k_CurThread},{128,k_Time},{143,k_Prio},{156,&ticks},{164,&launch},{165,k_Contig1},{166,k_Contig},{171,k_ContigFree},{173,k_Phys},{174,k_Valid},{178,k_Three},{180,k_AllocSize},{181,k_Stats},{184,k_AllocVM},{186,k_EventClear},{187,k_Close},{189,k_EventCreate},{190,k_CreateFile},{192,k_MutCreate},{193,k_SemCreate},{221,k_MutRel},{199,k_FreeVM},{202,k_OpenFile},{203,k_LinkOpen},{204,k_ProtVM},{207,k_QueryDir},{210,k_QueryFullAttr},{211,k_QueryInfo},{217,k_QueryVM},{219,k_ReadFile},{222,k_SemRel},{225,k_EventSet},{226,k_SetInfo},{233,k_Wait},{234,k_WaitEx},{236,k_WriteFile},{238,k_Yield},{246,k_ObRef},{250,k_ObDeref},{255,k_Thread},{258,k_ThreadExit},{259,hw},{277,k_CsEnter},{289,k_InitStr},{291,k_CsInit},{294,k_CsLeave},{301,k_Err},{306,k_CsTry},{322,hw},{326,&xename} };
static void missing(int ord) { LOG("MISSING kernel function %d\n", ord); _exit(3); }
static void *thunk(int ord) { B *c = mmap(0, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); c[0] = 0x68; *(int *)(c + 1) = ord; c[5] = 0xB8; *(void **)(c + 6) = missing; c[10] = 0xFF; c[11] = 0xD0; return c; }
static void fixed(U at, U n, int fd) { if (mmap((void *)at, n, PROT_READ | PROT_WRITE | PROT_EXEC, (fd < 0 ? MAP_PRIVATE | MAP_ANONYMOUS : MAP_SHARED) | MAP_FIXED_NOREPLACE, fd, 0) != (void *)at) { LOG("cannot map %08x: %s\n", at, strerror(errno)); exit(1); } }

/* The sound chip: two outputs that play 32 descriptors at 48 kHz and stop after
   the last valid one. What the analog one plays goes to sound.raw. */
static void *ac97(void *a)
{
	volatile B *r = (B *)0xFEC00000; int k, on[2] = { 0, 0 }; double t0 = 0, done = 0; struct timespec t; FILE *f = fopen("sound.raw", "wb"); static char quiet[4096];
	for (;;) {
		*(volatile U *)(r + 0x130) |= 0x100;
		for (k = 0; k < 2; k++) { volatile B *o = r + (k ? 0x170 : 0x110); if (o[11] & 2) { o[4] = o[5] = 0; o[6] = 1; o[11] = 0; on[k] = 0; } if ((o[11] & 1) && !on[k]) { on[k] = 1; o[6] = 0; if (!k) LOG("  [chip] starts at %.2f s\n", done); } if (!(o[11] & 1)) on[k] = 0; }
		clock_gettime(CLOCK_MONOTONIC, &t); if (!t0) t0 = t.tv_sec + t.tv_nsec * 1e-9;
		while (done + 256 / 48000. < t.tv_sec + t.tv_nsec * 1e-9 - t0) {
			done += 256 / 48000.;
			for (k = 0; k < 2; k++) { volatile B *o = r + (k ? 0x170 : 0x110); if (on[k] && !(o[6] & 1)) {
				U *d = (U *)(0x80000000u + *(volatile U *)o + (o[4] & 31) * 8); if (!k && f) fwrite((void *)(0x80000000u + d[0]), 2, d[1] & 0xFFFF, f);
				if (o[4] == o[5]) { o[6] = 1; if (!k) { halts++; LOG("  [chip] stops at %.2f s\n", done); } } else o[4] = (o[4] + 1) & 31; }
				else if (!k && f) fwrite(quiet, 1, 1024, f); }
		}
		usleep(1000);
	}
}
static void *ticker(void *a) { struct timespec t; for (;;) { clock_gettime(CLOCK_MONOTONIC, &t); ticks = t.tv_sec * 1000u + t.tv_nsec / 1000000; usleep(500); } return 0; }
int main(int argc, char **argv)
{
	struct stat st; int fd = open(argv[1], O_RDONLY), i, mem; B *img; U pe, base, n; struct sigaction sa; pthread_mutexattr_t ma;
	if (argc < 3 || fd < 0) { LOG("usage: hle main.exe folder-with-D-and-E\n"); return 1; }
	root = argv[2]; trace = getenv("HLE_TRACE") != 0; ctx_gpr_offset = 4 + CTX_FLOAT_SIZE;
	pthread_mutexattr_init(&ma); pthread_mutexattr_settype(&ma, PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(&big, &ma);
	fstat(fd, &st); img = mmap(0, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
	pe = *(U *)(img + 0x3C); base = *(U *)(img + pe + 0x34); n = *(U *)(img + pe + 0x50);
	fixed(base, n, -1); memcpy((void *)base, img, 0x400);
	if (base != 0x10000) fixed(0x10000, 0x1000, -1);
	{ U nsec = *(W *)(img + pe + 6), so = pe + 24 + *(W *)(img + pe + 20); for (i = 0; i < (int)nsec; i++, so += 40) { U vs = *(U *)(img + so + 8), va = *(U *)(img + so + 12), rs = *(U *)(img + so + 16), ro = *(U *)(img + so + 20); memcpy((void *)(base + va), img + ro, rs < vs ? rs : vs); } }
	mem = memfd_create("ram", 0); ftruncate(mem, 64 << 20); fixed(0x80000000, 64 << 20, mem); fixed(0xF0000000, 64 << 20, mem); fixed(0xFD000000, 0x1000000, -1); fixed(0xFEC00000, 0x1000, -1);
	{ U *d = (U *)(base + *(U *)(img + pe + 128)); for (; d[3]; d += 5) { U *p = (U *)(base + d[4]); for (; *p; p++) { int o = *p & 0xFFFF; void *f = 0; for (i = 0; i < (int)(sizeof T / sizeof T[0]); i++) if (T[i].ord == o) f = T[i].f; *p = (U)(f ? f : thunk(o)); } } }
	{ U *x = (U *)0x10000; if (base != 0x10000) x[0x130 / 4] = 65536; }
	memset(&sa, 0, sizeof sa); sa.sa_sigaction = on_segv; sa.sa_flags = SA_SIGINFO | SA_NODEFER; sigaction(SIGSEGV, &sa, 0); sigaction(SIGBUS, &sa, 0); sigaction(SIGILL, &sa, 0);
	{ U *teb = calloc(1, 4096); teb[0] = 0xFFFFFFFF; teb[1] = 0xFFFFF000; set_fs(teb); kthread = calloc(1, 0x200); }
	{ pthread_t t; pthread_create(&t, 0, ticker, 0); pthread_create(&t, 0, ac97, 0); }
	((void (*)(void))(base + *(U *)(img + pe + 40)))();
	{ const char *v = getenv("HLE_SECONDS"); for (i = v ? atoi(v) : 100; i > 0; i--) sleep(1); } finish("timeout"); return 2;
}
