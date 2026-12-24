/* Replaces BFW_SS2_Platform_OpenAL.c: 32 channels of the software mixer that the
   Xbox version uses, played by a thread. */
#include "BFW.h"
#include "BFW_SoundSystem2.h"
#include "BFW_SS2_Private.h"
#include "BFW_SS2_Platform.h"
#include "xb_mixer.h"
#include "vita_main.h"
#include <psp2/audioout.h>
#include <psp2/kernel/threadmgr.h>

#define FRAMES 512                    /* 11 ms */

static UUtBool running;
static int next_voice, port = -1;
static SceUID mutex = -1, thread = -1;
static volatile int stop;
static int16_t __attribute__((aligned(64))) buffers[2][FRAMES * 2];

static void LOCK(void) { if (mutex >= 0) sceKernelLockMutex(mutex, 1, NULL); }
static void UNLOCK(void) { if (mutex >= 0) sceKernelUnlockMutex(mutex, 1); }

static int sound_thread(SceSize n, void *p)
{
	int i = 0;
	(void)n; (void)p;
	while (!stop) {
		LOCK();
		xb_mix(buffers[i], FRAMES);
		UNLOCK();
		/* waits until the one before this has been taken */
		sceAudioOutOutput(port, buffers[i]);
		i ^= 1;
	}
	return 0;
}

static void on_unmap(const void *base, uint32_t size) { LOCK(); xb_mixer_stop_range(base, size); UNLOCK(); }

#define VOICE(c) (&xb_voices[(c)->pd.voice])

UUtError SS2rPlatform_Initialize(UUtWindow inWindow, UUtUns32 *outNumChannels, UUtBool inUseSound)
{
	const char *off = getenv("ONI_NO_SOUND");
	(void)inWindow;
	*outNumChannels = 0;
	if (!inUseSound || (off && off[0] == '1')) return UUcError_None;
	next_voice = 0;
	port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, FRAMES, XB_MIX_RATE, SCE_AUDIO_OUT_MODE_STEREO);
	if (port < 0) { xb_log("no sound (%08x)", (unsigned)port); return UUcError_None; }
	mutex = sceKernelCreateMutex("mixer", 0, 0, NULL);
	stop = 0;
	thread = sceKernelCreateThread("sound", sound_thread, 64, 64 * 1024, 0, SCE_KERNEL_CPU_MASK_USER_1, NULL);
	if (thread < 0) { xb_log("no sound thread (%08x)", (unsigned)thread); return UUcError_None; }
	vita_on_unmap = on_unmap;
	running = UUcTrue;
	sceKernelStartThread(thread, 0, NULL);
	*outNumChannels = XB_MIX_VOICES;
	return UUcError_None;
}
UUtError SS2rPlatform_InitializeThread(void) { return UUcError_None; }
void SS2rPlatform_TerminateThread(void) {}
void SS2rPlatform_Terminate(void)
{
	SceUInt limit = 500000;
	if (!running) return;
	vita_on_unmap = NULL;
	stop = 1;
	sceKernelWaitThreadEnd(thread, NULL, &limit);
	sceAudioOutReleasePort(port);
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
