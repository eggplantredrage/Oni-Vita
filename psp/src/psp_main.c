/* Program entry for the PSP build. */
#include "psp_main.h"
#include "psp_gl.h"
#include "psp_raw.h"
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <psppower.h>
#include <pspctrl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#undef getenv
#undef fopen
#include <unistd.h>

PSP_MODULE_INFO("Oni", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_MAIN_THREAD_STACK_SIZE_KB(512);
PSP_HEAP_SIZE_KB(-1024);          /* all but what threads and the system need */

extern int ONrXbox_GameMain(int argc, char *argv[]);

static SceUID log_file = -1;
static volatile int quitting;
static int text_mode = 1;

int psp_quitting(void) { return quitting; }

void xb_log(const char *fmt, ...)
{
	char line[512];
	va_list ap;
	int n;
	va_start(ap, fmt);
	n = vsnprintf(line, sizeof(line) - 2, fmt, ap);
	va_end(ap);
	if (n < 0) return;
	if (n > (int)sizeof(line) - 3) n = sizeof(line) - 3;
	while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) n--;
	line[n++] = '\n';
	line[n] = 0;
	if (text_mode && psp_gl_stats.frames == 0) pspDebugScreenPrintf("%s", line);
	sceIoWrite(1, line, n);
	if (log_file < 0) log_file = sceIoOpen("psp_log.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
	if (log_file >= 0) sceIoWrite(log_file, line, n);
}
void psp_log_close(void) { if (log_file >= 0) sceIoClose(log_file); log_file = -1; }

void xb_log_memory(const char *when)
{
	struct mallinfo m = mallinfo();
	xb_log("[mem] %s: %u KB used, %u KB free in %u KB of heap", when, (unsigned)m.uordblks / 1024, (unsigned)m.fordblks / 1024, (unsigned)m.arena / 1024);
}

/* ------------------------------------------------------------ environment
   The engine has a number of ONI_* switches. Here they are lines like
   ONI_AUTOSTART=1 in oni_psp.cfg. */
char *psp_getenv(const char *name)
{
	static char text[2048];
	static int loaded;
	size_t len = strlen(name);
	char *p;
	if (!loaded) {
		SceUID f = sceIoOpen("oni_psp.cfg", PSP_O_RDONLY, 0777);
		loaded = 1;
		if (f >= 0) {
			int n = sceIoRead(f, text, sizeof(text) - 2), i;
			sceIoClose(f);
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

FILE *psp_fopen(const char *path, const char *mode)
{
	FILE *f = fopen(path, mode);
	if (f) setvbuf(f, NULL, _IOFBF, 8 * 1024);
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

/* ------------------------------------------------------------- the console */
static int on_exit_callback(int a, int b, void *c)
{
	(void)a; (void)b; (void)c;
	quitting = 1;
	psp_log_close();
	sceKernelExitGame();
	return 0;
}
static int callback_thread(SceSize n, void *p)
{
	(void)n; (void)p;
	sceKernelRegisterExitCallback(sceKernelCreateCallback("exit", on_exit_callback, NULL));
	sceKernelSleepThreadCB();
	return 0;
}

/* once a frame */
void psp_frame_done(void)
{
	static uint32_t then, frames, triangles, draws, waited, reads;
	uint32_t now = sceKernelGetSystemTimeLow();
	if (now - then < 10 * 1000 * 1000) return;
	if (then) {
		struct mallinfo m = mallinfo();
		float s = (now - then) / 1000000.0f;
		uint32_t f = psp_gl_stats.frames - frames;
		xb_log("[perf] %.1f fps, %u triangles in %u draws, %.1f ms waiting for graphics; %u KB used of %u, textures %u, tables %u, animations %u, %u reads",
			f / s, f ? (unsigned)((psp_gl_stats.triangles - triangles) / f) : 0, f ? (unsigned)((psp_gl_stats.draws - draws) / f) : 0,
			f ? (psp_gl_stats.waited_us - waited) / 1000.0f / f : 0, (unsigned)m.uordblks / 1024, (unsigned)m.arena / 1024,
			(unsigned)psp_gl_stats.texture_bytes / 1024, (unsigned)psp_raw_stats.kept / 1024, (unsigned)psp_raw_stats.animations / 1024, (unsigned)(psp_raw_stats.reads - reads));
	}
	then = now;
	frames = psp_gl_stats.frames;
	triangles = psp_gl_stats.triangles;
	draws = psp_gl_stats.draws;
	waited = psp_gl_stats.waited_us;
	reads = psp_raw_stats.reads;
}

int main(int argc, char *argv[])
{
	static char *args[] = { "oni", NULL };
	SceUID t;
	void *test;
	(void)argc; (void)argv;

	pspDebugScreenInit();
	scePowerSetClockFrequency(333, 333, 166);
	t = sceKernelCreateThread("callbacks", callback_thread, 0x11, 0x1000, PSP_THREAD_ATTR_USER, NULL);
	if (t >= 0) sceKernelStartThread(t, 0, NULL);
	/* errors in a calculation give a strange number, as on a PC, not a crash */
	__asm__ volatile ("ctc1 $0, $31");

	xb_log("Oni for PSP");
	xb_log("[mem] %u KB free outside the heap", (unsigned)sceKernelTotalFreeMemSize() / 1024);
#ifdef PSP_HOLD_BACK
	/* for testing: act as if there were so many KB less */
	test = malloc(PSP_HOLD_BACK * 1024);
	xb_log("holding back %u KB at %08x", PSP_HOLD_BACK, (unsigned)test);
#endif
	test = malloc(38 * 1024 * 1024);
	if (!test) {
		xb_log("This PSP does not have enough memory free. Oni needs a PSP-2000, 3000,");
		xb_log("Go or Street, and custom firmware that lets homebrew use the extra memory.");
	} else {
		free(test);
		ONrXbox_GameMain(1, args);
	}
	if (psp_gl_stats.frames == 0) {
		xb_log("Oni could not start. The reason should be above. The folder GameDataFolder");
		xb_log("(from a PC copy of Oni) has to be next to EBOOT.PBP.");
		sceKernelDelayThread(20 * 1000 * 1000);
	}
	psp_log_close();
	sceKernelExitGame();
	return 0;
}
