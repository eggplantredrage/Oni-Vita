/* The bits of POSIX and stdio that the engine expects. */
#include "xbox_compat.h"
#undef fopen
#undef remove
#undef rename
#undef getenv
#include <windows.h>
#include <xboxkrnl/xboxkrnl.h>
#include <hal/debug.h>
#include <sys/stat.h>
#include <sys/timeb.h>
#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include "xb_main.h"

/* ------------------------------------------------------------------- log */
static HANDLE log_file = INVALID_HANDLE_VALUE;
static bool gl_running = false;

void xb_gl_started(void) { gl_running = true; }
void xb_text_visible(void) { gl_running = false; }

void xb_log(const char *fmt, ...)
{
	char line[512];
	va_list ap;
	int n;
	DWORD wrote;
	va_start(ap, fmt);
	n = vsnprintf(line, sizeof(line) - 2, fmt, ap);
	va_end(ap);
	if (n < 0) return;
	if (n > (int)sizeof(line) - 3) n = sizeof(line) - 3;
	while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) n--;
	line[n] = 0;

	DbgPrint("%s\n", line);
	if (!gl_running) debugPrint("%s\n", line);

	if (log_file == INVALID_HANDLE_VALUE)
		log_file = CreateFileA(XB_LOG_PATH, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (log_file != INVALID_HANDLE_VALUE) {
		line[n++] = '\r'; line[n++] = '\n';
		WriteFile(log_file, line, n, &wrote, NULL);
	}
}

void xb_log_close(void)
{
	if (log_file != INVALID_HANDLE_VALUE) { CloseHandle(log_file); log_file = INVALID_HANDLE_VALUE; }
}

void xb_log_memory(const char *when)
{
	MM_STATISTICS s;
	s.Length = sizeof(s);
	if (NT_SUCCESS(MmQueryStatistics(&s)))
		xb_log("[mem] %s: %u KB free of %u KB", when, (unsigned)s.AvailablePages * 4, (unsigned)s.TotalPhysicalPages * 4);
}

/* ----------------------------------------------------------------- files */
static bool exists(const char *p) { return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES; }

/* Files that the game saved win over the ones it shipped with. */
static bool find_for_read(const char *path, char *out, unsigned n)
{
	if (strchr(path, '/') == NULL || strncmp(path, "./", 2) == 0) {
		xb_make_path(path, 1, out, n);
		if (exists(out)) return true;
	}
	xb_make_path(path, 0, out, n);
	return exists(out);
}

FILE *xb_fopen(const char *path, const char *mode)
{
	char real[MAX_PATH];
	FILE *f;
	if (mode[0] == 'r') {
		if (!find_for_read(path, real, sizeof(real))) { errno = ENOENT; return NULL; }
	} else {
		xb_make_path(path, 1, real, sizeof(real));
	}
	f = fopen(real, mode);
	if (f) setvbuf(f, NULL, _IOFBF, 16 * 1024); /* the default is only 1 KB */
	return f;
}

int xb_remove(const char *path)
{
	char real[MAX_PATH];
	xb_make_path(path, 1, real, sizeof(real));
	return DeleteFileA(real) ? 0 : -1;
}

int xb_rename(const char *from, const char *to)
{
	char a[MAX_PATH], b[MAX_PATH];
	xb_make_path(from, 1, a, sizeof(a));
	xb_make_path(to, 1, b, sizeof(b));
	return MoveFileA(a, b) ? 0 : -1;
}

int xb_resolve_existing(const char *path, char *out, unsigned n) { return find_for_read(path, out, n); }

int xb_file_length(FILE *f, uint32_t *out)
{
	long pos = ftell(f), end;
	if (pos < 0 || fseek(f, 0, SEEK_END) != 0) return 0;
	end = ftell(f);
	if (fseek(f, pos, SEEK_SET) != 0 || end < 0) return 0;
	*out = (uint32_t)end;
	return 1;
}

int xb_stat(const char *path, struct stat *st)
{
	char real[MAX_PATH];
	WIN32_FIND_DATAA fd;
	HANDLE h;
	DWORD attr;
	memset(st, 0, sizeof(*st));
	if (!find_for_read(path, real, sizeof(real))) { errno = ENOENT; return -1; }
	attr = GetFileAttributesA(real);
	if (attr & FILE_ATTRIBUTE_DIRECTORY) { st->st_mode = S_IFDIR | 0755; return 0; }
	st->st_mode = S_IFREG | 0644;
	h = FindFirstFileA(real, &fd);
	if (h != INVALID_HANDLE_VALUE) { st->st_size = fd.nFileSizeLow; FindClose(h); }
	return 0;
}

int xb_mkdir(const char *path)
{
	char real[MAX_PATH];
	xb_make_path(path, 1, real, sizeof(real));
	if (CreateDirectoryA(real, NULL)) return 0;
	errno = exists(real) ? EEXIST : EACCES;
	return -1;
}

int access(const char *path, int mode)
{
	char real[MAX_PATH];
	(void)mode;
	if (find_for_read(path, real, sizeof(real))) return 0;
	errno = ENOENT;
	return -1;
}

int rmdir(const char *path)
{
	char real[MAX_PATH];
	xb_make_path(path, 1, real, sizeof(real));
	return RemoveDirectoryA(real) ? 0 : -1;
}

struct XbDir { HANDLE h; WIN32_FIND_DATAA fd; bool have; struct dirent ent; };

DIR *opendir(const char *path)
{
	char real[MAX_PATH + 4];
	DIR *d;
	if (!find_for_read(path, real, MAX_PATH)) { errno = ENOENT; return NULL; }
	if (real[strlen(real) - 1] != '\\') strcat(real, "\\");
	strcat(real, "*");
	d = calloc(1, sizeof(*d));
	if (!d) { errno = ENOMEM; return NULL; }
	d->h = FindFirstFileA(real, &d->fd);
	d->have = d->h != INVALID_HANDLE_VALUE;
	errno = 0;
	return d;
}

struct dirent *readdir(DIR *d)
{
	if (!d || !d->have) return NULL;
	strncpy(d->ent.d_name, d->fd.cFileName, sizeof(d->ent.d_name) - 1);
	d->ent.d_type = (d->fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? DT_DIR : DT_REG;
	d->have = FindNextFileA(d->h, &d->fd);
	errno = 0; /* the engine treats a leftover errno as a failure */
	return &d->ent;
}

int closedir(DIR *d)
{
	if (!d) return -1;
	if (d->h != INVALID_HANDLE_VALUE) FindClose(d->h);
	free(d);
	return 0;
}

int ftime(struct timeb *tp)
{
	LARGE_INTEGER t;
	KeQuerySystemTime(&t);
	memset(tp, 0, sizeof(*tp));
	tp->time = (time_t)(t.QuadPart / 10000000 - 11644473600LL);
	tp->millitm = (unsigned short)((t.QuadPart / 10000) % 1000);
	return 0;
}

/* ------------------------------------------------------------ environment
   The engine has a number of ONI_* environment switches. Here they come from
   lines like ONI_DIAG_VERBOSE=1 in oni_xbox.cfg, next to default.xbe or in the
   save folder. */
char *xb_getenv(const char *name)
{
	static char text[2048];
	static bool loaded = false;
	size_t len = strlen(name);
	char *p;
	if (!loaded) {
		FILE *f = xb_fopen("oni_xbox.cfg", "r");
		loaded = true;
		if (f) {
			size_t n = fread(text, 1, sizeof(text) - 2, f), i;
			fclose(f);
			/* separate the lines by NULs; the list ends with an empty string */
			for (i = 0; i < n; i++) if (text[i] == '\r' || text[i] == '\n') text[i] = 0;
			p = text;
			for (i = 0; i < n; ) {
				size_t l = strlen(text + i);
				if (l) { memmove(p, text + i, l + 1); p += l + 1; }
				i += l + 1;
			}
			*p = 0;
		}
	}
	for (p = text; *p; p += strlen(p) + 1)
		if (strncmp(p, name, len) == 0 && p[len] == '=') return p + len + 1;
	return NULL;
}
