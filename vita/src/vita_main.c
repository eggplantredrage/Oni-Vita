/* Program entry for the PS Vita build. */
#include "vita_main.h"
#include "psp_gl.h"
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/clib.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/display.h>
#include <psp2/power.h>
#include <psp2/ctrl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <unistd.h>
#include <sys/stat.h>
#undef getenv
#undef fopen
#include "vita_font.h"

unsigned int sceUserMainThreadStackSize = 1024 * 1024;
/* What is mapped (levels) and what the GPU uses is not in here. */
unsigned int _newlib_heap_size_user = 64 * 1024 * 1024;

#define BUILD "build 5"                  /* so that a log tells which one it is from */

extern int ONrXbox_GameMain(int argc, char *argv[]);

static SceUID log_file = -1;
static char log_path[64] = "ux0:data/Oni/vita_log.txt";
static char recent[2048];                 /* the end of the log, for the screen */

/* After a crash the end of the log is what matters, so it is written out for good
   often, but not after every line: that is slow. */
static uint32_t synced;
static int unsynced;
static void log_sync(uint32_t ms)
{
	uint32_t now = sceKernelGetProcessTimeLow();
	unsynced = 1;
	if (log_file < 0 || now - synced < ms * 1000) return;
	sceIoSyncByFd(log_file, 0);
	synced = now;
	unsynced = 0;
}

void xb_log(const char *fmt, ...)
{
	char line[512];
	va_list ap;
	int n, old;
	uint32_t ms = sceKernelGetProcessTimeLow() / 1000;
	int stamp = snprintf(line, sizeof(line), "%3u.%03u ", (unsigned)ms / 1000, (unsigned)ms % 1000);
	va_start(ap, fmt);
	n = vsnprintf(line + stamp, sizeof(line) - 2 - stamp, fmt, ap);
	va_end(ap);
	if (n < 0) return;
	n += stamp;
	if (n > (int)sizeof(line) - 3) n = sizeof(line) - 3;
	while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) n--;
	line[n++] = '\n';
	line[n] = 0;
	sceClibPrintf("%s", line);
	old = strlen(recent);
	if (old + n >= (int)sizeof(recent)) {
		int drop = old + n - sizeof(recent) + 1;
		memmove(recent, recent + drop, old - drop + 1);
	}
	strcat(recent, line);
	if (log_file < 0) log_file = sceIoOpen(log_path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
	if (log_file >= 0) sceIoWrite(log_file, line, n);
	log_sync(200);
}
void vita_log_close(void) { if (log_file >= 0) sceIoClose(log_file); log_file = -1; }

void xb_log_memory(const char *when)
{
	struct mallinfo m = mallinfo();
	SceKernelFreeMemorySizeInfo f;
	memset(&f, 0, sizeof(f));
	f.size = sizeof(f);
	sceKernelGetFreeMemorySize(&f);
	xb_log("[mem] %s: %u KB of the heap used, %u KB in files, %u KB free outside", when, (unsigned)m.uordblks / 1024,
		(unsigned)vita_mapped_bytes / 1024, (unsigned)f.size_user / 1024);
}

/* ------------------------------------------------------------ environment
   The engine has a number of ONI_* switches. Here they are lines like
   ONI_AUTOSTART=1 in oni_vita.cfg. */
char *vita_getenv(const char *name)
{
	static char text[2048];
	static int loaded;
	size_t len = strlen(name);
	char *p;
	if (!loaded) {
		FILE *f = fopen("oni_vita.cfg", "rb");
		loaded = 1;
		if (f) {
			int n = fread(text, 1, sizeof(text) - 2, f), i;
			fclose(f);
			for (i = 0; i < n; i++) if (text[i] == '\r' || text[i] == '\n') text[i] = 0;
			text[n > 0 ? n : 0] = 0;
			for (i = 0, p = text; i < n; ) {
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

FILE *vita_fopen(const char *path, const char *mode)
{
	uint32_t size;
	const void *data = mode[0] == 'r' && !strchr(mode, '+') ? vita_find_mapped(path, &size) : NULL;
	FILE *f;
	if (data && size && (f = fmemopen((void *)data, size, "rb")) != NULL) {
		setvbuf(f, NULL, _IONBF, 0);
		return f;
	}
	f = fopen(path, mode);
	if (f) setvbuf(f, NULL, _IOFBF, 32 * 1024);
	return f;
}

int xb_file_length(FILE *f, uint32_t *out)
{
	long pos = ftell(f), end;
	if (pos < 0 || fseek(f, 0, SEEK_END) != 0) return 0;
	end = ftell(f);
	if (fseek(f, pos, SEEK_SET) != 0 || end < 0) return 0;
	*out = (uint32_t)end;
	return 1;
}

/* ------------------------------------------------------------- the screen */
void vita_text_screen(const char *text)
{
	SceDisplayFrameBuf fb;
	SceUID id = sceKernelAllocMemBlock("text", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 0x200000, NULL);
	uint32_t *pixels = NULL;
	int x = 20, y = 20, i, j;
	if (id < 0 || sceKernelGetMemBlockBase(id, (void **)&pixels) < 0) return;
	memset(pixels, 0, 960 * 544 * 4);
	for (; *text; text++) {
		unsigned c = (unsigned char)*text;
		if (c == '\n' || x > 960 - 30) { x = 20; y += 21; }
		if (y > 544 - 40) break;
		if (c < 32 || c > 126) continue;
		for (j = 0; j < 20; j++)
			for (i = 0; i < 10; i++)
				if (font[c - 32][j] >> i & 1) pixels[(y + j) * 960 + x + i] = 0xFFFFFFFF;
		x += 10;
	}
	memset(&fb, 0, sizeof(fb));
	fb.size = sizeof(fb);
	fb.base = pixels;
	fb.pitch = 960;
	fb.width = 960;
	fb.height = 544;
	sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
}
/* the end of the log, as many lines as fit under a heading */
static const char *log_end(void)
{
	const char *p = recent + strlen(recent), *start = p;
	int rows = 0;
	while (p > recent) {
		const char *line = p - 1;
		while (line > recent && line[-1] != '\n') line--;
		rows += 1 + (int)(p - line) / 91;
		if (rows > 18) break;
		start = p = line;
	}
	return start;
}

/* If the picture stands still for long, show what the game was doing last. The
   next picture replaces it. */
static int watchdog(SceSize n, void *p)
{
	uint32_t last = 0;
	int still = 0;
	(void)n; (void)p;
	for (;;) {
		sceKernelDelayThread(1000 * 1000);
		if (psp_gl_stats.frames != last) { last = psp_gl_stats.frames; still = 0; }
		else if (++still == 45) {
			static char text[sizeof(recent) + 200];
			snprintf(text, sizeof(text), "Oni (" BUILD ") has been stuck for 45 seconds, after %u pictures. It was doing this:\n\n%s",
				(unsigned)last, log_end());
			xb_log("[stuck] no new picture for 45 seconds, after %u pictures", (unsigned)last);
			sceIoSyncByFd(log_file, 0);
			vita_text_screen(text);
		}
	}
	return 0;
}
static void wait_for_button(void)
{
	SceCtrlData pad;
	int released = 0;
	for (;;) {
		sceCtrlPeekBufferPositive(0, &pad, 1);
		if (!(pad.buttons & 0xFFFF)) released = 1;
		else if (released) return;
		sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
		sceKernelDelayThread(20 * 1000);
	}
}

/* once a frame */
void vita_frame_done(void)
{
	static uint32_t then, frames, triangles, draws, waited;
	uint32_t now = sceKernelGetProcessTimeLow();
	/* the Vita must not dim the screen while somebody plays with the sticks only */
	if (psp_gl_stats.frames % 256 == 0) sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
	if (unsynced) log_sync(500);
	if (now - then < 10 * 1000 * 1000) return;
	if (then) {
		struct mallinfo m = mallinfo();
		float s = (now - then) / 1000000.0f;
		uint32_t f = psp_gl_stats.frames - frames;
		xb_log("[perf] %.1f fps, %u triangles in %u draws, %.1f ms waiting for graphics; heap %u KB, files %u KB, textures %u KB",
			f / s, f ? (unsigned)((psp_gl_stats.triangles - triangles) / f) : 0, f ? (unsigned)((psp_gl_stats.draws - draws) / f) : 0,
			f ? (psp_gl_stats.waited_us - waited) / 1000.0f / f : 0, (unsigned)m.uordblks / 1024,
			(unsigned)vita_mapped_bytes / 1024, (unsigned)psp_gl_stats.texture_bytes / 1024);
	}
	then = now;
	frames = psp_gl_stats.frames;
	triangles = psp_gl_stats.triangles;
	draws = psp_gl_stats.draws;
	waited = psp_gl_stats.waited_us;
}

static const char *find_data(void)
{
	static const char *const places[] = { "ux0:data/Oni", "uma0:data/Oni", "imc0:data/Oni", "ur0:data/Oni" };
	char path[64];
	struct stat st;
	unsigned i;
	for (i = 0; i < sizeof(places) / sizeof(places[0]); i++) {
		snprintf(path, sizeof(path), "%s/GameDataFolder", places[i]);
		if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) return places[i];
	}
	return NULL;
}

int main(int argc, char *argv[])
{
	static char *args[] = { "oni", NULL };
	const char *place = find_data();
	SceUID dog;
	(void)argc; (void)argv;

	scePowerSetArmClockFrequency(444);
	scePowerSetBusClockFrequency(222);
	scePowerSetGpuClockFrequency(222);
	scePowerSetGpuXbarClockFrequency(166);

	if (!place) {
		sceIoMkdir("ux0:data", 0777);
		sceIoMkdir("ux0:data/Oni", 0777);
		vita_text_screen("Oni for PS Vita\n\n"
			"The game's own files are missing.\n\n"
			"Copy the folder GameDataFolder from a PC copy of Oni to\n\n"
			"    ux0:data/Oni/GameDataFolder\n\n"
			"and start Oni again. Press a button to leave.");
		wait_for_button();
		sceKernelExitProcess(0);
	}
	snprintf(log_path, sizeof(log_path), "%s/vita_log.txt", place);
	chdir(place);
	xb_log("Oni for PS Vita, " BUILD ", files in %s", place);
	xb_log_memory("start");
	dog = sceKernelCreateThread("watchdog", watchdog, 0x10000100 - 20, 32 * 1024, 0, 0, NULL);
	if (dog >= 0) sceKernelStartThread(dog, 0, NULL);
	ONrXbox_GameMain(1, args);
	if (psp_gl_stats.frames == 0) {
		static char text[sizeof(recent) + 200];
		snprintf(text, sizeof(text), "Oni could not start. The end of the log, %s:\n(press a button to leave)\n\n%s", log_path,
			log_end());
		vita_text_screen(text);
		wait_for_button();
	}
	vita_log_close();
	sceKernelExitProcess(0);
	return 0;
}
