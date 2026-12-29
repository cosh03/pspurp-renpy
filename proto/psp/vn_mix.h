#ifndef VN_MIX_H
#define VN_MIX_H
/* Pure sound arithmetic of vn_audio.c: no PSP headers, so tests/test_sound.py compiles it on the PC.
 * Gains are Q15 (32768 = unity) and run in a straight line over the block, sample by sample. */
#include <string.h>

/* ---- effects: s16 clips at 44.1 kHz >> shift, 1 or 2 channels. The samples in between come from a 4-point
 * interpolation (Catmull-Rom, quarter steps, /128); repeating samples mirrored the whole effect above its own band */
static const short vmx_cub[4][4] = { { 0, 128, 0, 0 }, { -9, 111, 29, -3 }, { -8, 72, 72, -8 }, { -3, 29, 111, -9 } };

static inline int vmx_at(const short *p, int i, int c, int ch, int frames, int lp) {    /* past the ends: the loop's other end, else silence */
	if (i < 0) { if (lp) return 0; i = frames - 1; }
	else if (i >= frames) { if (lp < 0) return 0; i = lp + (i - frames) % (frames - lp); }
	return p[i * ch + c];
}

/* adds n output frames of a clip to mix (stereo) from output position pos; returns the new position, -1 = played to its end.
 * lp: the frame it goes on with after its end, -1 = it plays once */
static int vmx_clip(int *mix, int n, const short *p, int frames, int pos, int shift, int ch, int lp, int g0, int g1) {
	int g = g0 << 8, dg = (g1 - g0) * 256 / n, c2 = ch == 2;
	if (frames <= 0) return -1;
	if (lp >= frames) lp = 0;
	for (int i = 0; i < n; i++, pos++, g += dg) {
		int s = pos >> shift, l, r, ph = (pos << (2 - shift)) & 3, v = g >> 8;
		if (s >= frames) { if (lp < 0) return -1; s = lp; pos = lp << shift; ph = 0; }
		if (!ph) { l = p[s * ch]; r = c2 ? p[s * 2 + 1] : l; }
		else {
			const short *k = vmx_cub[ph];
			if (s >= 1 && s + 2 < frames) {
				const short *q = p + (s - 1) * ch;
				if (c2) { l = (q[0] * k[0] + q[2] * k[1] + q[4] * k[2] + q[6] * k[3]) >> 7; r = (q[1] * k[0] + q[3] * k[1] + q[5] * k[2] + q[7] * k[3]) >> 7; }
				else l = r = (q[0] * k[0] + q[1] * k[1] + q[2] * k[2] + q[3] * k[3]) >> 7;
			} else {
				int o[2] = { 0, 0 };
				for (int c = 0; c < ch; c++) { for (int j = 0; j < 4; j++) o[c] += vmx_at(p, s - 1 + j, c, ch, frames, lp) * k[j]; o[c] >>= 7; }
				l = o[0]; r = c2 ? o[1] : l;
			}
		}
		mix[i * 2] += (l * v) >> 15; mix[i * 2 + 1] += (r * v) >> 15;
	}
	return lp < 0 && (pos >> shift) >= frames ? -1 : pos;
}

/* ---- streams: adds up to n output frames from a stereo ring; step = source frames per output frame (16.16), linear
 * between two frames (a 44.1 kHz stream, what the converter writes, is copied as it is). Returns the frames taken. */
static int vmx_stream(int *mix, int n, const short *ring, int size, int r, int avail, unsigned *fracp, unsigned step, int g0, int g1) {
	unsigned frac = *fracp; int used = 0, g = g0 << 8, dg = (g1 - g0) * 256 / n;
	for (int i = 0; i < n && used < avail; i++, g += dg) {
		int a = ring[r * 2], b = ring[r * 2 + 1], v = g >> 8;
		if (frac && used + 1 < avail) {
			int q = r + 1 < size ? r + 1 : 0, f = frac >> 2;       /* 14 bits: a full-scale difference stays inside 31 bits */
			a += ((ring[q * 2] - a) * f) >> 14; b += ((ring[q * 2 + 1] - b) * f) >> 14;
		}
		mix[i * 2] += (a * v) >> 15; mix[i * 2 + 1] += (b * v) >> 15;
		frac += step; used += frac >> 16; r += frac >> 16; frac &= 0xFFFF;
		while (r >= size) r -= size;
	}
	*fracp = frac;
	return used;
}

/* ---- when a stream plays, and what counts as a dropout. A dropout = the sound was running, its track was not
 * changed, stopped or at its end, and the ring is empty. Emptying the ring for another track (flush) is a change. */
enum { VMX_WAIT, VMX_PLAY, VMX_DROPOUT };
static int vmx_gate(volatile int *primed, int playing, int flushed, int avail, int need, int prebuf) {
	if (flushed || !playing) *primed = 0;
	if (!playing) return VMX_PLAY;                       /* stopped / ended: play out what is left */
	if (!*primed) { if (avail < prebuf || avail < need) return VMX_WAIT; *primed = 1; }
	if (avail >= need) return VMX_PLAY;
	*primed = 0;
	return VMX_DROPOUT;
}

/* ---- MP3 loop trim. An encoder writes silence before the sound (its delay) and after it (padding) and notes both in
 * the Xing/Info frame's LAME tag; the decoder adds 529 samples of its own. fr: the file's first frame, n bytes of it.
 * 1 = it is such a tag frame (no sound in it): *lead = samples to drop at the start, *valid = the sound's length
 * after them (0 = not known: nothing is trimmed). spf = samples per frame. */
#define VMX_DECODER_DELAY 529
static int vmx_mp3_tag(const unsigned char *fr, int n, int spf, unsigned *lead, unsigned *valid) {
	int mpeg1 = ((fr[1] >> 3) & 3) == 3, mono = (fr[3] >> 6) == 3, i = 4 + (mpeg1 ? (mono ? 17 : 32) : mono ? 9 : 17);
	*lead = *valid = 0;
	if (!(fr[1] & 1)) i += 2;                             /* CRC */
	if (i + 8 > n || (memcmp(fr + i, "Xing", 4) && memcmp(fr + i, "Info", 4))) return 0;
	int fl = fr[i + 7], at = i + 8; unsigned frames = 0;
	if ((fl & 1) && at + 4 <= n) frames = (unsigned)fr[at] << 24 | fr[at + 1] << 16 | fr[at + 2] << 8 | fr[at + 3];
	at += ((fl & 1) ? 4 : 0) + ((fl & 2) ? 4 : 0) + ((fl & 4) ? 100 : 0) + ((fl & 8) ? 4 : 0);
	if (at + 24 > n || !frames || frames > 0x7FFFFFFFu / (unsigned)spf) return 1;
	if (memcmp(fr + at, "LAME", 4) && memcmp(fr + at, "Lavc", 4) && memcmp(fr + at, "Lavf", 4)) return 1;
	unsigned delay = fr[at + 21] << 4 | fr[at + 22] >> 4, pad = (fr[at + 22] & 15) << 8 | fr[at + 23], all = frames * spf;
	if (delay + pad >= all) return 1;
	*lead = delay + VMX_DECODER_DELAY; *valid = all - delay - pad;
	return 1;
}
/* the part of a decoded block that is played: pos = the block's first sample in the decoded file (may be below 0: the
 * lead-in of a start inside the file), lo..hi = the samples wanted. Returns its frames, *skip = where it starts */
static int vmx_trim(int pos, int frames, int lo, int hi, int *skip) {
	int a = pos < lo ? (lo - pos < frames ? lo - pos : frames) : 0, b = pos >= hi ? 0 : hi - pos < frames ? hi - pos : frames;
	*skip = 0;
	if (a >= b) return 0;
	*skip = a;
	return b - a;
}

/* ---- starting an MP3 inside the file. A frame's sound data may begin up to 511 bytes back, in the frames before it
 * (bit reservoir), so a decoder set down on a frame in the middle gets a stream that is broken at its first frame. The
 * fix is a lead-in: silent frames (side info all zero) whose data area holds those bytes, a valid file start.
 * b: whole frames from b[0] on, at = the frame to start with (index in b, n = bytes there). Writes the lead-in to out,
 * returns its length and *nf = its frames; 0 = not possible (not layer III, no frame boundary at `at`). */
static int vmx_mp3_len(const unsigned char *h, int pad) {
	static const short br[2][16] = { { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0 }, { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 } };
	static const int sr[3] = { 44100, 48000, 32000 };
	int ver = (h[1] >> 3) & 3, si = (h[2] >> 2) & 3;
	if (h[0] != 0xFF || (h[1] & 0xE6) != 0xE2 || ver == 1 || si == 3 || !br[ver == 3][h[2] >> 4]) return 0;
	return (ver == 3 ? 144000 : 72000) * br[ver == 3][h[2] >> 4] / (sr[si] >> (ver == 3 ? 0 : ver == 2 ? 1 : 2)) + (pad ? (h[2] >> 1) & 1 : 0);
}
static int vmx_mp3_side(const unsigned char *h) { int m1 = ((h[1] >> 3) & 3) == 3, mono = (h[3] >> 6) == 3; return 4 + (m1 ? (mono ? 17 : 32) : mono ? 9 : 17); }
static int vmx_mp3_leadin(const unsigned char *b, int n, int at, unsigned char *out, int cap, int *nf) {
	unsigned char res[511]; int i = 0, have = 0, back = 511;
	*nf = 0;
	if (at + 4 > n) return 0;
	if (((b[at + 1] >> 3) & 3) != 3) back = 255;                /* MPEG-2 / 2.5: 8 bits */
	while (i < at) {
		int len = i + 4 <= n ? vmx_mp3_len(b + i, 1) : 0, hd = i + 4 <= n ? vmx_mp3_side(b + i) + (b[i + 1] & 1 ? 0 : 2) : 0;
		if (len <= hd || i + len > at) return 0;
		int k = len - hd; const unsigned char *q = b + i + hd;
		if (k > back) { q += k - back; k = back; }
		if (have + k > back) { memmove(res, res + have + k - back, back - k); have = back - k; }
		memcpy(res + have, q, k); have += k; i += len;
	}
	int len = vmx_mp3_len(b + at, 0), hd = vmx_mp3_side(b + at), room = len - hd;
	if (room <= 0) return 0;
	int k = (have + room - 1) / room; if (!k) k = 1;
	if (k * len > cap) return 0;
	memset(out, 0, k * len);
	for (int f = 0, o = k * room - have; f < k; f++) {          /* o: the reservoir ends where the real frame's data begins */
		unsigned char *h = out + f * len;
		memcpy(h, b + at, 4); h[1] |= 1; h[2] &= ~2;              /* no CRC, no padding */
		int mdb = f * room < back ? f * room : back;                /* each says it needs all that came before: some decoders drop the rest */
		if (back == 511) { h[4] = mdb >> 1; h[5] = (mdb & 1) << 7; } else h[4] = mdb;
		for (int j = 0; j < room; j++) { int r = f * room + j - o; if (r >= 0) h[hd + j] = res[r]; }
	}
	*nf = k;
	return k * len;
}
#endif
