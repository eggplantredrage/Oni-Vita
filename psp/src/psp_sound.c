/* Replaces BFW_SS2_Platform_OpenAL.c: 32 channels of the software mixer that the
   Xbox version uses, played by a thread. */
#include "BFW.h"
#include "BFW_SoundSystem2.h"
#include "BFW_SS2_Private.h"
#include "BFW_SS2_Platform.h"
#include "xb_mixer.h"
#include "psp_main.h"
#include "psp_raw.h"
#include <pspkernel.h>
#include <pspaudio.h>

#define FRAMES  512                   /* 23 ms */
#define BUFFERS 4

static UUtBool running;
static int next_voice;
static SceUID mutex = -1, thread_mix = -1, thread_out = -1, sem_free = -1, sem_full = -1;
static volatile int stop;
static int16_t __attribute__((aligned(64))) buffers[BUFFERS][FRAMES * 2];

static void LOCK(void) { if (mutex >= 0) sceKernelWaitSema(mutex, 1, NULL); }
static void UNLOCK(void) { if (mutex >= 0) sceKernelSignalSema(mutex, 1); }

/* The mixer may have to wait for the Memory Stick, so it works ahead. */
static int mix_thread(SceSize n, void *p)
{
	int i = 0;
	(void)n; (void)p;
	__asm__ volatile ("ctc1 $0, $31");
	while (!stop) {
		sceKernelWaitSema(sem_free, 1, NULL);
		LOCK();
		xb_mix(buffers[i], FRAMES);
		UNLOCK();
		sceKernelDcacheWritebackRange(buffers[i], sizeof(buffers[i]));
		sceKernelSignalSema(sem_full, 1);
		i = (i + 1) % BUFFERS;
	}
	return 0;
}
static int out_thread(SceSize n, void *p)
{
	int i = 0;
	(void)n; (void)p;
	while (!stop) {
		sceKernelWaitSema(sem_full, 1, NULL);
		sceAudioSRCOutputBlocking(PSP_AUDIO_VOLUME_MAX, buffers[i]);
		/* the one before this has now been played completely */
		if (i || sem_free >= 0) sceKernelSignalSema(sem_free, 1);
		i = (i + 1) % BUFFERS;
	}
	return 0;
}

static void on_unmap(const void *base, uint32_t size) { LOCK(); xb_mixer_stop_range(base, size); UNLOCK(); }

#define VOICE(c) (&xb_voices[(c)->pd.voice])

UUtError SS2rPlatform_Initialize(UUtWindow inWindow, UUtUns32 *outNumChannels, UUtBool inUseSound)
{
	const char *off = getenv("ONI_NO_SOUND");
	int r;
	(void)inWindow;
	*outNumChannels = 0;
	if (!inUseSound || (off && off[0] == '1')) return UUcError_None;
	next_voice = 0;
	r = sceAudioSRCChReserve(FRAMES, XB_MIX_RATE, 2);
	if (r < 0) { xb_log("no sound (%08x)", (unsigned)r); return UUcError_None; }
	mutex = sceKernelCreateSema("mixer", 0, 1, 1, NULL);
	/* one buffer less than there are: the last one is still being played */
	sem_free = sceKernelCreateSema("free", 0, BUFFERS - 1, BUFFERS, NULL);
	sem_full = sceKernelCreateSema("full", 0, 0, BUFFERS, NULL);
	stop = 0;
	thread_mix = sceKernelCreateThread("mixer", mix_thread, 0x16, 0x4000, PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, NULL);
	thread_out = sceKernelCreateThread("sound", out_thread, 0x12, 0x1000, PSP_THREAD_ATTR_USER, NULL);
	psp_raw_on_unmap = on_unmap;
	running = UUcTrue;
	sceKernelStartThread(thread_mix, 0, NULL);
	sceKernelStartThread(thread_out, 0, NULL);
	*outNumChannels = XB_MIX_VOICES;
	return UUcError_None;
}
UUtError SS2rPlatform_InitializeThread(void) { return UUcError_None; }
void SS2rPlatform_TerminateThread(void) {}
void SS2rPlatform_Terminate(void)
{
	SceUInt limit = 500000;
	if (!running) return;
	psp_raw_on_unmap = NULL;
	stop = 1;
	sceKernelSignalSema(sem_free, 1);
	sceKernelWaitThreadEnd(thread_mix, &limit);
	sceKernelSignalSema(sem_full, 1);
	limit = 500000;
	sceKernelWaitThreadEnd(thread_out, &limit);
	sceAudioSRCChRelease();
	running = UUcFalse;
}
void SS2rPlatform_BufferCache_FlushAll(void) {}

void SS2rPlatform_SoundChannel_Initialize(SStSoundChannel *c)
{
	XbVoice *v;
	c->pd.voice = next_voice++ % XB_MIX_VOICES;
	v = VOICE(c);
	LOCK();
	v->playing = v->paused = v->looping = 0;
	v->volume = v->pitch = 1.0f;
	v->pan = 0.0f;
	UNLOCK();
}
void SS2rPlatform_SoundChannel_Terminate(SStSoundChannel *c) { VOICE(c)->playing = 0; }

UUtBool SS2rPlatform_SoundChannel_SetSoundData(SStSoundChannel *c, SStSoundData *d)
{
	XbSound s;
	int ok;
	if (d->f.wFormatTag != 2) {
		static UUtBool told = UUcFalse;
		if (!told) { xb_log("[sound] format %d is not supported (is this Mac data?)", d->f.wFormatTag); told = UUcTrue; }
		return UUcFalse;
	}
	s.data = d->data;
	s.bytes = d->num_bytes;
	s.channels = d->f.nChannels ? d->f.nChannels : 1;
	s.block_align = d->f.nBlockAlign;
	s.rate = d->f.nSamplesPerSec;
	LOCK(); ok = xb_voice_set_sound(VOICE(c), &s); UNLOCK();
	return ok ? UUcTrue : UUcFalse;
}
void SS2rPlatform_SoundChannel_Play(SStSoundChannel *c)
{
	LOCK();
	VOICE(c)->looping = SSiSoundChannel_IsLooping(c) == UUcTrue;
	xb_voice_start(VOICE(c));
	UNLOCK();
	SSiSoundChannel_SetPlaying(c, UUcTrue);
}
void SS2rPlatform_SoundChannel_Stop(SStSoundChannel *c) { VOICE(c)->playing = 0; SSiSoundChannel_SetPlaying(c, UUcFalse); }
void SS2rPlatform_SoundChannel_Pause(SStSoundChannel *c) { VOICE(c)->paused = 1; SSiSoundChannel_SetPaused(c, UUcTrue); }
void SS2rPlatform_SoundChannel_Resume(SStSoundChannel *c) { VOICE(c)->paused = 0; SSiSoundChannel_SetPaused(c, UUcFalse); }
UUtBool SS2rPlatform_SoundChannel_IsPlaying(SStSoundChannel *c) { return VOICE(c)->playing ? UUcTrue : UUcFalse; }
void SS2rPlatform_SoundChannel_SetLooping(SStSoundChannel *c, UUtBool l) { VOICE(c)->looping = (l == UUcTrue); }
void SS2rPlatform_SoundChannel_SetPitch(SStSoundChannel *c, float p) { VOICE(c)->pitch = p; }
void SS2rPlatform_SoundChannel_SetVolume(SStSoundChannel *c, float vol) { VOICE(c)->volume = vol; }
void SS2rPlatform_SoundChannel_Silence(SStSoundChannel *c) { (void)c; }
void SS2rPlatform_SoundChannel_SetPan(SStSoundChannel *c, UUtUns32 inPanFlags, float inPan)
{
	VOICE(c)->pan = (inPanFlags == SScPanFlag_Left) ? -inPan : (inPanFlags == SScPanFlag_Right) ? inPan : 0.0f;
}
void SS2rPlatform_GetDebugNeeds(UUtUns32 *outNumLines) { *outNumLines = 0; }
void SS2rPlatform_ShowDebugInfo_Overall(IMtPoint2D *inDest) { (void)inDest; }
void SS2rPlatform_PerformanceStartFrame(void) {}
void SS2rPlatform_PerformanceEndFrame(void) {}
void SSrDeleteGuard(SStGuard *g) { (void)g; }
void SSrCreateGuard(SStGuard **g) { (void)g; }
void SSrReleaseGuard(SStGuard *g) { (void)g; }
void SSrWaitGuard(SStGuard *g) { (void)g; }
