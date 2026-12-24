#include "xb_mixer.h"
#include <stdlib.h>
#include <string.h>
#if ONI_PSP
#include "psp_raw.h"
#endif

XbVoice xb_voices[XB_MIX_VOICES];

static const int16_t adapt[16] = { 230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230 };
static const int16_t coef1[7] = { 256, 512, 0, 192, 240, 460, 392 };
static const int16_t coef2[7] = { 0, -256, 0, 64, 0, -208, -232 };

static inline int16_t rd16(const uint8_t *p) { return (int16_t)(p[0] | (p[1] << 8)); }
static inline int clamp16(int v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }

typedef struct { int c1, c2, delta, s1, s2; } Adpcm;

static inline int16_t adpcm_nibble(Adpcm *a, unsigned n)
{
	int sn = (n & 8) ? (int)n - 16 : (int)n;
	/* the division truncates towards zero, like the original codec */
	int p = clamp16((a->s1 * a->c1 + a->s2 * a->c2) / 256 + sn * a->delta);
	a->s2 = a->s1;
	a->s1 = p;
	a->delta = (adapt[n] * a->delta) >> 8;
	if (a->delta < 16) a->delta = 16;
	return (int16_t)p;
}

/* Returns the number of frames, 0 if the block is too short to use. */
int xb_adpcm_decode_block(const uint8_t *src, uint32_t len, int ch, int16_t *out, uint32_t max_frames)
{
	Adpcm a[2];
	uint32_t i, frames, head = 7 * ch;
	int c;
	if (ch < 1 || ch > 2 || len < head) return 0;
	for (c = 0; c < ch; c++) {
		int pred = src[c];
		if (pred > 6) pred = 0;
		a[c].c1 = coef1[pred];
		a[c].c2 = coef2[pred];
		a[c].delta = rd16(src + ch + 2 * c);
		a[c].s1 = rd16(src + 3 * ch + 2 * c);
		a[c].s2 = rd16(src + 5 * ch + 2 * c);
	}
	frames = 2 + (len - head) * 2 / ch;
	if (frames > max_frames) frames = max_frames;
	for (c = 0; c < ch; c++) { out[c] = (int16_t)a[c].s2; out[ch + c] = (int16_t)a[c].s1; }
	src += head;
	out += 2 * ch;
	if (ch == 1) {
		for (i = 2; i < frames; i += 2, src++) {
			*out++ = adpcm_nibble(&a[0], *src >> 4);
			if (i + 1 < frames) *out++ = adpcm_nibble(&a[0], *src & 15);
		}
	} else {
		for (i = 2; i < frames; i++, src++) {
			*out++ = adpcm_nibble(&a[0], *src >> 4);
			*out++ = adpcm_nibble(&a[1], *src & 15);
		}
	}
	return (int)frames;
}

static uint32_t block_frames(const XbSound *s) { return 2 + (s->block_align - 7 * s->channels) * 2 / s->channels; }

static int load_block(XbVoice *v)
{
	const uint8_t *src;
	uint32_t left, n;
	if (v->next_block >= v->snd.bytes) {
		if (!v->looping) return 0;
		v->next_block = 0;
	}
	if (v->pcm_frames) {
		int c;
		for (c = 0; c < v->snd.channels; c++)
			v->prev[c] = v->pcm[(v->pcm_frames - 1) * v->snd.channels + c];
	}
	left = v->snd.bytes - v->next_block;
	n = left < v->snd.block_align ? left : v->snd.block_align;
	src = v->snd.data + v->next_block;
#if ONI_PSP
	if (psp_raw_is(src)) {
		static uint8_t block[XB_MAX_BLOCK_SAMPLES + 16];
		if (psp_raw_read_cached(src, block, n) != n) return 0;
		src = block;
	}
#endif
	v->pcm_frames = xb_adpcm_decode_block(src, n, v->snd.channels, v->pcm, XB_MAX_BLOCK_SAMPLES);
	v->next_block += n;
	if (v->pcm_frames == 0) {
		/* a stub at the end of the data */
		if (!v->looping || v->next_block <= n) return 0;
		v->next_block = 0;
		return load_block(v);
	}
	return 1;
}

int xb_voice_set_sound(XbVoice *v, const XbSound *s)
{
	int16_t *pcm;
	v->playing = 0;
	if (!s->data || !s->bytes || s->channels < 1 || s->channels > 2 || s->rate == 0 ||
	    s->block_align < 7 * s->channels + 1 || block_frames(s) > XB_MAX_BLOCK_SAMPLES)
		return 0;
	pcm = realloc(v->pcm, block_frames(s) * s->channels * sizeof(int16_t));
	if (!pcm) return 0;
	v->pcm = pcm;
	v->snd = *s;
	return 1;
}

void xb_voice_start(XbVoice *v)
{
	v->next_block = 0;
	v->pcm_frames = 0;
	v->pos = 0;
	v->frac = 0;
	v->prev[0] = v->prev[1] = 0;
	v->paused = 0;
	v->playing = (v->pcm != NULL && v->snd.data != NULL);
}

static void mix_voice(XbVoice *v, int32_t *acc, uint32_t frames)
{
	int ch = v->snd.channels;
	float pan = v->pan < -1 ? -1 : v->pan > 1 ? 1 : v->pan;
	float vol = v->volume < 0 ? 0 : v->volume > 1 ? 1 : v->volume;
	float pitch = v->pitch < 0.05f ? 0.05f : v->pitch > 8 ? 8 : v->pitch;
	int gl = (int)(vol * (ch == 1 && pan > 0 ? 1 - pan : 1) * 256);
	int gr = (int)(vol * (ch == 1 && pan < 0 ? 1 + pan : 1) * 256);
	uint32_t step = (uint32_t)((float)v->snd.rate * pitch * (65536.0f / XB_MIX_RATE));
	uint32_t i;

	for (i = 0; i < frames; i++) {
		int l, r;
		while (v->pos >= v->pcm_frames) {
			uint32_t over = v->pos - v->pcm_frames;
			if (!load_block(v)) { v->playing = 0; return; }
			v->pos = over;
		}
		{
			/* interpolate between the previous frame and this one */
			const int16_t *b = v->pcm + v->pos * ch;
			const int16_t *a = v->pos ? b - ch : v->prev;
			int f = (int)(v->frac >> 1);
			l = a[0] + (((b[0] - a[0]) * f) >> 15);
			r = ch == 2 ? a[1] + (((b[1] - a[1]) * f) >> 15) : l;
		}
		acc[i * 2] += l * gl;
		acc[i * 2 + 1] += r * gr;
		v->frac += step;
		v->pos += v->frac >> 16;
		v->frac &= 0xFFFF;
	}
}

void xb_mix(int16_t *out, uint32_t frames)
{
	int32_t acc[2 * 256];
	while (frames) {
		uint32_t n = frames > 256 ? 256 : frames, i;
		int v;
		memset(acc, 0, n * 2 * sizeof(acc[0]));
		for (v = 0; v < XB_MIX_VOICES; v++)
			if (xb_voices[v].playing && !xb_voices[v].paused) mix_voice(&xb_voices[v], acc, n);
		for (i = 0; i < n * 2; i++) out[i] = (int16_t)clamp16(acc[i] >> 8);
		out += n * 2;
		frames -= n;
	}
}

void xb_mixer_stop_range(const void *base, uint32_t size)
{
	int v;
	for (v = 0; v < XB_MIX_VOICES; v++) {
		const uint8_t *d = xb_voices[v].snd.data;
		if (d && d >= (const uint8_t *)base && d < (const uint8_t *)base + size) {
			xb_voices[v].playing = 0;
			xb_voices[v].snd.data = NULL;
		}
	}
}
