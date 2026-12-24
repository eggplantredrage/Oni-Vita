/* PC tests for the parts of the port that do not need an Xbox. */
#define _GNU_SOURCE
#include "../src/xb_mixer.h"
#include "../src/xb_main.h"
#include "../src/xb_vm.h"
#include "../src/xb_vm_os.h"
#include "../pbgl/src/swizzle_fast.h"
#include <assert.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <ucontext.h>
#include <unistd.h>
#include <fcntl.h>
#undef NDEBUG

/* ------------------------------------------------- xb_vm on top of Linux */
static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
static long committed, peak;
void xb_os_lock(void) { pthread_mutex_lock(&mtx); }
void xb_os_unlock(void) { pthread_mutex_unlock(&mtx); }
void *xb_os_reserve(uint32_t n) { void *p = mmap(NULL, n, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); return p == MAP_FAILED ? NULL : p; }
void xb_os_release(void *p, uint32_t n) { munmap(p, n); }
int xb_os_commit(void *p, uint32_t n) { committed += n; if (committed > peak) peak = committed; return mprotect(p, n, PROT_READ | PROT_WRITE) == 0; }
void xb_os_decommit(void *p, uint32_t n) { committed -= n; madvise(p, n, MADV_DONTNEED); mprotect(p, n, PROT_NONE); }
void xb_os_protect(void *p, uint32_t n, int prot) { static const int f[] = { PROT_NONE, PROT_READ, PROT_READ | PROT_WRITE }; mprotect(p, n, f[prot]); }
XbOsFile xb_os_open(const char *path, uint32_t *size) { struct stat st; int fd = open(path, O_RDONLY); if (fd < 0) return NULL; fstat(fd, &st); *size = st.st_size; return (void *)(long)(fd + 1); }
int xb_os_read(XbOsFile f, uint32_t off, void *d, uint32_t n) { return pread((int)(long)f - 1, d, n, off) == (ssize_t)n; }
void xb_os_close(XbOsFile f) { close((int)(long)f - 1); }

static void on_segv(int sig, siginfo_t *si, void *uc)
{
	int write = (((ucontext_t *)uc)->uc_mcontext.gregs[REG_ERR] & 2) != 0;
	if (!xb_vm_fault(si->si_addr, write)) { signal(sig, SIG_DFL); }
}

#define FSIZE (40 * 1024 * 1024 + 1234)
static uint32_t word(uint32_t i) { return i * 2654435761u ^ 0x5bd1e995; }
static const uint32_t *base;
static void *reader(void *arg)
{
	unsigned seed = (unsigned)(long)arg, i;
	for (i = 0; i < 300000; i++) {
		uint32_t k = ((uint32_t)rand_r(&seed) << 8 ^ rand_r(&seed)) % (FSIZE / 4);
		if (i % 3) k = k % 40000 + 7; /* a hot area next to random access */
		assert(base[k] == word(k) || k == 1000000);
	}
	return NULL;
}
static uint32_t unmapped;
static void unmap_cb(const void *b, uint32_t n) { assert(b == base); unmapped = n; }

static void test_vm(void)
{
	const char *path = "/tmp/xb_vm_test.bin";
	uint32_t *buf = malloc(FSIZE + 4), i, size;
	struct sigaction sa;
	pthread_t t[4];
	XbVmStats s;
	FILE *f = fopen(path, "wb");
	for (i = 0; i <= FSIZE / 4; i++) buf[i] = word(i);
	fwrite(buf, 1, FSIZE, f); fclose(f); free(buf);

	memset(&sa, 0, sizeof(sa));
	sa.sa_sigaction = on_segv; sa.sa_flags = SA_SIGINFO | SA_NODEFER;
	sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL);

	xb_vm_set_cache_size(4 * 1024 * 1024);
	base = xb_vm_map_file(path, &size);
	assert(base && size == FSIZE);
	for (i = 0; i < FSIZE / 4; i++) assert(base[i] == word(i));   /* straight through */
	assert(((const uint8_t *)base)[FSIZE - 1] == (uint8_t)(word(FSIZE / 4) >> 8));  /* partial last block */
	((uint32_t *)base)[1000000] = 42;                              /* a write must survive eviction */
	for (i = 0; i < 4; i++) pthread_create(&t[i], NULL, reader, (void *)(long)(i + 1));
	for (i = 0; i < 4; i++) pthread_join(t[i], NULL);
	assert(base[1000000] == 42 && base[1000001] == word(1000001));
	{ char copy[60000]; memcpy(copy, (const char *)base + 16380, sizeof copy); assert(!memcmp(copy, (const char *)base + 16380, sizeof copy)); }
	xb_vm_get_stats(&s);
	assert(s.blocks_resident <= s.blocks_max && peak <= 4 * 1024 * 1024);
	printf("vm: 40 MB file through a 4 MB cache ok (%u faults, %u without disk access, %u reads, peak %ld KB)\n", s.faults, s.soft_faults, s.reads, peak / 1024);
	xb_vm_on_unmap = unmap_cb;
	xb_vm_unmap((void *)base);
	xb_vm_get_stats(&s);
	assert(unmapped == FSIZE && s.blocks_resident == 0);
	remove(path);
}

/* --------------------------------------------------------------- swizzle */
static uint32_t ref_offset(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
	uint32_t bit, out = 0, pos = 0;
	for (bit = 1; bit < w || bit < h; bit <<= 1) {
		if (bit < w) { if (x & bit) out |= 1u << pos; pos++; }
		if (bit < h) { if (y & bit) out |= 1u << pos; pos++; }
	}
	return out;
}
static void test_swizzle(void)
{
	unsigned w, h, bpp, x, y;
	for (w = 1; w <= 256; w *= 2) for (h = 1; h <= 256; h *= 2) for (bpp = 1; bpp <= 4; bpp *= 2) {
		uint8_t *s = malloc(w * h * bpp), *d = malloc(w * h * bpp);
		for (x = 0; x < w * h * bpp; x++) s[x] = rand();
		swizzle_level(d, s, w, h, bpp);
		for (y = 0; y < h; y++) for (x = 0; x < w; x++) assert(!memcmp(d + ref_offset(x, y, w, h) * bpp, s + (y * w + x) * bpp, bpp));
		free(s); free(d);
	}
	printf("swizzle: all sizes up to 256x256 ok\n");
}

/* ----------------------------------------------------------------- paths */
static void path_is(const char *in, int wr, const char *want)
{
	char out[260];
	xb_make_path(in, wr, out, sizeof(out));
	if (strcmp(out, want)) { printf("path '%s' -> '%s', expected '%s'\n", in, out, want); exit(1); }
}
static void test_paths(void)
{
	path_is("GameDataFolder/level0_Final.dat", 0, "D:\\GameDataFolder\\level0_Final.dat");
	path_is("./persist.dat", 1, XB_SAVE_DIR "\\persist.dat");
	path_is("GameDataFolder//IGMD/", 0, "D:\\GameDataFolder\\IGMD");
	path_is("/startup.txt", 1, XB_SAVE_DIR "\\startup.txt");
	path_is("E:\\a/b", 0, "E:\\a\\b");
	path_is(".", 0, "D:\\");
	path_is("level1.x", 0, "D:\\level1.x");
	printf("paths: ok\n");
}

/* ----------------------------------------------------------------- mixer: argv = file.wav file.pcm */
static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint8_t *slurp(const char *n, long *len) { FILE *f = fopen(n, "rb"); uint8_t *d; assert(f); fseek(f, 0, SEEK_END); *len = ftell(f); rewind(f); d = malloc(*len); assert(fread(d, 1, *len, f) == (size_t)*len); fclose(f); return d; }

static void test_adpcm(const char *wav, const char *raw)
{
	long wl, rl, i, n = 0;
	uint8_t *w = slurp(wav, &wl);
	int16_t *want = (int16_t *)slurp(raw, &rl), out[XB_MAX_BLOCK_SAMPLES * 2];
	const uint8_t *p = w + 12, *fmt = NULL, *data = NULL;
	uint32_t dl = 0, off;
	XbSound s;
	while (p + 8 <= w + wl) {
		if (!memcmp(p, "fmt ", 4)) fmt = p + 8;
		if (!memcmp(p, "data", 4)) { data = p + 8; dl = rd32(p + 4); break; }
		p += 8 + ((rd32(p + 4) + 1) & ~1u);
	}
	assert(fmt && data && (fmt[0] | fmt[1] << 8) == 2);
	s.data = data; s.bytes = dl; s.channels = fmt[2]; s.rate = rd32(fmt + 4); s.block_align = fmt[12] | fmt[13] << 8;
	for (off = 0; off < dl; off += s.block_align) {
		uint32_t bl = dl - off < s.block_align ? dl - off : s.block_align;
		int k = xb_adpcm_decode_block(data + off, bl, s.channels, out, XB_MAX_BLOCK_SAMPLES), j;
		for (j = 0; j < k * s.channels && n < rl / 2; j++, n++) if (out[j] != want[n]) { printf("adpcm: sample %ld is %d, ffmpeg says %d\n", n, out[j], want[n]); exit(1); }
	}
	assert(n == rl / 2);
	/* the mixer plays it to the end, at the right length, and stops */
	{
		XbVoice *v = &xb_voices[3];
		int16_t mix[2 * 512];
		long frames = 0, expect = (long)((double)(rl / 2 / s.channels) * XB_MIX_RATE / s.rate);
		double energy = 0;
		assert(xb_voice_set_sound(v, &s));
		v->volume = 1; v->pitch = 1; v->pan = 0; v->looping = 0;
		xb_voice_start(v);
		while (v->playing) { xb_mix(mix, 512); frames += 512; for (i = 0; i < 1024; i++) energy += abs(mix[i]); assert(frames < expect * 2 + 2048); }
		assert(labs(frames - expect) < 1024 && energy > 0);
		v->looping = 1; xb_voice_start(v);
		for (i = 0; i < expect * 3 / 512; i++) xb_mix(mix, 512);
		assert(v->playing);
		xb_mixer_stop_range(data, 1);
		assert(!v->playing);
	}
	printf("adpcm: %s, %d channel(s), %ld samples identical to ffmpeg; mixer ok\n", strrchr(wav, '/') + 1, s.channels, n);
	free(w); free(want);
}

int main(int argc, char **argv)
{
	int i;
	test_paths();
	test_swizzle();
	test_vm();
	for (i = 1; i + 1 < argc; i += 2) test_adpcm(argv[i], argv[i + 1]);
	return 0;
}
