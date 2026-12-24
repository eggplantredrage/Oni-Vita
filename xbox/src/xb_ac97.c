/* Sound output. nxdk's own driver counts finished buffers in an interrupt and
   loses one whenever the game is late with new data; after a few of those the
   sound stops for good. This one keeps a ring of buffers playing all the time
   and reads the position from the hardware, so there is nothing to lose: when
   the game is late there is a short silence, and if the hardware ran to the end
   of the ring it is started again. */
#include "xb_ac97.h"
#include "xb_main.h"
#include <windows.h>
#include <xboxkrnl/xboxkrnl.h>
#include <string.h>

#define BUFS   32                 /* fixed by the hardware */
#define FRAMES 256                /* 5.3 ms each, 171 ms for the ring */
#define AHEAD  14                 /* filled in advance: 75 ms */
#define BYTES  (FRAMES * 4)

typedef struct { uint32_t addr; uint16_t samples, control; } Desc;
typedef struct { Desc desc[BUFS]; int16_t pcm[BUFS][FRAMES * 2]; } Ring;

#define REG8(o)  (*(volatile uint8_t *)(0xFEC00000 + (o)))
#define REG32(o) (*(volatile uint32_t *)(0xFEC00000 + (o)))
/* two outputs play the same ring: 0x110 analog, 0x170 digital */
enum { ANALOG = 0x110, DIGITAL = 0x170, BASE = 0, CURRENT = 4, LAST = 5, STATUS = 6, CONTROL = 11 };

static Ring *ring;
static HANDLE thread;
static volatile int quit;
static CRITICAL_SECTION lock;
static void (*fill_proc)(int16_t *, int);

void xb_ac97_lock(void) { if (thread) EnterCriticalSection(&lock); }
void xb_ac97_unlock(void) { if (thread) LeaveCriticalSection(&lock); }

static void halt(int out)
{
	int i;
	REG8(out + CONTROL) = 0;
	REG8(out + CONTROL) = 2; /* reset; the bit clears itself */
	for (i = 0; i < 20 && (REG8(out + CONTROL) & 2); i++) Sleep(1);
	REG8(out + STATUS) = 0xFF;
}

static void restart(void)
{
	uint32_t phys = MmGetPhysicalAddress(ring->desc);
	halt(ANALOG);
	halt(DIGITAL);
	memset(ring->pcm, 0, sizeof(ring->pcm));
	__asm__ __volatile__("sfence");
	REG32(ANALOG + BASE) = phys;
	REG32(DIGITAL + BASE) = phys;
	REG8(ANALOG + LAST) = REG8(DIGITAL + LAST) = BUFS - 1;
	REG8(ANALOG + CONTROL) = 1;
	REG8(DIGITAL + CONTROL) = 1;
}

static DWORD WINAPI run(void *unused)
{
	static int16_t mix[FRAMES * 2];
	int cur = 0, next = 0, queued = 0, restarts = 0, stopped = 0;
	(void)unused;
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
	restart();
	while (!quit) {
		int now = REG8(ANALOG + CURRENT) & (BUFS - 1);
		/* it stops when nothing was done for a whole turn of the ring */
		if ((REG8(ANALOG + STATUS) & 1) || (REG8(DIGITAL + STATUS) & 1)) stopped++;
		else stopped = 0;
		if (stopped >= 3) {
			if (restarts++ < 5) xb_log("[sound] the output ran dry, starting it again");
			restart();
			now = cur = next = queued = stopped = 0;
		}
		/* silence what was played, in case the ring comes round again */
		for (; cur != now; cur = (cur + 1) % BUFS) {
			memset(ring->pcm[cur], 0, BYTES);
			queued--;
		}
		if (queued < 1) { /* late, or just started: skip ahead of the hardware */
			next = (now + 2) % BUFS;
			queued = 2;
		}
		for (; queued < AHEAD; queued++, next = (next + 1) % BUFS) {
			EnterCriticalSection(&lock);
			fill_proc(mix, FRAMES);
			LeaveCriticalSection(&lock);
			memcpy(ring->pcm[next], mix, BYTES);
		}
		__asm__ __volatile__("sfence");
		/* never let it reach the last one */
		REG8(ANALOG + LAST) = REG8(DIGITAL + LAST) = (now + BUFS - 1) % BUFS;
		Sleep(5);
	}
	halt(ANALOG);
	halt(DIGITAL);
	return 0;
}

int xb_ac97_start(void (*fill)(int16_t *out, int frames))
{
	int i;
	if (thread) return 0;
	ring = MmAllocateContiguousMemoryEx(sizeof(Ring), 0, 0x03FFFFFF, 0, PAGE_READWRITE | PAGE_WRITECOMBINE);
	if (!ring) return -1;
	memset(ring, 0, sizeof(*ring));
	for (i = 0; i < BUFS; i++) {
		ring->desc[i].addr = MmGetPhysicalAddress(ring->pcm[i]);
		ring->desc[i].samples = FRAMES * 2;
	}

	REG32(0x12C) &= ~2; /* cold reset */
	Sleep(1);
	REG32(0x12C) |= 2;
	for (i = 0; i < 1000 && !(REG32(0x130) & 0x100); i++) Sleep(1);
	if (i == 1000) xb_log("[sound] the codec does not answer");
	REG32(0x100) = 0;

	fill_proc = fill;
	quit = 0;
	InitializeCriticalSection(&lock);
	thread = CreateThread(NULL, 64 * 1024, run, NULL, 0, NULL);
	if (!thread) { MmFreeContiguousMemory(ring); ring = NULL; return -1; }
	return 0;
}

void xb_ac97_stop(void)
{
	if (!thread) return;
	quit = 1;
	WaitForSingleObject(thread, INFINITE);
	CloseHandle(thread);
	thread = NULL;
	DeleteCriticalSection(&lock);
	MmFreeContiguousMemory(ring);
	ring = NULL;
}
