/* PSPURP frame flip: mailbox-style triple buffering latched at vblank. MIT.
 * Canonical copy: pspurp-launcher/src/pspurp_flip.{c,h}. Copies: bitsy-psp/psp, tic80-psp/psp,
 * ags-psp Engine/platform/psp (fake08-psp: to be ported). Keep them identical.
 *
 * Why: pspsdk's sceGuSwapBuffers flips at once (PSP_DISPLAY_SETBUF_NEXTHSYNC) unless the caller waits for
 * the vblank right before it, so a late frame tears; waiting instead blocks the game thread.
 * Here every flip is latched for the next vblank (PSP_DISPLAY_SETBUF_NEXTFRAME) and the game draws into a
 * buffer that is neither on screen nor latched. With 3 buffers that buffer always exists (never blocks,
 * except one vblank wait when a vblank lands inside the very sceDisplaySetFrameBuf call of a frame that is
 * then replaced before the next vblank: a window of a few microseconds). A newer frame presented before
 * the vblank replaces the latched one (mailbox). With 2 buffers, pspurp_flip_next_draw waits for the
 * vblank only while the other buffer is still latched.
 *
 * Usage: draw the first frame into bufs[0] (or clear it), pspurp_flip_init (shows bufs[0] at once), then per
 * frame: b = pspurp_flip_next_draw(); point the GE at pspurp_flip_vram_off(b) (sceGuDrawBufferList); draw;
 * sceGuFinish + sceGuSync; pspurp_flip_present(b). Do not call sceGuSwapBuffers / sceGuDisplay(GU_TRUE)
 * afterwards. Loops that have no frame clock of their own call pspurp_flip_pace once per frame. */
#ifndef PSPURP_FLIP_H
#define PSPURP_FLIP_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PSPURP_FLIP_MAX 3

typedef struct {
	void *buf[PSPURP_FLIP_MAX]; /* VRAM addresses as sceDisplaySetFrameBuf takes them (0x04000000 or 0x44000000 + offset) */
	int n, stride, fmt;         /* buffer count (2..3), width in pixels, PSP_DISPLAY_PIXEL_FORMAT_* */
	int disp;                   /* index on screen */
	int pend;                   /* index latched for the next vblank, -1 when none */
	unsigned pend_vcount;       /* sceDisplayGetVcount() read right AFTER that latch */
	int pend_sure;              /* no vblank came during that latch call (read before == read after) */
	int limbo;                  /* a replaced frame that may be on screen (rare race), -1 when none; */
	unsigned limbo_vcount;      /*   busy until the vcount moves past limbo_vcount */
	unsigned pace_vcount;       /* pspurp_flip_pace: vcount at its last return */
} PspurpFlip;

/* n = 2 or 3 buffers of stride pixels per row in pixel format fmt. Shows bufs[0] at once. */
void pspurp_flip_init(PspurpFlip *f, int n, void *const bufs[], int stride, int fmt);
/* a buffer that is neither on screen nor latched: safe to draw into until it is presented.
 * 3 buffers: does not block (see the race above). 2 buffers: waits for the vblank only while the other one is latched. */
void *pspurp_flip_next_draw(PspurpFlip *f);
/* latch buf (fully drawn: GE synced) for the next vblank; replaces a frame still latched (mailbox) */
void pspurp_flip_present(PspurpFlip *f, void *buf);
/* the last presented buffer (on screen or about to be): for screenshots / copies of the screen */
void *pspurp_flip_last(const PspurpFlip *f);
/* frame clock for loops without one: returns at once if a vblank came since its last return, else waits for
 * the next one. A slow frame never waits; a fast one runs at most once per vblank (no busy spin). */
void pspurp_flip_pace(PspurpFlip *f);
/* the VRAM-relative offset the GE wants (sceGuDrawBufferList) */
static inline void *pspurp_flip_vram_off(const void *buf) { return (void *)((uintptr_t)buf & 0x03FFFFFFu); }

#ifdef __cplusplus
}
#endif
#endif
