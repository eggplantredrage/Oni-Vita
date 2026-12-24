/* Replaces BFW_SS2_Platform_OpenAL.c. The engine keeps 32 channels; each one is
   a voice of the software mixer, played by xb_ac97.c. */
#include "BFW.h"
#include "BFW_SoundSystem2.h"
#include "BFW_SS2_Private.h"
#include "BFW_SS2_Platform.h"
#include "xb_mixer.h"
#include "xb_main.h"
#include "xb_vm.h"
#include "xb_ac97.h"

static UUtBool running;
static int next_voice;

typedef struct { int16_t *out; int frames; } Job;

static int mix_guarded(void *arg)
{
	Job *j = arg;
	xb_mix(j->out, j->frames);
	return 0;
}

static void fill(int16_t *out, int frames)
{
	/* The sound data is demand-paged, so this thread needs the fault handler
	   as well. */
	Job job = { out, frames };
	xb_guarded_call(mix_guarded, &job);
}

#define LOCK()   xb_ac97_lock()
#define UNLOCK() xb_ac97_unlock()

static void on_unmap(const void *base, uint32_t size)
{
	LOCK();
	xb_mixer_stop_range(base, size);
	UNLOCK();
}

#define VOICE(c) (&xb_voices[(c)->pd.voice])

UUtError SS2rPlatform_Initialize(UUtWindow inWindow, UUtUns32 *outNumChannels, UUtBool inUseSound)
{
	const char *off = getenv("ONI_NO_SOUND");
	(void)inWindow;
	*outNumChannels = 0;
	if (!inUseSound || (off && off[0] == '1')) return UUcError_None;

	next_voice = 0;
	if (xb_ac97_start(fill) != 0) {
		xb_log("no sound: out of memory");
		return UUcError_None;
	}
	running = UUcTrue;
	xb_vm_on_unmap = on_unmap;
	*outNumChannels = XB_MIX_VOICES;
	return UUcError_None;
}

UUtError SS2rPlatform_InitializeThread(void) { return UUcError_None; }
void SS2rPlatform_TerminateThread(void) {}

void SS2rPlatform_Terminate(void)
{
	xb_vm_on_unmap = NULL;
	if (running) xb_ac97_stop();
	running = UUcFalse;
}

/* nothing is cached: voices decode straight from the mapped .raw files */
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

void SS2rPlatform_SoundChannel_Terminate(SStSoundChannel *c)
{
	LOCK(); VOICE(c)->playing = 0; UNLOCK();
}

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

void SS2rPlatform_SoundChannel_Stop(SStSoundChannel *c)
{
	LOCK(); VOICE(c)->playing = 0; UNLOCK();
	SSiSoundChannel_SetPlaying(c, UUcFalse);
}

void SS2rPlatform_SoundChannel_Pause(SStSoundChannel *c)
{
	VOICE(c)->paused = 1;
	SSiSoundChannel_SetPaused(c, UUcTrue);
}

void SS2rPlatform_SoundChannel_Resume(SStSoundChannel *c)
{
	VOICE(c)->paused = 0;
	SSiSoundChannel_SetPaused(c, UUcFalse);
}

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
