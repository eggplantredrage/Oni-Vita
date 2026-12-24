/* Software mixer: MS-ADPCM voices to 16-bit stereo. No Xbox dependencies, so
   that it can be tested on a PC. All calls except xb_mix() have to be made
   with the audio callback locked out. */
#ifndef XB_MIXER_H
#define XB_MIXER_H
#include <stdint.h>

#define XB_MIX_VOICES 32
#if ONI_PSP
#define XB_MIX_RATE   22050   /* that of the game's sounds; the hardware converts it */
#else
#define XB_MIX_RATE   48000
#endif
#define XB_MAX_BLOCK_SAMPLES 4096

typedef struct {
	const uint8_t *data;       /* ADPCM blocks                        */
	uint32_t bytes;
	uint16_t channels, block_align;
	uint32_t rate;
} XbSound;

typedef struct {
	XbSound  snd;
	uint8_t  playing, paused, looping;
	float    volume, pan, pitch; /* pan: -1 left .. 1 right             */
	/* decoder state */
	uint32_t next_block;         /* byte offset of the next block       */
	int16_t *pcm;                /* the current block, interleaved      */
	uint32_t pcm_frames;
	uint32_t pos;                /* frame in the current block          */
	uint32_t frac;               /* 16.16 fraction                      */
	int16_t  prev[2];            /* last frame of the previous block    */
} XbVoice;

extern XbVoice xb_voices[XB_MIX_VOICES];

int  xb_adpcm_decode_block(const uint8_t *src, uint32_t len, int channels, int16_t *out, uint32_t max_frames);
int  xb_voice_set_sound(XbVoice *v, const XbSound *s);
void xb_voice_start(XbVoice *v);
void xb_mix(int16_t *out, uint32_t frames);
void xb_mixer_stop_range(const void *base, uint32_t size);
#endif
