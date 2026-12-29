/* Where the analog stick rests (mouse mode, vn.c). A worn stick rests off centre, jitters, and may come back to another
 * place after a push; whatever it reads at rest must not move the cursor. No PSP calls: tests/test_stick_rest.py runs
 * this on the PC, also against the logic before 2026-12-25, which a healthy stick must not be able to tell apart.
 * Readings are -128..127 per axis. The rest position is
 *  - measured on the first 20 frames (up to 48 off; up to 90 when the reading holds still: a worn stick, or a thumb),
 *  - followed slowly while the stick sits in the dead zone,
 *  - taken anew when the stick is held as still as it lies at rest for 4 s, up to 48 from the last one. Further away
 *    it is a thumb (scrolling a list): only a stick that never rested yet, with the cursor stuck at the edge, is
 *    taken there too, after 6 s (GitHub cosh03/pspurp issue #2).
 * Nothing tells a thumb held still from a worn stick at rest, except that a stick comes back to its rest between the
 * pushes. So every place it was taken to rest at is kept, with the number of times it came back there (the leader at most
 * STICK_LEAD ahead), and no place is ever dropped for another: lying at one that came back as often as the present rest
 * makes it the rest again after half a second to a second, 4 s when it is 48 or more off (more likely the thumb
 * scrolling again) unless it leads. A start more than 14 off centre may be the thumb: the centre is then a place too, a
 * guess until the stick lies there. And 4 s at the place measured at the start always make it the rest again (a thumb kept at
 * the centre without letting go in between counts for the centre each time); as long as that place is the rest, "up to 48"
 * counts from the centre too.
 * The dead zone follows the measured noise (14..44); the player's setting only makes it larger. */
#ifndef STICK_REST_H
#define STICK_REST_H
#include <math.h>

#define STICK_PLACES 5
#define STICK_LEAD 2

typedef struct {
	int on, cal, far;            /* far: a calibration frame read 48 or more */
	float cx, cy, noise;         /* the rest position, the mean distance from it */
	float ax, ay, x0, x1, y0, y1;/* calibration: sum and range */
	float px, py;                /* the last reading */
	float jit, jmax, j1, j2, quiet;  /* the jitter at rest: the largest step between two frames in half a second, the least of three (a light thumb is no jitter); seconds at rest */
	float still, still_far;      /* seconds held still outside the dead zone, below / beyond 48 */
	int known;                   /* it has rested once */
	struct { float x, y; int n, guess, first; } pl[STICK_PLACES];     /* where it may rest; n: times it came back; guess: never measured; first: measured at the start */
	int npl, cur, left;          /* pl[cur] is the present rest (cx, cy follows it; pl: where it last came back to); the stick left it since it came back */
	int at, seen;                /* the other place the stick lies at, -1: none; this stay is counted */
	float at_t, at_still, bx0, bx1, by0, by1;
} StickRest;

static const float stick_dz_min[4] = { 0, 32, 52, 72 };       /* setting: Auto / Medium / Large / Largest */

static int stick_far(float x, float y) { return fabsf(x) >= 48 || fabsf(y) >= 48; }
static float stick_d2(float ax, float ay, float bx, float by) { return (ax - bx) * (ax - bx) + (ay - by) * (ay - by); }
static float stick_zone(const StickRest *r, int i, float dz) { return r->pl[i].guess && dz < 32 ? 32 : dz; }
static void stick_first(StickRest *r, float x, float y, int n) {
	r->npl = 1; r->cur = 0; r->cx = r->pl[0].x = x; r->cy = r->pl[0].y = y; r->pl[0].n = n; r->pl[0].guess = 0; r->pl[0].first = 1;
	r->at = -1; r->left = r->seen = 0;
}
static void stick_came(StickRest *r, int i) {      /* the stick came back to place i */
	int n = ++r->pl[i].n;
	for (int k = 0; k < r->npl; k++) if (r->pl[k].n < n - STICK_LEAD) r->pl[k].n = n - STICK_LEAD;
}
static void stick_use(StickRest *r, int i) {       /* place i is the rest now */
	r->cur = i; r->cx = r->pl[i].x; r->cy = r->pl[i].y;
	r->at = -1; r->left = 0; r->still = r->still_far = 0;
}
/* the other place nearest to x, y within its dead zone, -1: none */
static int stick_place(const StickRest *r, float x, float y, float dz) {
	int at = -1; float best = 0;
	for (int k = 0; k < r->npl; k++) if (k != r->cur) {
		float d = stick_d2(x, y, r->pl[k].x, r->pl[k].y), z = stick_zone(r, k, dz);
		if (d < z * z && (at < 0 || d < best)) { at = k; best = d; }
	}
	return at;
}
static int stick_new(StickRest *r) {               /* room for one more place */
	int i = -1, top = 0;
	for (int k = 0; k < r->npl; k++) if (r->pl[k].n > top) top = r->pl[k].n;
	if (r->npl < STICK_PLACES) i = r->npl++;
	else for (int k = 0; k < r->npl; k++) if (k != r->cur && !r->pl[k].first) {     /* full: over the least seen, the farthest off centre */
		if (i < 0 || r->pl[k].n < r->pl[i].n || (r->pl[k].n == r->pl[i].n && stick_d2(r->pl[k].x, r->pl[k].y, 0, 0) > stick_d2(r->pl[i].x, r->pl[i].y, 0, 0))) i = k;
	}
	r->pl[i].n = top > STICK_LEAD ? top - STICK_LEAD : 0; r->pl[i].first = 0;
	return i;
}
/* cx, cy went after the reading: near another place it is that one, away from its own (a light thumb) a new one */
static void stick_follow(StickRest *r) {
	int c = r->cur;
	for (int k = 0; k < r->npl; k++) if (k != c && stick_d2(r->cx, r->cy, r->pl[k].x, r->pl[k].y) < 7 * 7) {
		r->cur = k; r->pl[k].guess = 0; r->at = -1;
		if (stick_d2(r->pl[c].x, r->pl[c].y, r->pl[k].x, r->pl[k].y) < 14 * 14) {      /* the same place twice */
			int f = r->pl[c].first | r->pl[k].first;
			if (r->pl[c].n > r->pl[k].n) r->pl[k] = r->pl[c];
			r->pl[k].first = f;
			r->pl[c] = r->pl[--r->npl];
			if (k == r->npl) r->cur = c;
		}
		return;
	}
	if (stick_d2(r->cx, r->cy, r->pl[c].x, r->pl[c].y) >= 14 * 14) {
		int i = stick_new(r);
		r->pl[i].x = r->cx; r->pl[i].y = r->cy; r->pl[i].guess = 0; r->cur = i; r->at = -1; r->left = 0;
	}
}
static void stick_moved(StickRest *r, float x, float y, float dz) {      /* a new rest position */
	int i = stick_place(r, x, y, dz);
	if (i < 0 || (r->pl[i].guess && stick_d2(x, y, 0, 0) >= 14 * 14)) i = stick_new(r);
	r->pl[i].x = x; r->pl[i].y = y; r->pl[i].guess = 0;
	stick_use(r, i);
}
/* the stick lies at another place, not at the present rest: count it, go there when it has earned it */
static void stick_other(StickRest *r, float rx, float ry, float dz, float dt) {
	int i = stick_d2(rx, ry, r->cx, r->cy) < dz * dz ? -1 : stick_place(r, rx, ry, dz);
	if (i >= 0 && r->at >= 0 && stick_d2(rx, ry, r->pl[r->at].x, r->pl[r->at].y) < dz * dz) i = r->at;      /* (between two: stays with the first) */
	if (i < 0) {                   /* (just outside: the same stay goes on later, not counted again) */
		if (r->at >= 0 && stick_d2(rx, ry, r->pl[r->at].x, r->pl[r->at].y) > (dz + 20) * (dz + 20)) r->at = -1;
		r->at_t = r->at_still = 0;
		return;
	}
	if (i != r->at) { r->at = i; r->seen = 0; r->at_t = r->at_still = 0; }
	if (r->at_still <= 0) { r->bx0 = r->bx1 = rx; r->by0 = r->by1 = ry; }
	if (rx < r->bx0) r->bx0 = rx; if (rx > r->bx1) r->bx1 = rx;
	if (ry < r->by0) r->by0 = ry; if (ry > r->by1) r->by1 = ry;
	float box = r->jit + 1 > 4 ? r->jit + 1 : 4;
	if (r->bx1 - r->bx0 <= box && r->by1 - r->by0 <= box) r->at_still += dt;
	else { r->bx0 = r->bx1 = rx; r->by0 = r->by1 = ry; r->at_still = dt; }
	r->at_t += dt;
	if (r->at_t < 1 && r->at_still < 0.5f) return;
	if (r->pl[i].guess) {          /* now it is measured; further off this may be the thumb again: the guess stays as well */
		int n = r->pl[i].n;
		if (stick_d2(rx, ry, 0, 0) >= 14 * 14) i = r->at = stick_new(r);
		r->pl[i].x = rx; r->pl[i].y = ry; r->pl[i].n = n; r->pl[i].guess = 0;
	}
	if (!r->seen) { r->seen = 1; stick_came(r, i); }
	if (r->pl[i].first && r->at_t >= 4) { stick_use(r, i); return; }      /* where it lay at the start */
	float x = r->pl[i].x, y = r->pl[i].y; int lead = r->pl[i].n - r->pl[r->cur].n;
	if (stick_far(x, y) ? lead >= STICK_LEAD || (lead >= 0 && r->at_t >= 4)
	    : lead >= 0 || (r->at_t >= 4 && stick_d2(x, y, 0, 0) < stick_d2(r->cx, r->cy, 0, 0))) stick_use(r, i);
}
/* one frame: the reading rx, ry -> the push *ex, *ey from the rest position; returns the dead zone. blocked: the last
 * push moved nothing (the cursor is stuck at the edge) */
static float stick_rest(StickRest *r, float rx, float ry, float dt, int blocked, int setting, float *ex, float *ey) {
	if (!r->on) {
		r->on = 1; r->cal = 20; r->far = 0; r->ax = r->ay = 0; r->x0 = r->x1 = rx; r->y0 = r->y1 = ry;
		r->px = rx; r->py = ry; r->quiet = r->still = r->still_far = 0; r->known = 0; stick_first(r, r->cx, r->cy, 0);
		if (r->noise <= 0) r->noise = 4;
	}
	float step = fabsf(rx - r->px) > fabsf(ry - r->py) ? fabsf(rx - r->px) : fabsf(ry - r->py);
	r->px = rx; r->py = ry;
	int hold = 0;                  /* a far reading that may be the rest: no push yet */
	if (r->cal) {                  /* the thumb is usually off the stick; a reading far off that moves is a push */
		float far = fabsf(rx) > fabsf(ry) ? fabsf(rx) : fabsf(ry);
		if (rx < r->x0) r->x0 = rx; if (rx > r->x1) r->x1 = rx;
		if (ry < r->y0) r->y0 = ry; if (ry > r->y1) r->y1 = ry;
		if (far >= 48) r->far = 1;
		if (far >= 90 || (r->far && (r->x1 - r->x0 > 12 || r->y1 - r->y0 > 12))) r->cal = 0;
		else {
			r->ax += rx; r->ay += ry; hold = r->far;
			if (!--r->cal) {
				float mx = r->ax / 20, my = r->ay / 20;
				if (mx * mx + my * my < 14 * 14) stick_first(r, mx, my, STICK_LEAD);
				else {           /* a worn stick or a thumb */
					stick_first(r, mx, my, 1);
					r->npl = 2; r->pl[1].x = r->pl[1].y = 0; r->pl[1].n = 0; r->pl[1].guess = 1; r->pl[1].first = 0;
				}
				hold = 0;
			}
		}
	}
	float dz = r->noise * 3 + 8; if (dz < 14) dz = 14; if (dz > 44) dz = 44;
	if (!r->cal) stick_other(r, rx, ry, dz, dt);
	float x = rx - r->cx, y = ry - r->cy, e = sqrtf(x * x + y * y), tol = r->jit > 5 ? r->jit * 1.3f : 3;      /* (steps up to 3 count as still; a stick that jitters: its own) */
	if (e < dz) {                  /* at rest: follow it (~2 s), learn the noise */
		float a = dt * 0.5f; r->cx += x * a; r->cy += y * a;
		stick_follow(r);
		r->noise += (e - r->noise) * dt * 0.7f;
		r->still = r->still_far = 0;
		if ((r->quiet += dt) < 0.2f) r->jmax = 0;            /* (still springing back) */
		else if (step > r->jmax) r->jmax = step;
		if (r->quiet >= 0.7f) {
			r->jit = r->jmax < r->j1 ? r->jmax : r->j1; if (r->j2 < r->jit) r->jit = r->j2;
			r->j2 = r->j1; r->j1 = r->jmax;
			r->quiet = 0.2f; r->jmax = 0; r->known = 1;
			if (r->left) { r->left = 0; stick_came(r, r->cur); r->pl[r->cur].x = r->cx; r->pl[r->cur].y = r->cy; }
		}
	} else {
		r->quiet = 0;
		if (e > dz + 20) r->left = 1;
		/* the start was off centre and the stick never came back there: maybe the thumb, so 48 from the centre counts as well */
		int open = r->npl > 1 && r->pl[r->cur].first && stick_d2(rx, ry, 0, 0) < 48 * 48;
		if (step > tol || (e >= 48 && !open)) r->still = 0;
		else if ((r->still += dt) > 4) stick_moved(r, rx, ry, dz);
		if (r->known || step > 12 || e < 48 || e >= 90 || !blocked) r->still_far = 0;
		else if ((r->still_far += dt) > 6) stick_moved(r, rx, ry, dz);
	}
	if (dz < stick_dz_min[setting & 3]) dz = stick_dz_min[setting & 3];
	*ex = hold ? 0 : rx - r->cx; *ey = hold ? 0 : ry - r->cy;
	return dz;
}
#endif
