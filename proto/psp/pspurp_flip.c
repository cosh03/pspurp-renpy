/* PSPURP frame flip: mailbox-style triple buffering latched at vblank. MIT. See pspurp_flip.h.
 *
 * Timing model (the vcount race): the display counts vblanks (sceDisplayGetVcount) and applies a
 * PSP_DISPLAY_SETBUF_NEXTFRAME latch at the first vblank after the sceDisplaySetFrameBuf call. We read the
 * vcount right AFTER that call and treat the latched buffer as shown only once the vcount has moved past
 * that value. A vblank that falls between the call and the read only makes us think the flip came one vblank
 * later than it did: we keep the old buffer busy a little longer, never shorter (safe).
 * The window that is not one-sided is replacing a still-latched frame (mailbox): was it shown? With the vcount
 * read before (a) and after (b) its latch and after the new latch (d):
 *   d == b, a == b: no vblank since before its latch: never shown, free again;
 *   d != b:         a vblank came after its latch: it (or the new one) is on screen, the old screen is free;
 *   d == b, a != b: a vblank hit its latch call itself: unknown order, so both it and the old screen stay
 *                   busy ("limbo") until the next vblank, which surely shows the new frame.
 * Nothing here relies on being called within the vblank period. */
#include "pspurp_flip.h"

#ifdef PSPURP_FLIP_HOST /* host test: tests/test_flip.c provides a fake display */
int sceDisplaySetFrameBuf(void *topaddr, int bufferwidth, int pixelformat, int sync);
unsigned int sceDisplayGetVcount(void);
int sceDisplayWaitVblankStart(void);
#define PSP_DISPLAY_SETBUF_IMMEDIATE 0
#define PSP_DISPLAY_SETBUF_NEXTFRAME 1
#else
#include <pspdisplay.h>
#endif

static void flip_update(PspurpFlip *f) {
	const unsigned v = sceDisplayGetVcount();
	if (f->pend >= 0 && (int)(v - f->pend_vcount) > 0) {
		f->disp = f->pend; /* a vblank came after the latch: it is on screen now */
		f->pend = -1;
	}
	if (f->limbo >= 0 && (int)(v - f->limbo_vcount) > 0) f->limbo = -1;
}

static int flip_busy(const PspurpFlip *f, int i) { return i == f->disp || i == f->pend || i == f->limbo; }

void pspurp_flip_init(PspurpFlip *f, int n, void *const bufs[], int stride, int fmt) {
	if (n < 2) n = 2;
	if (n > PSPURP_FLIP_MAX) n = PSPURP_FLIP_MAX;
	f->n = n;
	for (int i = 0; i < PSPURP_FLIP_MAX; i++) f->buf[i] = i < n ? bufs[i] : 0;
	f->stride = stride;
	f->fmt = fmt;
	f->disp = 0;
	f->pend = f->limbo = -1;
	f->pend_sure = 1;
	sceDisplaySetFrameBuf(f->buf[0], stride, fmt, PSP_DISPLAY_SETBUF_IMMEDIATE);
	f->pend_vcount = f->limbo_vcount = f->pace_vcount = sceDisplayGetVcount();
}

void *pspurp_flip_next_draw(PspurpFlip *f) {
	for (;;) {
		flip_update(f);
		for (int k = 1; k <= f->n; k++) { /* the buffer after the newest one first (round robin) */
			int i = ((f->pend >= 0 ? f->pend : f->disp) + k) % f->n;
			if (!flip_busy(f, i)) return f->buf[i];
		}
		/* 2 buffers: the other one is latched; 3: the limbo race. Either way the next vblank frees one. */
		sceDisplayWaitVblankStart();
	}
}

void pspurp_flip_present(PspurpFlip *f, void *buf) {
	int i = 0;
	while (i < f->n && f->buf[i] != buf) i++;
	if (i == f->n) return;
	flip_update(f);
	if (i == f->pend || (i == f->disp && f->pend < 0)) return;
	const int old = f->pend, old_sure = f->pend_sure;
	const unsigned b = f->pend_vcount;
	const unsigned a = sceDisplayGetVcount();
	sceDisplaySetFrameBuf(buf, f->stride, f->fmt, PSP_DISPLAY_SETBUF_NEXTFRAME);
	const unsigned d = sceDisplayGetVcount(); /* right after the latch: see the timing model above */
	if (old >= 0 && old != i) { /* replacing a latched frame (mailbox) */
		if (d != b) f->disp = old;      /* a vblank after its latch: treat it as on screen */
		else if (!old_sure) {           /* a vblank inside its latch call: unknown, keep it busy */
			f->limbo = old;
			f->limbo_vcount = d;
		}                               /* else: never shown, free again */
	}
	f->pend = i;
	f->pend_vcount = d;
	f->pend_sure = a == d;
}

void *pspurp_flip_last(const PspurpFlip *f) { return f->buf[f->pend >= 0 ? f->pend : f->disp]; }

void pspurp_flip_pace(PspurpFlip *f) {
	unsigned v = sceDisplayGetVcount();
	if (v == f->pace_vcount) {
		sceDisplayWaitVblankStart();
		v = sceDisplayGetVcount();
	}
	f->pace_vcount = v;
}
