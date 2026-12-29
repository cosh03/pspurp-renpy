/* VN audio for the PSPURP Ren'Py player. MIT.
 * Two sceMp3 streams (0 = music 44.1 kHz stereo, 1 = voice 22.05 kHz mono), each with its own decoder thread,
 * playlist (play/queue lists, loop over the list; items may be parts of a file, vn_aspec.h), fade ramps and
 * sleep/resume recovery (reopen the file at the last decoded sample). Sound effects: whole s16 clips in RAM
 * (11 / 22 / 44.1 kHz, mono or stereo). One output thread mixes everything into a 44.1 kHz stereo sceAudioSRC
 * channel (arithmetic: vn_mix.h). */
#include <pspkernel.h>
#include <pspsdk.h>
#include <pspaudio.h>
#include <pspmp3.h>
#include <psputility.h>
#include <psprtc.h>
#include <string.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include "vn_audio.h"
#include "vn_mix.h"
#include <limits.h>
#include "lastrun.h"
#include "vn_mem.h"

#define BLOCK 1024
#define RATE 44100
#define MAXLIST 16
#define PATHLEN 200

VnAudioStats vn_audio_stats;
/* debug: raw PCM dumps (decoded per stream as sceMp3 returns it, and the final mix) */
static SceUID dump_fd[3] = { -1, -1, -1 }; static volatile unsigned dump_blocks;
void vn_audio_dump(const char *dir, unsigned seconds) {
	static const char *nm[3] = { "dump_music.raw", "dump_voice.raw", "dump_mix.raw" };
	char p[300];
	for (int i = 0; i < 3; i++) { snprintf(p, sizeof p, "%s/%s", dir, nm[i]); dump_fd[i] = sceIoOpen(p, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777); }
	dump_blocks = seconds * RATE / BLOCK;
}
volatile int vn_suspending;
volatile unsigned vn_resume_gen;
static volatile int term, ready;
static SceUID out_th = -1;
static char status[160] = "audio off";
const char *vn_audio_status(void) { return status; }
const char *vn_audio_debug(int k);

typedef struct {
	const char *name;
	/* request mailbox (main thread -> decoder), guarded by req_sema */
	SceUID req_sema, wake;
	volatile unsigned req_gen, req_done;        /* requests queued / taken: processed in order (play then queue) */
	struct { int kind, fadein, fadeout, loop, n; char list[MAXLIST][PATHLEN]; } req[4];
	/* decoder-owned */
	char list[MAXLIST][PATHLEN]; int n, idx, loop;
	int loop_from, looped, empty;   /* a loop goes back to this item (a queued list: not to the track before it); on the second round: items start at their loop point; items in a row without a sample */
	ASpec spec; int gain_item;      /* list[idx]'s "<from .. to .. loop ..>"; its volume (Q12) */
	int silent;                     /* "<silence N>": no file, zeros */
	SceUID fd; int h, ch, rate, kbps;
	int start, end;                 /* stream bytes (after ID3 and the Xing/Info tag frame) */
	unsigned lead, valid;           /* samples to drop at the start (encoder + decoder delay), then the sound's length; valid 0 = no LAME tag, not trimmed */
	int lo, hi;                     /* the samples of the decoded file to play (lead + spec), hi INT_MAX = to its end */
	/* what sceMp3 sees: leadin_n bytes of lead-in (a start inside the file, vn_mix.h), then the file from body on */
	unsigned char leadin[1100]; int leadin_n, body, hend;
	unsigned handle_frames;
	unsigned char *mp3buf; int mp3size; short *pcmbuf; int pcmsize;
	/* ring (stereo frames at the stream rate) */
	short *ring; int ring_frames; volatile int w, r, flush;
	volatile int playing, primed, ended, at_end;   /* at_end: every byte handed to sceMp3 (the ring only drains now) */
	volatile int gain, target, step;   /* 0..65536, ramped by the output thread */
	int cur;                           /* output thread: gain x volume (Q15) at the end of the last block, -1 = was silent */
	volatile int reopening;            /* the file is being reopened (wake / dead handle): an empty ring is no dropout of normal play */
	volatile int vol;                  /* 0..100 */
	volatile unsigned rate_live;       /* rate of the data in the ring */
	unsigned pos_frac;                 /* output resampler position (16.16) */
	SceUID th;
	int fails, rfails, dfails, trace_dec;
	int samp_base, resume_samp;     /* sample (per channel) at the handle's start (below 0: lead-in); where to resume after a wake */
	struct { unsigned at; int end; } seg[8]; unsigned nseg, wcount;   /* the last items in the ring: where each begins (samples written so far, wcount) and the file position it ended at */
	volatile int seg_lo, out_end, prev_end;   /* vn_stream_pos: this item's first sample, the last one in the ring, where the item before it ended */
	int skipping; unsigned skip_t0; int mid_fresh, mid_err;   /* reopened mid-file: not decoded yet; fallback skip from the start */         /* wake reopens without a decoded frame in between; transient read / decode errors in a row */
	int logged, logged_mem; char dbg[96]; volatile const char *dstep; volatile unsigned nreq, nopen, ndec; char hist[64];
} Stream;

static unsigned char __attribute__((aligned(64))) mbuf0[64 * 1024], mbuf1[32 * 1024];
static short __attribute__((aligned(64))) pbuf0[1152 * 2 * 2], pbuf1[1152 * 2 * 2];
static short ring0[RATE * 2 * 2], ring1[22050 * 2 * 2];
static Stream S[2];
#ifdef VN_SUSPEND_TEST
static volatile int fault_opens, fault_dead[2], fault_mid;   /* test: opens that fail (the Memory Stick right after a wake); reads on a dead file */
#endif

typedef struct { volatile const short *pcm; volatile int frames, pos, shift, ch, lp, gain, off; } Clip;     /* lp: loop frame (-1 = once); off: output frames cut off before the start (vn_clip_pos) */
static Clip clips[VN_CLIPS];
static volatile int clip_vol = 100;
static short __attribute__((aligned(64))) out_buf[2][BLOCK * 2];

static int used(Stream *s) { return (s->w - s->r + s->ring_frames) % s->ring_frames; }

static int mp3_frame_len(const unsigned char *h, int *kbps, int *sr_out) {
	static const short br1[16] = { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 };
	static const short br2[16] = { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0 };
	static const int sr1[3] = { 44100, 48000, 32000 };
	if (h[0] != 0xFF || (h[1] & 0xE0) != 0xE0) return 0;
	int ver = (h[1] >> 3) & 3, layer = (h[1] >> 1) & 3, bi = h[2] >> 4, si = (h[2] >> 2) & 3, pad = (h[2] >> 1) & 1;
	if (ver == 1 || layer != 1 || bi == 0 || bi == 15 || si == 3) return 0;
	int sr = sr1[si] >> (ver == 3 ? 0 : ver == 2 ? 1 : 2), br = (ver == 3 ? br1 : br2)[bi];
	if (kbps) *kbps = br;
	if (sr_out) *sr_out = sr;
	return (ver == 3 ? 144000 : 72000) * br / sr + pad;
}
/* first position >= at where two consecutive frame headers agree */
static int find_frame(Stream *s, int at) {
	static unsigned char b[2][4096];
	unsigned char *bb = b[s == &S[1]];
	for (int chunk = 0; chunk < 8 && at < s->end; chunk++, at += 2048) {
		if (sceIoLseek32(s->fd, at, PSP_SEEK_SET) < 0) return -1;
		int n = sceIoRead(s->fd, bb, 4096);
		if (n < 8) return -1;
		for (int i = 0; i < 2048 && i + 4 <= n; i++) {
			int len = mp3_frame_len(bb + i, NULL, NULL);
			if (len < 24 || i + len + 4 > n) continue;
			const unsigned char *nx = bb + i + len;
			if (mp3_frame_len(nx, NULL, NULL) && nx[1] == bb[i + 1] && (nx[2] & 0x0C) == (bb[i + 2] & 0x0C)) return at + i;
		}
	}
	return -1;
}

static int fill(Stream *s) {
	SceUChar8 *dst; SceInt32 towrite, pos;
	if (sceMp3GetInfoToAddStreamData(s->h, &dst, &towrite, &pos) < 0) return -1;
	if (towrite <= 0) return 0;
	/* never hand sceMp3 an empty block at the end of the stream (NotifyAddStreamData(0) aborted PPSSPP) */
	if (pos >= s->hend) { s->at_end = 1; return 0; }
	if (pos + towrite > s->hend) towrite = s->hend - pos;
#ifdef VN_SUSPEND_TEST
	if (fault_dead[s == &S[1]]) return -1;
#endif
	SceUInt32 t0 = sceKernelGetSystemTimeLow();
	int n0 = pos < s->leadin_n ? s->leadin_n - pos : 0;
	if (n0 > towrite) n0 = towrite;
	memcpy(dst, s->leadin + pos, n0);
	if (sceIoLseek32(s->fd, s->body + pos + n0 - s->leadin_n, PSP_SEEK_SET) < 0) return -1;
	int r = towrite > n0 ? sceIoRead(s->fd, dst + n0, towrite - n0) : 0;
	if (r >= 0) r += n0;
	if (r >= 0 && pos + r >= s->hend) s->at_end = 1;
	SceUInt32 dt = sceKernelGetSystemTimeLow() - t0;
	if (dt > vn_audio_stats.max_read_us) vn_audio_stats.max_read_us = dt;
	if (r <= 0) { if (r == 0) s->at_end = 1; return r < 0 ? -1 : 0; }
	return sceMp3NotifyAddStreamData(s->h, r);
}

static void s_close(Stream *s) {
#ifdef VN_SUSPEND_TEST
	fault_dead[s == &S[1]] = 0;
#endif
	if (s->h >= 0) { sceMp3ReleaseMp3Handle(s->h); s->h = -1; }
	if (s->fd >= 0) { sceIoClose(s->fd); s->fd = -1; }
	s->silent = 0;
}

#ifdef VN_SUSPEND_TEST
/* test: a sleep the decoders never saw: reads on their open files fail from now on, then opens fail for a while */
void vn_audio_fault(int open_fails) {
	fault_opens = open_fails; fault_mid = 8;
	for (int k = 0; k < 2; k++) if (S[k].fd >= 0) fault_dead[k] = 1;
}
#endif
static void seg_start(Stream *s) {
	if (s->nseg) s->seg[(s->nseg - 1) & 7].end = s->out_end;
	s->seg[s->nseg++ & 7].at = s->wcount;
	s->prev_end = s->out_end; s->seg_lo = s->out_end = s->lo - (int)s->lead;
}
/* the decoder is up to 2 s ahead of what is heard. Something is queued: items it has begun to decode, but that nobody
 * heard yet, go out of the ring again. 1 = there were some (the item heard is decoded to its end) */
static int unheard_drop(Stream *s) {
	unsigned heard = s->wcount - used(s), j = s->nseg;
	while (j > 1 && j + 7 > s->nseg && (int)(s->seg[(j - 1) & 7].at - heard) > 3 * BLOCK) j--;      /* (3 blocks: the output goes on meanwhile) */
	if (j == s->nseg) return 0;
	unsigned cut = s->wcount - s->seg[j & 7].at;
	s->w = (s->w - (int)cut + s->ring_frames) % s->ring_frames; s->wcount -= cut;
	s->out_end = s->seg[(j - 1) & 7].end; s->nseg = j;
	return 1;
}
/* opens list[idx]. at: the sample (of the decoded file) to go on with, -1 = the start of a play of the item (its
 * spec's from / loop point); whole: decode from the file's start, dropping what is before it (the slow way) */
static int s_open(Stream *s, int at, int whole) {
	const char *path = aspec_parse(s->list[s->idx], &s->spec);
	double g = s->spec.volume * 4096; s->gain_item = g > 65535 ? 65535 : (int)g;
	s->samp_base = 0; s->handle_frames = 0; s->at_end = 0; s->lead = s->valid = 0;
	if (s->spec.silence) {
		s->silent = 1; s->rate = RATE; s->ch = 2;
		s->lo = at >= 0 ? at : aspec_samples(aspec_start(&s->spec, s->looped), RATE);
		s->hi = aspec_samples(s->spec.to, RATE); s->samp_base = s->lo;
		if (at < 0) seg_start(s);
		return 0;
	}
#ifdef VN_SUSPEND_TEST
	if (fault_opens > 0) { fault_opens--; snprintf(status, sizeof status, "%s: open %s failed (test)", s->name, path); s->fd = -1; return -1; }
#endif
	unsigned base = 0, size = 0; char real[PATHLEN];          /* "@<offset> <size> <file>": a member of data.pak */
	if (path[0] == '@' && sscanf(path + 1, "%u %u %199[^\n]", &base, &size, real) == 3) path = real;
	s->fd = sceIoOpen(path, PSP_O_RDONLY, 0777);
	if (s->fd < 0) { snprintf(status, sizeof status, "%s: open %s failed", s->name, path); snprintf(s->dbg, sizeof s->dbg, "%s", status); s->fd = -1; return -1; }
	unsigned char hd[10];
	s->start = base;
	sceIoLseek32(s->fd, base, PSP_SEEK_SET);
	if (sceIoRead(s->fd, hd, 10) == 10 && !memcmp(hd, "ID3", 3))
		s->start = base + 10 + ((hd[6] & 0x7f) << 21 | (hd[7] & 0x7f) << 14 | (hd[8] & 0x7f) << 7 | (hd[9] & 0x7f)) + ((hd[5] & 0x10) ? 10 : 0);
	s->end = size ? (int)(base + size) : sceIoLseek32(s->fd, 0, PSP_SEEK_END);
	int f0 = find_frame(s, s->start);
	int sr = RATE;
	s->kbps = 0; s->lead = s->valid = 0;
	if (f0 >= 0) {
		unsigned char fh[512];
		sceIoLseek32(s->fd, f0, PSP_SEEK_SET);
		int n = sceIoRead(s->fd, fh, sizeof fh);
		if (n >= 4) {
			int len = mp3_frame_len(fh, &s->kbps, &sr);
			/* the tag frame holds no sound and may have another bit rate than the rest (56 in the converter's 48 kbit/s
			 * voice: a line went on 1/6 too far after a wake), so the stream starts behind it */
			if (vmx_mp3_tag(fh, n, ((fh[1] >> 3) & 3) == 3 ? 1152 : 576, &s->lead, &s->valid) && f0 + len + 4 <= s->end) {
				s->start = f0 + len;
				unsigned char *nx = fh + len;
				if (len + 4 > n) { nx = fh; sceIoLseek32(s->fd, s->start, PSP_SEEK_SET); if (sceIoRead(s->fd, fh, 4) != 4) nx = NULL; }
				if (nx) mp3_frame_len(nx, &s->kbps, NULL);
			}
		}
	}
	/* what to play of it */
	int spf = sr >= 32000 ? 1152 : 576;
	s->hi = s->valid ? (int)(s->lead + s->valid) : INT_MAX;
	if (s->spec.to >= 0) { int to = s->lead + aspec_samples(s->spec.to, sr); if (to < s->hi) s->hi = to; }
	s->lo = at >= 0 ? at : (int)s->lead + aspec_samples(aspec_start(&s->spec, s->looped), sr);
	if (at < 0) seg_start(s);
	/* where to start decoding: two frames before the first sample wanted (the decoder's overlap and filter state) */
	int k = whole || s->kbps <= 0 || f0 < 0 ? 0 : s->lo / spf - 2, leadf = 0;
	s->leadin_n = 0; s->body = s->start;
	if (k > 0) {
		double bpf = s->kbps * 125.0 * spf / sr;
		int f = k * bpf < s->end - s->start ? find_frame(s, s->start + (int)(k * bpf)) : -1;
		if (f > s->start) {
			static unsigned char back[2][2048]; unsigned char *b = back[s == &S[1]];
			int a = f - s->start > 1540 ? find_frame(s, f - 1540) : s->start, n = 0;
			if (a >= 0 && a <= f && sceIoLseek32(s->fd, a, PSP_SEEK_SET) >= 0) n = sceIoRead(s->fd, b, f - a + 4);
			if (n == f - a + 4) s->leadin_n = vmx_mp3_leadin(b, n, f - a, s->leadin, sizeof s->leadin, &leadf);
			s->body = f;
			s->samp_base = ((int)((f - s->start) / bpf + 0.5) - leadf) * spf;        /* CBR: a whole number of frames */
		} else s->lo = s->hi;                 /* it starts past the end of the file: nothing to play */
	}
	s->hend = s->leadin_n + s->end - s->body;
	SceMp3InitArg a;
	memset(&a, 0, sizeof a);
	a.mp3StreamStart = 0; a.mp3StreamEnd = s->hend;
	a.mp3Buf = s->mp3buf; a.mp3BufSize = s->mp3size;
	a.pcmBuf = (SceUChar8 *)s->pcmbuf; a.pcmBufSize = s->pcmsize;
	unsigned m0 = (unsigned)sceKernelTotalFreeMemSize() / 1024;
	s->h = sceMp3ReserveMp3Handle(&a);
	if (s->h < 0) { snprintf(status, sizeof status, "%s: reserve %08x", s->name, s->h); snprintf(s->dbg, sizeof s->dbg, "%s", status); s->h = -1; s_close(s); return -1; }
	fill(s);
	int r = sceMp3Init(s->h);
	if (r < 0) { snprintf(status, sizeof status, "%s: sceMp3Init %08x", s->name, r); snprintf(s->dbg, sizeof s->dbg, "%s", status); s_close(s); return -1; }
	if (s->nopen <= 2 && !s->logged_mem) { s->logged_mem = 1; unsigned f1 = (unsigned)sceKernelTotalFreeMemSize() / 1024; lr_printf("audio", "%s first handle d_kb=%+d free_kb=%u", s->name, (int)f1 - (int)m0, f1); }
	sceMp3SetLoopNum(s->h, 0);         /* the playlist loops, not the handle */
	s->ch = sceMp3GetMp3ChannelNum(s->h); if (s->ch < 1) s->ch = 2;
	s->rate = sceMp3GetSamplingRate(s->h); if (s->rate <= 0) s->rate = RATE;
	snprintf(status, sizeof status, "%s %d Hz %d ch %d kbps", s->name, s->rate, s->ch, s->kbps);
	return 0;
}

/* the sample to resume at: the next one not decoded yet */
static int mark(Stream *s) { int p = s->samp_base + (int)s->handle_frames; return s->resume_samp = p > s->lo ? p : s->lo; }

static void ramp(Stream *s, int target, int ms) {
	int blocks = ms * (RATE / BLOCK) / 1000;
	s->step = blocks > 0 ? 65536 / blocks + 1 : 65536;
	s->target = target;
}

static void wait_gain_zero(Stream *s, unsigned gen, int ms) {
	for (int t = 0; t < ms / 10 + 50 && s->gain > 0 && s->req_gen == gen && !term; t++) sceKernelDelayThread(10000);
}

static void flush_ring(Stream *s) {
	s->flush = 1;
	for (int t = 0; t < 100 && s->flush && !term; t++) sceKernelDelayThread(2000);
	s->primed = 0;
}

/* ---- wake trace: audio threads never write the log themselves (the card lock can be held for a second, or
 * for the whole sleep); they queue short lines here and the main thread logs them (vn_audio_trace_flush) */
#define TRN 32
static char tr_line[TRN][112]; static volatile unsigned tr_w, tr_r; static SceUID tr_sema = -1;
void vn_audio_tracef(const char *fmt, ...) {
	char b[112]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
	if (tr_sema >= 0) sceKernelWaitSema(tr_sema, 1, NULL);
	if (tr_w - tr_r < TRN) { unsigned ms = sceKernelGetSystemTimeLow() / 1000; snprintf(tr_line[tr_w % TRN], 112, "%u ms %s", ms, b); tr_w++; }
	if (tr_sema >= 0) sceKernelSignalSema(tr_sema, 1);
}
void vn_audio_trace_flush(void (*out)(const char *)) {
	while (tr_r != tr_w) { char b[112]; memcpy(b, tr_line[tr_r % TRN], 112); tr_r++; out(b); }
}
/* sleep detector, independent of the power callback (which may come late, or after the threads already ran into
 * dead handles): the RTC keeps counting through a sleep, the system timer does not. A jump of their difference
 * = the PSP slept. Returns the count of sleeps seen. */
static volatile unsigned sleeps_seen; static volatile int clk_init; static long long clk_off;
static unsigned sleep_check(void) {
	u64 tick; if (sceRtcGetCurrentTick(&tick) < 0) return sleeps_seen;
	long long rtc_us = (long long)(tick / (sceRtcGetTickResolution() / 1000000 ? sceRtcGetTickResolution() / 1000000 : 1));
	long long off = rtc_us - (long long)sceKernelGetSystemTimeWide();
	if (!clk_init) { clk_off = off; clk_init = 1; return sleeps_seen; }
	long long d = off - clk_off;
	if (d > 1500000 || d < -1500000) { clk_off = off; sleeps_seen++; vn_audio_tracef("sleep detected: clock jump %lld ms (suspending=%d resume_gen=%u)", d / 1000, vn_suspending, vn_resume_gen); }
	return sleeps_seen;
}

/* reopen list[idx] at sample at after a wake / a dead handle. Right after a wake the Memory Stick is not
 * ready yet on hardware (opens fail for a while): retry for up to 5 s instead of giving up (HW 2026-12-05: the
 * sound went on ~1 s from the ring after the wake, then silence; sounds started later worked). Waits out a sleep
 * that is still going on; stops early for a new request. 0 = open, -1 = gave up, 1 = a request came in. */
static int reopen_at(Stream *s, int at, int whole, unsigned gen) {
	unsigned t0 = sceKernelGetSystemTimeLow();
	s->reopening = 1;                        /* until the next decoded block (or a new request) */
	for (int t = 0; t < 150 && !term; t++) {           /* up to ~30 s: the stick can take long after a wake */
		while (vn_suspending && !term) sceKernelDelayThread(20000);
		if (s->req_gen != gen) { vn_audio_tracef("%s reopen: new request, stopped retrying", s->name); return 1; }
		vn_audio_stats.reopens++;
		if (s_open(s, at, whole) == 0) {
			vn_audio_tracef("%s reopened at sample %d (byte %d of %d) after %d tries %u ms, %d Hz ch=%d", s->name, at, s->body - s->start, s->end - s->start, t + 1, (sceKernelGetSystemTimeLow() - t0) / 1000, s->rate, s->ch);
			s->trace_dec = 3; s->mid_fresh = s->body > s->start; s->mid_err = 0; return 0;
		}
		if (t < 5 || t % 25 == 0) vn_audio_tracef("%s reopen try %d failed: %s", s->name, t + 1, status);
		sceKernelDelayThread(t < 20 ? 100000 : 250000);
	}
	vn_audio_tracef("%s reopen gave up: %s", s->name, status);
	return -1;
}

static inline short sat(int v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }

static int decoder_main(SceSize args, void *argp) {
	Stream *s = *(Stream **)argp;
	pspSdkDisableFPUExceptions();
	unsigned gen = 0, rgen = vn_resume_gen, wake_t = 0, sseen = sleeps_seen;
	int resume_at = -1;
	while (!term) {
		if (vn_suspending) {                     /* going to sleep: no I/O; the handles die with the sleep */
			if (s->h >= 0) { resume_at = mark(s); s->reopening = 1; s_close(s); vn_audio_tracef("%s closed for the sleep at %d (playing=%d)", s->name, resume_at, s->playing); }
			sceKernelDelayThread(20000); continue;
		}
		if (rgen != vn_resume_gen || sseen != sleep_check()) {
			vn_audio_tracef("%s wake: %s h=%d playing=%d resume_at=%d ring=%d", s->name, rgen != vn_resume_gen ? "resume callback" : "clock jump", s->h, s->playing, resume_at, used(s));
			rgen = vn_resume_gen; sseen = sleeps_seen;
			/* the sleep came before this thread saw vn_suspending (it was waiting / decoding): its file and sceMp3
			 * handle died with the sleep but are still "open" here -> the ring drained ~1 s, then silence
			 * (HW 2026-12-04, voice line). Reopen at the position reached, like a seen suspend. */
			wake_t = sceKernelGetSystemTimeLow(); if (!wake_t) wake_t = 1;
			if (resume_at < 0 && s->h >= 0) { resume_at = mark(s); s_close(s); }
			if (resume_at >= 0 && s->playing && reopen_at(s, resume_at, 0, s->req_gen) < 0) s->playing = 0;
			resume_at = -1;
			continue;
		}
		if (s->req_done != s->req_gen) {
			static char tmps[2][MAXLIST][PATHLEN];
			char (*tmp)[PATHLEN] = tmps[s == &S[1]];
			s->dstep = "req"; s->nreq++;
			sceKernelWaitSema(s->req_sema, 1, NULL);
			if (s->req_gen - s->req_done > 4) s->req_done = s->req_gen - 4;   /* overflow: oldest dropped */
			int slot = s->req_done % 4;
			int kind = s->req[slot].kind, fi = s->req[slot].fadein, fo = s->req[slot].fadeout, loop = s->req[slot].loop, n = s->req[slot].n;
			memcpy(tmp, s->req[slot].list, sizeof s->req[slot].list);
			s->req_done++;
			gen = s->req_gen;
			{ int l = strlen(s->hist); if (l > 56) { memmove(s->hist, s->hist + 8, l - 7); l -= 8; } snprintf(s->hist + l, sizeof s->hist - l, "%c%d,", "PQS"[kind % 3], n); }
			sceKernelSignalSema(s->req_sema, 1);
			if (kind == VN_QUEUE && n && s->playing && (s->h >= 0 || s->silent) && unheard_drop(s)) {
				s_close(s);
			next_list:
				memcpy(s->list, tmp, sizeof s->list); s->n = n; s->idx = 0; s->loop = loop; s->loop_from = s->looped = s->empty = 0;
				s->playing = 1; if (s_open(s, -1, 0) < 0) s->playing = 0;
				s->mid_fresh = s->body > s->start && !s->silent; s->mid_err = 0;
				continue;
			}
			if (kind == VN_QUEUE && s->playing && (s->h >= 0 || s->silent)) {   /* keep the current track, replace what follows it; only the queued list loops */
				if (s->idx) memcpy(s->list[0], s->list[s->idx], PATHLEN);
				for (int i = 0; i < n && i + 1 < MAXLIST; i++) memcpy(s->list[i + 1], tmp[i], PATHLEN);
				s->n = n + 1 < MAXLIST ? n + 1 : MAXLIST; s->idx = 0; s->loop = loop; s->loop_from = 1; s->looped = 0;
				continue;
			}
			/* the track is over (it does not loop) but for what the ring holds, or the decoder is past the item heard */
			if (kind == VN_QUEUE && n && s->ended && used(s) > BLOCK) { s->ended = 0; goto next_list; }
			if ((s->h >= 0 || s->silent) && fo > 0) { ramp(s, 0, fo); wait_gain_zero(s, gen, fo); }
			s->dstep = "flush";
			s_close(s); flush_ring(s);
			s->playing = 0; s->ended = 0;
			s->dstep = "open"; s->nopen++;
			if (kind == VN_STOP || n == 0) { s->gain = s->target = 65536; continue; }
			memcpy(s->list, tmp, sizeof s->list); s->n = n; s->idx = 0; s->loop = loop; s->loop_from = s->looped = s->empty = 0;
			s->fails = 0; s->skipping = 0; s->reopening = 0; s->nseg = 0;
			if (s_open(s, -1, 0) == 0) {
				s->mid_fresh = s->body > s->start; s->mid_err = 0;
				s->dstep = "playing";
				s->playing = 1;
				if (fi > 0) { s->gain = 0; ramp(s, 65536, fi); } else s->gain = s->target = 65536;
			}
			continue;
		}
		if (s->h < 0 && !s->silent) { s->dstep = "idle"; sceKernelWaitSema(s->wake, 1, NULL); continue; }
		if (s->ring_frames - 1 - used(s) < 1152) { s->dstep = "full"; sceKernelDelayThread(8000); continue; }
		int past = s->lo >= s->hi || s->samp_base + (int)s->handle_frames >= s->hi;     /* only the encoder's padding (or what a "to" cuts off) is left */
		s->dstep = "read";
		int ferr = !past && !s->silent && sceMp3CheckStreamDataNeeded(s->h) > 0 && fill(s) < 0;
		short *pcm = NULL; int bytes = 0;
		SceUInt32 t0 = sceKernelGetSystemTimeLow();
		s->dstep = "decode";
		if (s->silent) { if (!past) { pcm = s->pcmbuf; bytes = 1152 * 4; memset(pcm, 0, bytes); } }
		else if (!ferr && !past) { bytes = sceMp3Decode(s->h, &pcm); s->ndec++; }
		SceUInt32 dt = sceKernelGetSystemTimeLow() - t0;
		if (dt > vn_audio_stats.max_decode_us) vn_audio_stats.max_decode_us = dt;
		/* errors. 0x80671402 is the hardware's "no more data" (end of the track, PPSSPP returns 0 there): always
		 * the end. While the PSP sleeps / wakes (vn_suspending), or within 5 s after a wake, the file and the
		 * sceMp3 handle are dead: reopen at the position reached (the error can come before the resume is
		 * signalled). Any other error is treated as transient (a PSPLink scrshot or a USB transfer stalls the
		 * Memory Stick / Media Engine for a moment): keep the handle, wait and try again; only an error that
		 * lasts (reads 2 s, decodes 10 tries) ends the track as before. */
#ifdef VN_SUSPEND_TEST
		if (fault_mid > 0 && s->mid_fresh && !ferr) { fault_mid--; bytes = (int)0x80671402; }
#endif
		/* reopened mid-file (after a wake): the PSP's decoder can refuse to start there (HW 2026-12-05: the first
		 * decode after the reopen gave 0x80671402 and the line ended). Not the end of the track: try again, then
		 * reopen at the file start and skip (decode without playing) to the position reached. */
		if (s->mid_fresh && !ferr && !past && bytes <= 0 && s->body < s->end - 4096) {
			if (++s->mid_err <= 3) { vn_audio_tracef("%s decode %08x after a mid-file reopen: try again", s->name, (unsigned)bytes); sceKernelDelayThread(5000); continue; }
			int target = mark(s);
			vn_audio_tracef("%s mid-file start refused: from the file start, skipping to sample %d", s->name, target);
			s_close(s);
			int rr = reopen_at(s, target, 1, s->req_gen);
			if (rr < 0) s->playing = 0;
			else if (rr == 0) { s->skipping = 1; s->skip_t0 = sceKernelGetSystemTimeLow(); }
			continue;
		}
		if (bytes > 0) s->mid_fresh = 0;
		int eot = !ferr && (bytes == 0 || bytes == (int)0x80671402 || (bytes < 0 && s->at_end));
		if (s->trace_dec > 0) { s->trace_dec--; vn_audio_tracef("%s decode after reopen: %d%s", s->name, ferr ? -1 : bytes, ferr ? " (read error)" : ""); }
		if (ferr || (bytes < 0 && !eot)) {
			if (sseen != sleep_check()) continue;     /* the PSP slept: the wake path above reopens at the position */
			int wake = vn_suspending || (wake_t && sceKernelGetSystemTimeLow() - wake_t < 15000000);
			int n = ferr ? ++s->rfails : ++s->dfails;
			if (n == 1) vn_audio_tracef("%s %s error %08x at %u frames%s", s->name, ferr ? "read" : "decode", ferr ? 0 : (unsigned)bytes, s->handle_frames, wake ? " (wake)" : "");
			if (vn_suspending) { resume_at = mark(s); s_close(s); continue; }   /* reopened on the resume */
			int at = mark(s);
			if (wake && s->fails < 3) { s_close(s); s->fails++; if (reopen_at(s, at, 0, s->req_gen) < 0) s->playing = 0; rgen = vn_resume_gen; continue; }
			if (ferr ? n <= 100 : n <= 10) { sceKernelDelayThread(ferr ? 20000 : 10000); continue; }   /* transient: same handle again */
			/* an error that stays: reopen once at the position reached (a handle that died without a sleep we
			 * could see), then the old behaviour (read error: stop; decode error: end of the track) */
			if (s->fails < 1 && s->body < s->end - 4096) { s_close(s); s->fails++; s->rfails = s->dfails = 0; if (reopen_at(s, at, 0, s->req_gen) < 0) s->playing = 0; continue; }
			if (ferr) { snprintf(status, sizeof status, "%s read error", s->name); vn_audio_tracef("%s", status); s_close(s); s->playing = 0; continue; }
			vn_audio_tracef("%s decode error stays: end of the track", s->name);
			eot = 1;
		}
		s->rfails = s->dfails = 0;
		if (bytes > 0) s->fails = 0;
		if (eot) {                               /* end of this track: next one in the list */
			s->dstep = "next";
			s_close(s);
			if (s->idx + 1 < s->n) s->idx++;
			else if (s->loop && s->loop_from < s->n) { s->idx = s->loop_from; s->looped = 1; vn_audio_stats.loops++; }
			else { s->playing = 0; s->ended = 1; continue; }
			if (++s->empty > s->n + 1 || s_open(s, -1, 0) < 0) s->playing = 0;      /* (a whole round without a sound: a loop of nothing) */
			else { s->mid_fresh = s->body > s->start && !s->silent; s->mid_err = 0; }
			continue;
		}
		if (dump_blocks && dump_fd[s == &S[1]] >= 0 && lr_io_lock(100000)) { lr_guarded_write(dump_fd[s == &S[1]], pcm, bytes, 1 << 16, 64 << 20, "audio dump"); lr_io_unlock(); }
		if (vn_audio_stats.decoded == 0 || (s == &S[1] && !s->logged)) { s->logged = 1; snprintf(s->dbg, sizeof s->dbg, "%s: %d Hz ch=%d bytes=%d first decode", s->name, s->rate, s->ch, bytes); }
		/* sceMp3Decode always returns interleaved 16-bit STEREO, also for mono files (mono read as mono played
		 * every voice line at half speed with L/R samples interleaved: the "scrambled" voice) */
		int frames = bytes / 4, w = s->w;
		if (s->skipping) {         /* the skip fallback: decoded, not played, up to the position (at most 1.5 s of work after a wake) */
			int at = s->samp_base + (int)s->handle_frames; unsigned us = sceKernelGetSystemTimeLow() - s->skip_t0;
			if (at + frames <= s->lo && us < (wake_t ? 1500000u : 6000000u)) { s->handle_frames += frames; continue; }
			vn_audio_tracef("%s skipped to sample %d of %d in %u ms", s->name, at, s->lo, us / 1000);
			if (at + frames <= s->lo) s->lo = at;
			s->skipping = 0;
		}
		s->rate_live = s->rate;
		/* only the sound goes into the ring, not the encoder's delay and padding: a loop used to pause ~50 ms */
		int skip, take = vmx_trim(s->samp_base + (int)s->handle_frames, frames, s->lo, s->hi, &skip), got = take;
		pcm += skip * 2;
		if (s->gain_item != 4096) for (int i = 0; i < take * 2; i++) pcm[i] = sat(((int)pcm[i] * s->gain_item) >> 12);
		while (take > 0) {
			int n = s->ring_frames - w < take ? s->ring_frames - w : take;
			memcpy(s->ring + w * 2, pcm, n * 4);
			pcm += n * 2; take -= n; w += n; if (w >= s->ring_frames) w = 0;
		}
		s->wcount += got;
		if (got > 0) { s->out_end = s->samp_base + (int)s->handle_frames + skip + got - (int)s->lead; s->empty = 0; }
		s->w = w; s->reopening = 0;
		s->handle_frames += frames;
		vn_audio_stats.decoded += frames;
	}
	s_close(s);
	return 0;
}


static int output_main(SceSize args, void *argp) {
	if (sceAudioSRCChReserve(BLOCK, RATE, 2) < 0) { snprintf(status, sizeof status, "sceAudioSRCChReserve failed"); return 0; }
	static int mix[BLOCK * 2];
	int cur = 0, clip_cur = -1;
	unsigned dry[2] = { 0, 0 };                                    /* blocks of silence since a dropout */
	while (!term) {
		if (vn_suspending) { sceKernelDelayThread(10000); continue; }
		SceUInt32 mt = sceKernelGetSystemTimeLow();
		memset(mix, 0, sizeof mix);
		for (int k = 0; k < 2; k++) {
			Stream *s = &S[k];
			int flushed = s->flush;                                   /* another track / stop: not a dropout */
			if (flushed) { if (s->playing) vn_audio_stats.changes++; s->r = s->w; s->pos_frac = 0; s->flush = 0; }
			int avail = used(s);
			unsigned rate = s->rate_live ? s->rate_live : RATE;
			unsigned step = (unsigned)((rate << 16) / RATE);          /* source frames per output frame, 16.16 */
			int need = (int)(((unsigned long long)BLOCK * step + s->pos_frac) >> 16) + 1;
			int gate = vmx_gate(&s->primed, s->playing, flushed, avail, need, (int)rate / 4);     /* prebuffer 0.25 s after a start / resume */
			/* a fade-in waits for the sound to start; a fade-out always runs (the decoder waits for its end) */
			int g0 = s->gain, g = g0;
			if (g < s->target) { if (gate == VMX_PLAY) { g += s->step; if (g > s->target) g = s->target; } }
			else if (g > s->target) { g -= s->step; if (g < s->target) g = s->target; }
			s->gain = g;
			if (gate == VMX_DROPOUT) {
				if (s->reopening) vn_audio_stats.wake_gaps++;
				else {
					vn_audio_stats.underruns++; if (k) vn_audio_stats.voice_underruns++;
					dry[k] = 1;
					if (vn_audio_stats.underruns <= 12) vn_audio_tracef("%s dropout %u: decoder in %s, longest read %u us, decode %u us", s->name, vn_audio_stats.underruns, s->dstep ? s->dstep : "-", vn_audio_stats.max_read_us, vn_audio_stats.max_decode_us);
				}
			}
			if (flushed || !s->playing || gate == VMX_PLAY) dry[k] = 0;
			if (dry[k]) vn_audio_stats.gap_blocks++;
			if (gate != VMX_PLAY) { s->cur = -1; continue; }
			int v0 = s->cur, v1 = (g >> 1) * s->vol / 100;
			if (v0 < 0 || flushed) v0 = (g0 >> 1) * s->vol / 100;       /* a sound that starts: at its own level, not up from the last one's */
			int took = vmx_stream(mix, BLOCK, s->ring, s->ring_frames, s->r, avail, &s->pos_frac, step, v0, v1);
			s->cur = avail ? v1 : -1;
			s->r = (s->r + took) % s->ring_frames;
		}
		int cv1 = clip_vol * 32768 / 100, cv0 = clip_cur < 0 ? cv1 : clip_cur;
		clip_cur = cv1;
		for (int c = 0; c < VN_CLIPS; c++) {
			Clip *k = &clips[c];
			const short *p = (const short *)k->pcm;
			if (!p) continue;
			int kg = k->gain, pos = vmx_clip(mix, BLOCK, p, k->frames, k->pos, k->shift, k->ch, k->lp, (cv0 * kg) >> 12, (cv1 * kg) >> 12);
			if (pos < 0) k->pcm = NULL; else k->pos = pos;
		}
		short *o = out_buf[cur];
		for (int i = 0; i < BLOCK * 2; i++) o[i] = sat(mix[i]);
		mt = sceKernelGetSystemTimeLow() - mt;
		vn_audio_stats.mix_us += mt; if (mt > vn_audio_stats.max_mix_us) vn_audio_stats.max_mix_us = mt;
		vn_audio_stats.blocks++;
		if (dump_blocks) {
			if (dump_fd[2] >= 0 && lr_io_lock(100000)) { lr_guarded_write(dump_fd[2], o, BLOCK * 4, 1 << 16, 64 << 20, "audio dump"); lr_io_unlock(); }
			if (--dump_blocks == 0) for (int i = 0; i < 3; i++) if (dump_fd[i] >= 0) { sceIoClose(dump_fd[i]); dump_fd[i] = -1; }
		}
		int orr = sceAudioSRCOutputBlocking(PSP_AUDIO_VOLUME_MAX, o);
		if (orr < 0) {          /* the output channel did not survive a sleep: reserve it again */
			static unsigned nerr; if (nerr++ < 8) vn_audio_tracef("audio out error %08x: channel reserved again", (unsigned)orr);
			sceAudioSRCChRelease(); sceKernelDelayThread(20000);
			int rr = sceAudioSRCChReserve(BLOCK, RATE, 2); if (rr < 0 && nerr < 8) vn_audio_tracef("audio out reserve %08x", (unsigned)rr);
		}
		sleep_check();
		cur ^= 1;
	}
	sceAudioSRCChRelease();
	return 0;
}

static void s_init(Stream *s, const char *name, unsigned char *mb, int ms, short *pb, int ps, short *ring, int rf, int prio) {
	memset(s, 0, sizeof *s);
	s->name = name; s->h = -1; s->fd = -1; s->mp3buf = mb; s->mp3size = ms; s->pcmbuf = pb; s->pcmsize = ps;
	s->ring = ring; s->ring_frames = rf; s->gain = s->target = s->step = 65536; s->vol = 100;
	s->req_sema = sceKernelCreateSema("vn req", 0, 1, 1, NULL);
	s->wake = sceKernelCreateSema("vn wake", 0, 0, 1, NULL);
	static Stream *argv[2]; argv[s == &S[1]] = s;
	s->th = sceKernelCreateThread(name, decoder_main, prio, 0x8000, PSP_THREAD_ATTR_USER, NULL);
	if (s->th >= 0) sceKernelStartThread(s->th, sizeof(Stream *), &argv[s == &S[1]]);
}

int vn_audio_init(void) {
	int r = sceUtilityLoadModule(PSP_MODULE_AV_AVCODEC);
	vm_note(r == (int)0x80020139 ? "avcodec (already loaded)" : "avcodec");
	if (r < 0 && r != (int)0x80020139) { snprintf(status, sizeof status, "avcodec %08x", r); return -1; }
	r = sceUtilityLoadModule(PSP_MODULE_AV_MP3);
	vm_note(r == (int)0x80020139 ? "mp3 module (already loaded)" : "mp3 module");
	if (r < 0 && r != (int)0x80020139) { snprintf(status, sizeof status, "mp3 module %08x", r); return -1; }
	if ((r = sceMp3InitResource()) < 0) { snprintf(status, sizeof status, "sceMp3InitResource %08x", r); return -1; }
	vm_note("sceMp3InitResource");
	tr_sema = sceKernelCreateSema("vn trace", 0, 1, 1, NULL);
	sleep_check();
	/* decoders above the main thread (0x20): file reads for audio win over image loading */
	s_init(&S[0], "music", mbuf0, sizeof mbuf0, pbuf0, sizeof pbuf0, ring0, RATE * 2, 0x16);
	s_init(&S[1], "voice", mbuf1, sizeof mbuf1, pbuf1, sizeof pbuf1, ring1, 22050 * 2, 0x17);
	out_th = sceKernelCreateThread("vn audio out", output_main, 0x12, 0x4000, PSP_THREAD_ATTR_USER, NULL);
	if (out_th >= 0) sceKernelStartThread(out_th, 0, NULL);
	vm_note("audio threads");
	ready = 1;
	snprintf(status, sizeof status, "audio ready");
	return 0;
}

void vn_stream_request(int st, int kind, const char *const *paths, int n, int fadein_ms, int fadeout_ms, int loop) {
	if (!ready || st < 0 || st > 1) return;
	Stream *s = &S[st];
	sceKernelWaitSema(s->req_sema, 1, NULL);
	int slot = s->req_gen % 4;
	s->req[slot].kind = kind; s->req[slot].fadein = fadein_ms; s->req[slot].fadeout = fadeout_ms; s->req[slot].loop = loop;
	s->req[slot].n = n > MAXLIST ? MAXLIST : n;
	for (int i = 0; i < s->req[slot].n; i++) snprintf(s->req[slot].list[i], PATHLEN, "%s", paths[i]);
	s->req_gen++;
	sceKernelSignalSema(s->req_sema, 1);
	sceKernelSignalSema(s->wake, 1);
}
int vn_stream_playing(int st) { return ready && S[st].playing; }
void vn_audio_volumes(int music, int sfx, int voice) { S[0].vol = music; S[1].vol = voice; clip_vol = sfx; }

/* seconds into the file of what is heard now, < 0 = nothing plays */
double vn_stream_pos(int st) {
	if (!ready) return -1;
	Stream *s = &S[st];
	if (!s->playing && !used(s)) return -1;
	int p = s->out_end - used(s);
	if (p < s->seg_lo) p = s->prev_end - (s->seg_lo - p);             /* the ring still holds the end of the item before (or of the last round) */
	return (double)(p > 0 ? p : 0) / (s->rate > 0 ? s->rate : RATE);
}

/* a: the item's "<from .. to .. loop ..>"; loop: it repeats; looped: this is not its first round */
void vn_clip_play(int ch, const short *pcm, int samples, int fmt, const ASpec *a, int loop, int looped) {
	int nch = fmt & VN_CLIP_STEREO ? 2 : 1, frames = samples / nch;
	if (ch < 0 || ch >= VN_CLIPS || frames <= 0) return;
	Clip *k = &clips[ch];
	int shift = (fmt & 3) == VN_CLIP_11K ? 2 : (fmt & 3) == VN_CLIP_44K ? 0 : 1, rate = RATE >> shift, off = 0;
	int lo = aspec_samples(aspec_start(a, looped), rate), hi = a->to >= 0 ? aspec_samples(a->to, rate) : INT_MAX, lp = loop ? aspec_samples(aspec_start(a, 1), rate) : -1;
	if ((fmt & VN_CLIP_CUT) && hi > frames) {        /* a long sound kept as a loop of its beginning: past that, the loop goes on */
		off = lo - lo % frames; lo -= off; hi = frames; if (loop) lp = 0;
	}
	if (hi > frames) hi = frames;
	k->pcm = NULL;
	if (lo >= hi) { if (lp < 0 || lp >= hi) return; lo = lp; }
	if (lp >= hi) lp = -1;
	double g = a->volume * 4096; if (g > 6144) g = 6144;            /* (1.5: what the mixer's 32 bits hold) */
	k->frames = hi; k->pos = lo << shift; k->ch = nch; k->lp = lp; k->shift = shift; k->gain = (int)g; k->off = off << shift;
	k->pcm = pcm;
}
void vn_clip_unloop(int ch) { if (ch >= 0 && ch < VN_CLIPS) clips[ch].lp = -1; }
double vn_clip_pos(int ch) { return ch >= 0 && ch < VN_CLIPS && clips[ch].pcm ? (double)(clips[ch].pos + clips[ch].off) / RATE : -1; }
int vn_clip_busy(int ch) { return ch >= 0 && ch < VN_CLIPS && clips[ch].pcm != NULL; }
void vn_clip_stop(int ch) { if (ch >= 0 && ch < VN_CLIPS) clips[ch].pcm = NULL; }

void vn_audio_shutdown(void) {
	if (!ready) return;
	term = 1;
	for (int k = 0; k < 2; k++) sceKernelSignalSema(S[k].wake, 1);
	SceUID th[3] = { S[0].th, S[1].th, out_th };        /* decoders release their sceMp3 handles on the way out */
	for (int i = 0; i < 3; i++) {
		if (th[i] < 0) continue;
		SceUInt t = 600000;
		if (sceKernelWaitThreadEnd(th[i], &t) < 0) sceKernelTerminateDeleteThread(th[i]); else sceKernelDeleteThread(th[i]);
	}
	/* no sceMp3TermResource here: we are about to exit / LoadExec (which frees it); on hardware it blocked once
	 * on an event flag when the player chain-loaded the launcher */
	ready = 0;
}

const char *vn_audio_debug(int k) {
	static char b[2][200]; Stream *s = &S[k & 1];
	snprintf(b[k & 1], sizeof b[0], "%s [step=%s req=%u open=%u dec=%u h=%d playing=%d reqs=%s]", s->dbg, s->dstep ? s->dstep : "-", s->nreq, s->nopen, s->ndec, s->h, s->playing, s->hist);
	return b[k & 1];
}
unsigned vn_audio_sleeps(void) { return sleeps_seen; }
const char *vn_audio_state(void) {
	static char b[200];
	snprintf(b, sizeof b, "music playing=%d primed=%d ring=%d h=%d gain=%d/%d dec=%u | voice playing=%d primed=%d ring=%d h=%d gain=%d/%d dec=%u | reopens=%u",
		S[0].playing, S[0].primed, used(&S[0]), S[0].h, S[0].gain, S[0].target, S[0].ndec, S[1].playing, S[1].primed, used(&S[1]), S[1].h, S[1].gain, S[1].target, S[1].ndec, vn_audio_stats.reopens);
	return b;
}
int vn_voice_opens(void) { return ready ? (int)S[1].nopen : 0; }
