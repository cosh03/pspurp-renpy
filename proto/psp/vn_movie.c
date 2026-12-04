/* PSPURP Ren'Py player: hardware H.264 movies (sceMpeg over a PSMF written by proto/psmf.py). MIT.
 * One movie at a time. A decode thread (below the main thread, far below the audio threads) feeds 2048-byte packs
 * from the file into the sceMpeg ring, decodes pictures (Media Engine) into two 8888 RAM frames and paces them by
 * the wall clock; the main thread draws the newest one as a texture. Loops reopen a fresh decoder context (the
 * library keeps its own position inside the ring). Any firmware error = the caller keeps drawing its still frame. */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspmpeg.h>
#include <psputility.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include "vn_movie.h"
#include "lastrun.h"

#define PACK 2048
#define RING_PACKETS 128
#define NO_DATA 0x80618001
#define STRIDE 512

VnMovieStats vn_movie_stats;
static int modules, disabled;
static SceUID fd = -1; static unsigned base_off, data_off, data_size;
static int packs, next_pack;
static unsigned char hdr[PACK] __attribute__((aligned(64)));
static SceMpeg mpeg; static SceMpegRingbuffer ring; static SceMpegStream *video; static SceMpegAu au;
static void *ring_data, *mpeg_data, *es; static int ring_bytes, ctx_bytes;
static int open_, created, ring_built, inited, got_au, poisoned;
static SceUID th = -1, free_sema = -1;
static void *frame[2]; static int write_i;
static void *volatile ready; static void *shown_frame;
static volatile int quit, st, finished, closing;          /* st: VN_MOVIE_* */
static int vw, vh, loop_; static unsigned ticks;
static char path_[300];
static volatile int step; static volatile unsigned step_t;           /* breadcrumb: the firmware call the decode thread is in */

static unsigned ms(void) { return (unsigned)(sceKernelGetSystemTimeWide() / 1000); }
static unsigned be32(const unsigned char *p) { return (unsigned)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

static unsigned free_kb(void) { return (unsigned)sceKernelTotalFreeMemSize() / 1024; }
static unsigned open_free_kb, cost_kb;      /* user memory before an open; the most an open took (modules, init, stack) */
static int modules_up(void) {
	if (modules) return 1;
	unsigned f0 = free_kb();
	int r = sceUtilityLoadModule(PSP_MODULE_AV_AVCODEC);
	if (r < 0 && r != (int)0x80020139 && r != (int)0x80111102) { lr_printf("movie", "avcodec module %08x", r); return 0; }
	r = sceUtilityLoadModule(PSP_MODULE_AV_MPEGBASE);
	if (r < 0 && r != (int)0x80020139 && r != (int)0x80111102) { lr_printf("movie", "mpegbase module %08x", r); return 0; }
	modules = 1;
	{ static int n; if (n++ < 4) lr_printf("movie", "modules loaded d_kb=%+d free_kb=%u", (int)free_kb() - (int)f0, free_kb()); }
	return 1;
}

static SceInt32 feed(ScePVoid data, SceInt32 n, ScePVoid param) {
	(void)param;
	int left = packs - next_pack;
	if (n > left) n = left;
	if (n <= 0) return 0;
	unsigned t0 = sceKernelGetSystemTimeLow();
	sceIoLseek32(fd, base_off + data_off + (unsigned)next_pack * PACK, PSP_SEEK_SET);
	int r = sceIoRead(fd, data, n * PACK);
	unsigned dt = sceKernelGetSystemTimeLow() - t0;
	if (dt > vn_movie_stats.max_read_us) vn_movie_stats.max_read_us = dt;
	if (r < n * PACK) n = r > 0 ? r / PACK : 0;
	sceKernelDcacheWritebackRange(data, n * PACK);    /* the Media Engine does not see dirty CPU cache lines */
	next_pack += n;
	return n;
}

static int mpeg_inited;             /* sceMpegInit once per process; contexts are recreated for each loop/movie */
static void stream_close(void) {
	if (vn_movie_stats.opens <= 3) lr_printf("movie", "close created=%d got_au=%d poisoned=%d frames=%u", created, got_au, poisoned, vn_movie_stats.frames);
	if (poisoned) {       /* a context after a firmware error can fault on Delete: abandon it (leaks ~600 KB once) */
		lr_line("movie", "abandoned a rejected decoder context; movies off");
		disabled = 1; open_ = created = ring_built = inited = 0; ring_data = mpeg_data = es = NULL; video = NULL;
		return;
	}
	if (created) {
		if (es) sceMpegFreeAvcEsBuf(&mpeg, es);
		if (video) sceMpegUnRegistStream((SceMpeg)&mpeg, video);   /* the firmware wants the handle's address */
		sceMpegDelete(&mpeg);
	}
	if (ring_built) sceMpegRingbufferDestruct(&ring);
	es = NULL; video = NULL;
	open_ = created = ring_built = inited = 0;
}

static int stream_open(void) {
	if (open_) stream_close();
	if (disabled || !modules_up()) return -1;
	next_pack = 0;
	int r = 0;
	if (!mpeg_inited && (r = sceMpegInit()) < 0) { lr_printf("movie", "init %08x", r); return -1; }
	if (!mpeg_inited && vn_movie_stats.opens < 4) lr_printf("movie", "sceMpegInit free_kb=%u", free_kb());
	mpeg_inited = 1; inited = 1;
	int rs = sceMpegRingbufferQueryMemSize(RING_PACKETS), cs = sceMpegQueryMemSize(0);
	if (rs <= 0 || cs <= 0) { lr_printf("movie", "sizes %08x %08x", rs, cs); stream_close(); return -1; }
	/* allocated once per process; flushed + invalidated from the CPU cache first: dirty lines left by earlier users of
	 * this heap memory would later be written back over what the Media Engine stored there (hardware hang) */
	if (!ring_data) { ring_data = memalign(64, rs); mpeg_data = memalign(64, cs); ring_bytes = rs; ctx_bytes = cs; }
	if (!ring_data || !mpeg_data || rs > ring_bytes || cs > ctx_bytes) { lr_printf("movie", "no memory (%d + %d)", rs, cs); stream_close(); return -1; }
	sceKernelDcacheWritebackInvalidateRange(ring_data, rs); sceKernelDcacheWritebackInvalidateRange(mpeg_data, cs);
	if ((r = sceMpegRingbufferConstruct(&ring, RING_PACKETS, ring_data, rs, feed, NULL)) < 0) { lr_printf("movie", "ring %08x", r); stream_close(); return -1; }
	ring_built = 1;
	if ((r = sceMpegCreate(&mpeg, mpeg_data, cs, &ring, STRIDE, 0, 0)) < 0) { lr_printf("movie", "create %08x", r); stream_close(); return -1; }
	created = 1;
	SceInt32 off = 0, size = 0;
	if ((r = sceMpegQueryStreamOffset(&mpeg, hdr, &off)) < 0 || (unsigned)off != data_off) { lr_printf("movie", "stream offset %08x (%d)", r, (int)off); stream_close(); return -1; }
	if ((r = sceMpegQueryStreamSize(hdr, &size)) < 0) { lr_printf("movie", "stream size %08x", r); stream_close(); return -1; }
	video = sceMpegRegistStream(&mpeg, 0, 0);
	if (!video) { lr_line("movie", "no video stream"); stream_close(); return -1; }
	es = sceMpegMallocAvcEsBuf(&mpeg);
	if (!es) { lr_line("movie", "no es buffer"); stream_close(); return -1; }
	if ((r = sceMpegInitAu(&mpeg, es, &au)) < 0) { lr_printf("movie", "au init %08x", r); stream_close(); return -1; }
	SceMpegAvcMode mode = { -1, PSP_DISPLAY_PIXEL_FORMAT_8888 };
	if ((r = sceMpegAvcDecodeMode(&mpeg, &mode)) < 0) { lr_printf("movie", "decode mode %08x", r); stream_close(); return -1; }
	got_au = 0; poisoned = 0; open_ = 1;
	if (vn_movie_stats.opens++ < 3) lr_printf("movie", "open %s %dx%d packs=%d ring_kb=%d ctx_kb=%d", path_, vw, vh, packs, rs / 1024, cs / 1024);
	return 0;
}

/* 1 = picture written, 0 = nothing yet, -1 = end of stream, -2 = error */
static int stream_step(void *dst) {
	int avail = sceMpegRingbufferAvailableSize(&ring);
	if (avail < 0) { lr_printf("movie", "ring available %08x", avail); poisoned = 1; return -2; }
	if (avail > 0 && next_pack < packs) {
		int req = avail > 32 ? 32 : avail, left = packs - next_pack;
		if (req > left) req = left;
		step = 1; int r = sceMpegRingbufferPut(&ring, req, avail); step = 0;
		if (r < 0) { lr_printf("movie", "ring put %08x", r); poisoned = 1; return -2; }
	}
	SceInt32 unk = 0;
	step = 2; int r = sceMpegGetAvcAu(&mpeg, video, &au, &unk); step = 0;
	if (r == (int)NO_DATA) {
		avail = sceMpegRingbufferAvailableSize(&ring);
		if (avail < 0) { poisoned = 1; return -2; }
		if (next_pack >= packs && (avail == RING_PACKETS || (got_au && au.iDts == 0xFFFFFFFFu))) return got_au ? -1 : -2;
		return 0;
	}
	if (r < 0) { lr_printf("movie", "au %08x", r); poisoned = 1; return -2; }
	got_au = 1;
	void *p = dst; SceInt32 status = 0;
	unsigned t0 = sceKernelGetSystemTimeLow();
	status = 0;
	step_t = sceKernelGetSystemTimeLow(); step = 3; r = sceMpegAvcDecode(&mpeg, &au, STRIDE, &p, &status); step = 0;
	unsigned dt = sceKernelGetSystemTimeLow() - t0;
	if (dt > vn_movie_stats.max_decode_us) vn_movie_stats.max_decode_us = dt;
	if (r < 0) { lr_printf("movie", "decode %08x", r); poisoned = 1; return -2; }
	static int zero_run;            /* a firmware that never reports the status: after 8 silent decodes trust every one */
	if (status) { zero_run = 0; return 1; }
	return ++zero_run > 8 ? 1 : 0;   /* the decoder may hold the first picture back: only a written picture is published */
}

static int thread_main(SceSize a, void *b) {
	(void)a; (void)b;
	if (stream_open() < 0) { stream_close(); st = VN_MOVIE_FAILED; return 0; }
	{	/* what this open took from the user partition (module load, sceMpegInit, the es buffer, this stack) */
		unsigned f = free_kb(), c = open_free_kb > f ? open_free_kb - f : 0;
		if (c > cost_kb) cost_kb = c;
		if (vn_movie_stats.opens <= 3) lr_printf("movie", "open took %u KB of user memory, free_kb=%u", c, f);
	}
	unsigned start = ms(); int paced = 0;
	while (!quit) {
		if ((unsigned long long)paced * ticks >= (unsigned long long)(ms() - start) * 90) { sceKernelDelayThread(2000); continue; }
		SceUInt wait = 50000;
		step = 4; if (sceKernelWaitSema(free_sema, 1, &wait) < 0) { step = 0; continue; } step = 0;
		if (quit) break;
		int r = stream_step(frame[write_i]);
		if (r > 0) {
			ready = frame[write_i]; write_i ^= 1; paced++; vn_movie_stats.frames++;
			if (paced > 1 && (unsigned long long)(paced - 1) * ticks + 9000 < (unsigned long long)(ms() - start) * 90) vn_movie_stats.late++;
			continue;
		}
		sceKernelSignalSema(free_sema, 1);
		if (r == 0) { sceKernelDelayThread(1000); continue; }
		if (r == -2 || paced == 0) { st = VN_MOVIE_FAILED; break; }
		if (!loop_) { st = VN_MOVIE_ENDED; break; }
		vn_movie_stats.loops++;
		if (stream_open() < 0) { st = VN_MOVIE_FAILED; break; }
		start = ms(); paced = 0;
	}
	if (vn_movie_stats.opens <= 3) lr_printf("movie", "thread end st=%d frames=%u", st, vn_movie_stats.frames);
	stream_close();
	finished = 1;
	return 0;
}

/* stop without waiting (a frame must not stall on the decoder's teardown); vn_movie_poll reaps the thread */
void vn_movie_stop(void) {
	if (th < 0) { vn_movie_close(); return; }
	quit = 1; closing = 1;
	if (free_sema >= 0) sceKernelSignalSema(free_sema, 1);
	ready = shown_frame = NULL; st = VN_MOVIE_NONE;
}
void vn_movie_poll(void) { if (closing && finished) vn_movie_close(); }

int vn_movie_open(const char *path, int loop, unsigned frame_ticks) {
	vn_movie_close();
	if (disabled) { st = VN_MOVIE_FAILED; return -1; }
	snprintf(path_, sizeof path_, "%s", path);
	base_off = 0;
	if (path[0] == '@') {
		unsigned off, sz; char real[300];
		if (sscanf(path + 1, "%u %u %299[^\n]", &off, &sz, real) != 3) return -1;
		fd = sceIoOpen(real, PSP_O_RDONLY, 0); base_off = off;
	} else fd = sceIoOpen(path, PSP_O_RDONLY, 0);
	if (fd < 0) { lr_printf("movie", "cannot open %s", path); st = VN_MOVIE_FAILED; return -1; }
	sceIoLseek32(fd, base_off, PSP_SEEK_SET);
	if (sceIoRead(fd, hdr, PACK) != PACK || memcmp(hdr, "PSMF", 4)) { lr_printf("movie", "not a PSMF: %s", path); sceIoClose(fd); fd = -1; st = VN_MOVIE_FAILED; return -1; }
	data_off = be32(hdr + 8); data_size = be32(hdr + 12);
	vw = hdr[0x8E] * 16; vh = hdr[0x8F] * 16;
	if (data_off != PACK || data_size % PACK || vw <= 0 || vw > STRIDE || vh <= 0 || vh > 272) { lr_printf("movie", "bad PSMF header %s", path); sceIoClose(fd); fd = -1; st = VN_MOVIE_FAILED; return -1; }
	packs = data_size / PACK; loop_ = loop; ticks = frame_ticks ? frame_ticks : 3003;
	if (!frame[0]) { frame[0] = memalign(64, STRIDE * 272 * 4); frame[1] = memalign(64, STRIDE * 272 * 4); }
	if (!frame[0] || !frame[1]) { free(frame[0]); free(frame[1]); frame[0] = frame[1] = NULL; sceIoClose(fd); fd = -1; return -1; }
	memset(frame[0], 0, STRIDE * 272 * 4); memset(frame[1], 0, STRIDE * 272 * 4);   /* never show the previous movie's pictures */
	sceKernelDcacheWritebackInvalidateRange(frame[0], STRIDE * 272 * 4); sceKernelDcacheWritebackInvalidateRange(frame[1], STRIDE * 272 * 4);
	write_i = 0; ready = NULL; shown_frame = NULL; quit = 0; finished = 0; st = VN_MOVIE_PLAYING;
	open_free_kb = free_kb();
	free_sema = sceKernelCreateSema("vn movie", 0, 1, 2, NULL);
	th = sceKernelCreateThread("vn movie", thread_main, 0x22, 0x10000, PSP_THREAD_ATTR_USER, NULL);
	if (free_sema < 0 || th < 0 || sceKernelStartThread(th, 0, NULL) < 0) { lr_line("movie", "thread start failed"); vn_movie_close(); st = VN_MOVIE_FAILED; return -1; }
	return 0;
}

void *vn_movie_frame(int *w, int *h, int *stride) {
	if (st == VN_MOVIE_NONE) return NULL;
	void *p = ready;
	if (p) { ready = NULL; shown_frame = p; sceKernelSignalSema(free_sema, 1); }   /* frees the one drawn last frame */
	*w = vw; *h = vh; *stride = STRIDE;
	return shown_frame;
}

int vn_movie_state(void) { return st; }

void vn_movie_close(void) {
	closing = 0;
	if (th >= 0) {
		quit = 1;
		if (free_sema >= 0) sceKernelSignalSema(free_sema, 1);
		SceUInt t = 8000000; unsigned tc = sceKernelGetSystemTimeLow() / 1000;
		if (sceKernelWaitThreadEnd(th, &t) < 0) {      /* stuck inside the firmware: leave it, no more movies */
			lr_printf("movie", "close asked at %u ms", tc);
			lr_printf("movie", "decode thread stuck (step %d since %u ms, now %u ms, frames %u, quit seen=%d); movies off", step, step_t / 1000, sceKernelGetSystemTimeLow() / 1000, vn_movie_stats.frames, quit);
			disabled = 1; th = -1; free_sema = -1; fd = -1; ready = shown_frame = NULL; st = VN_MOVIE_NONE;
			frame[0] = frame[1] = NULL;
			return;
		}
		sceKernelDeleteThread(th); th = -1;
	}
	if (free_sema >= 0) { sceKernelDeleteSema(free_sema); free_sema = -1; }
	if (fd >= 0) { sceIoClose(fd); fd = -1; }
	ready = shown_frame = NULL; st = VN_MOVIE_NONE;
}

void vn_movie_release_buffers(void) { vn_movie_close(); free(frame[0]); free(frame[1]); frame[0] = frame[1] = NULL; }   /* ring/context stay */
/* memory floor: with no movie playing, give the user memory of the movie decoder back (sceMpegFinish, the MPEGBASE
 * module; AVCODEC stays: the audio decoders use it). The next movie loads them again. 1 = something was freed. */
int vn_movie_unload(void) {
	if (th >= 0 || closing || disabled || poisoned || !modules) return 0;
	if (open_) stream_close();
	if (mpeg_inited) { sceMpegFinish(); mpeg_inited = 0; }
	int r = sceUtilityUnloadModule(PSP_MODULE_AV_MPEGBASE);
	modules = 0;
	lr_printf("movie", "unloaded (mpegbase %08x)", r);
	return 1;
}
/* user memory a movie start needs: what the largest open took, or a guess before the first one */
unsigned vn_movie_need_kb(void) { return cost_kb ? cost_kb + 32 : modules ? 128 : 512; }
int vn_movie_loaded(void) { return modules; }
