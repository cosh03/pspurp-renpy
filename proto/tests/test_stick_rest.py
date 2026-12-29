#!/usr/bin/env python3
"""Mouse mode with a worn stick (psp/stick_rest.h; pspurp issue #2: the cursor pulled into the top-left corner on a
PSP-2000), and with a healthy one, which must behave as with the logic before it (copied below: old_rest). Simulates
readings on the PC with vn.c's cursor motion. `python3 -I proto/tests/test_stick_rest.py [folder of stick_rest.h]`"""
import pathlib, subprocess, sys, tempfile
HERE = pathlib.Path(__file__).resolve().parent.parent
C = r'''
#include <stdio.h>
#include <string.h>
#include "stick_rest.h"
typedef struct { float x, y, sx, sy, hold; int blocked, ly, scr; } Cur;       /* scr: frames that scrolled */
static StickRest r; static Cur N, O; static int setting; static unsigned seed = 1;
static struct { int on, cal, took; float cx, cy, noise, ax, ay, px, py, st; } o;
static float jit(float a) { seed = seed * 1103515245u + 12345u; return a * (((seed >> 16) & 1023) / 511.5f - 1); }
static float old_rest(float rx, float ry, float dt, float *pex, float *pey) {
	if (!o.on) { o.on = 1; o.cal = 20; o.ax = o.ay = 0; if (o.noise <= 0) o.noise = 4; }
	if (o.cal) { if (fabsf(rx) < 48 && fabsf(ry) < 48) { o.ax += rx; o.ay += ry; if (!--o.cal) { o.cx = o.ax / 20; o.cy = o.ay / 20; } } else o.cal = 0; }
	float dz = o.noise * 3 + 8; if (dz < 14) dz = 14; if (dz > 44) dz = 44;
	float ex = rx - o.cx, ey = ry - o.cy, e = sqrtf(ex * ex + ey * ey);
	if (e < dz) { float a = dt * .5f; o.cx += ex * a; o.cy += ey * a; o.noise += (e - o.noise) * dt * .7f; o.st = 0; }
	else if (e < 48 && fabsf(rx - o.px) <= 3 && fabsf(ry - o.py) <= 3) { if ((o.st += dt) > 4) { o.cx = rx; o.cy = ry; o.st = 0; o.took = 1; } }
	else o.st = 0;
	o.px = rx; o.py = ry; *pex = ex; *pey = ey; return dz;
}
static void move(Cur *c, float ex, float ey, float dz) {      /* vn.c mouse_update */
	const float dt = 1 / 60.f; float f = dt / (dt + 0.05f); c->sx += (ex - c->sx) * f; c->sy += (ey - c->sy) * f;
	float mag = sqrtf(c->sx * c->sx + c->sy * c->sy); c->blocked = 0; c->ly = 128;
	if (mag > dz) {
		float k = (mag - dz) / (110.f - dz); if (k > 1) k = 1;
		c->hold = k > 0.9f ? c->hold + dt : 0;
		float b = c->hold > 0.35f ? 1 + (c->hold - 0.35f) * 2 : 1; if (b > 2) b = 2;
		float v = (6 + 204 * k * k * k) * b, ox = c->x, oy = c->y;
		c->x += c->sx / mag * v * dt; c->y += c->sy / mag * v * dt;
		if (c->x < 0) c->x = 0; if (c->x > 479) c->x = 479; if (c->y < 0) c->y = 0; if (c->y > 271) c->y = 271;
		c->blocked = ox == c->x && oy == c->y;
		if (oy == c->y && ((c->y <= 0 && c->sy < -dz) || (c->y >= 271 && c->sy > dz))) { c->ly = 128 + (int)ey; if (c->ly - 128 >= 48 || c->ly - 128 <= -48) c->scr++; }
	} else c->hold = 0;
}
static int cl(float v) { return v < -128 ? -128 : v > 127 ? 127 : (int)floorf(v + .5f); }
static void run(float secs, float x, float y, float j) {      /* readings around x, y (jitter j), both logics */
	for (int i = 0; i < (int)(secs * 60 + .5f); i++) {
		float a = cl(x + jit(j)), b = cl(y + jit(j)), ex, ey, dz;
		dz = stick_rest(&r, a, b, 1 / 60.f, N.blocked, setting, &ex, &ey); move(&N, ex, ey, dz);
		dz = old_rest(a, b, 1 / 60.f, &ex, &ey); move(&O, ex, ey, dz);
	}
}
static void at(float x, float y) { N.x = O.x = x; N.y = O.y = y; }
static void new_(int set) { memset(&r, 0, sizeof r); memset(&o, 0, sizeof o); memset(&N, 0, sizeof N); memset(&O, 0, sizeof O); at(240, 136); setting = set; }
static int fails;
#define OK(c) do { if (!(c)) { fails++; printf("FAIL line %d: %s (cursor %.0f,%.0f old %.0f,%.0f rest %.0f,%.0f)\n", __LINE__, #c, N.x, N.y, O.x, O.y, r.cx, r.cy); } } while (0)
static float moved(float secs, float x, float y, float j) { float a = N.x, b = N.y; run(secs, x, y, j); return hypotf(N.x - a, N.y - b); }
static float apart(void) { return hypotf(N.x - O.x, N.y - O.y); }
int main(void) {
	/* worn sticks */
	new_(0); OK(moved(30, 0, 0, 2) < 1);
	new_(0); run(1, -30, -25, 3); OK(moved(30, -30, -25, 3) < 1);        /* rests off centre from the start */
	new_(0); run(1, -60, -55, 3); OK(moved(60, -60, -55, 3) < 1); OK(O.x == 0 && O.y == 0);     /* issue #2 (the old logic: into the corner) */
	new_(0); run(1, -60, -55, 6); OK(moved(60, -60, -55, 6) < 1);        /* ... with jitter */
	for (int i = 0; i < 5; i++) { run(1.5f, 60, 40, 3); run(1, -60, -55, 6); at(240, 136); OK(moved(10, -60, -55, 6) < 1); }      /* ... after pushes */
	new_(0); run(0.2f, -60, 100, 9); run(30, -60, -55, 3); at(100, 100); OK(moved(30, -60, -55, 3) < 1);   /* measured during a push: found at the edge */
	new_(0); run(3, -10, 0, 4); run(8, -34, -28, 4); OK(moved(30, -34, -28, 4) < 1);         /* rests elsewhere after a push (jitters as before): 4 s */
	new_(3); run(2, 0, 0, 1); OK(moved(30, -50, -40, 12) < 1);           /* setting Largest: wild readings below 72 do nothing */
	new_(3); run(2, 0, 0, 1); { float a = N.x; run(2, 110, 0, 2); OK(N.x - a > 100); }
	/* a healthy stick: review 2026-12-25, held 50-85 in a corner of a long list, 200 seeds each */
	int stop = 0, away = 0, straight = 0, start = 0, jcorner = 0;
	for (int tilt = 50; tilt <= 85; tilt += 7) for (int w = 1; w <= 5; w++) for (int s = 0; s < 200; s++) {
		seed = s * 77 + 1; new_(0); run(2, 0, 0, 1); at(0, 271); run(16, -20, tilt, w);
		if (N.scr < O.scr * 0.98f - 2) stop++;                              /* it goes on scrolling */
		at(0, 271); run(8, 0, 0, 1); if (apart() > 2) away++;               /* let go: the cursor stays */
		new_(0); run(2, 0, 0, 0); at(240, 271); run(8, 0, tilt, 0); O.scr = N.scr = 0; run(8, 0, tilt, 0); if (N.scr < O.scr * 0.98f - 2) straight++;   /* pushed straight down, not in a corner */
	}
	OK(stop == 0); OK(away == 0); OK(straight == 0);
	for (int j = 1; j <= 6; j++) for (int s = 0; s < 200; s++) {      /* jitters at rest, +-1 .. +-6 */
		seed = s * 77 + 1; new_(0); run(0.4f, 60, 0, j); run(1.2f, 0, 0, j); at(240, 136); if (moved(20, 0, 0, j) > 2) start++;       /* a thumb on it while it was measured */
		new_(0); run(2, 0, 0, j); at(0, 271); run(9, -20, 70, j); run(1.2f, 0, 0, j); at(240, 136); if (moved(20, 0, 0, j) > 2) jcorner++;     /* 9 s in a corner */
	}
	OK(start == 0); OK(jcorner == 0);
	/* review 2: a worn stick eased to the centre and let go keeps its rest; a thumb at the start of a stick 0-24 off */
	static const float worn[5][2] = {{-20, -15}, {-30, -25}, {-10, 45}, {-60, -55}, {70, 0}};
	int eased = 0, held = 0, again = 0;
	for (int k = 0; k < 5; k++) for (int j = 0; j <= 4; j++) for (int s = 0; s < 200; s++) {
		float x = worn[k][0], y = worn[k][1], secs = 0.6f + s % 5 * 0.6f;
		seed = s * 77 + 1; new_(0); run(3, x, y, j);
		for (int p = 0; p < 3; p++) { run(secs, 0, 0, 1); run(hypotf(x, y) < 48 ? 1.5f : 4.5f, x, y, j); at(240, 136); if (moved(10, x, y, j) > 2) { eased++; break; } }
	}
	for (int d = 0; d <= 24; d += 2) for (int t = 1; t <= 16; t *= 2) for (int s = 0; s < 200; s++) {
		float a = s * 0.1745f, x = d * cosf(a), y = d * sinf(a);
		seed = s * 77 + 1; new_(0); run(t, 0, 60, 1); run(1.5f, x, y, 1); at(240, 136); if (moved(20, x, y, 1) > 2) held++;
		at(240, 271); O.scr = N.scr = 0; run(3.5f, 0, 60, 1); if (N.scr < O.scr * 0.98f - 2) again++;      /* scrolls again, same place */
	}
	printf("worn, eased to the centre %d, thumb at the start, rest 0-24 off %d, scrolling again %d\n", eased, held, again);
	OK(eased == 0); OK(held == 0); OK(again == 0);
	/* review 3: the drift stopped by hand at the centre, several times; a thumb at the start that moves on to a second
	 * and a third place; held places after a release at the start; a light thumb that drags the rest along */
	int stopped = 0, third = 0, two = 0, light = 0;
	for (int k = 0; k < 5; k++) for (int n = 1; n <= 5; n++) for (int g = 0; g < 3; g++) for (int s = 0; s < 200; s++) {
		static const float hold[3] = {0.6f, 1, 1.6f}, gap[3] = {0.7f, 1.5f, 3}; float x = worn[k][0], y = worn[k][1];
		seed = s * 77 + 1; new_(0); run(3, x, y, 2);
		for (int i = 0; i < n; i++) { run(hold[s % 3], jit(6), jit(6), 1); run(gap[g], x, y, 2); }
		run(8, x, y, 2); at(240, 136); if (moved(10, x, y, 2) > 2) stopped++;
	}
	static const float p[8][4] = {{0, 60, 0, 85}, {0, 60, 0, 80}, {0, 60, 20, 70}, {0, 85, 0, 60}, {0, 60, 0, 40}, {50, 0, 75, 0}, {0, 30, 0, 60}, {-30, -25, 0, 0}};
	for (int k = 0; k < 8; k++) for (int d = 0; d <= 12; d += 4) for (int s = 0; s < 200; s++) {
		float a = s * 0.1745f, x = d * cosf(a), y = d * sinf(a);
		seed = s * 77 + 1; new_(0); run(0.4f + s % 3, p[k][0], p[k][1], 1); run(5, p[k][2], p[k][3], 1); if (s & 1) run(5, p[k][2] * 1.5f, p[k][3] * 1.2f, 1);
		run(3, x, y, 1); at(240, 136); if (moved(10, x, y, 1) > 2) third++;
	}
	for (int k = 0; k < 5; k++) for (int s = 0; s < 200; s++) {
		float x = worn[k][0], y = worn[k][1], a = x < 0 ? 30 : -30;
		seed = s * 77 + 1; new_(0); run(3, x, y, s % 3); run(4.5f, x + a, y, 1); run(5, x + a * 2, y, 1);
		run(8, x, y, s % 3); at(240, 136); if (moved(10, x, y, s % 3) > 2) two++;
	}
	for (int j = 0; j <= 4; j++) for (int s = 0; s < 200; s++) {
		seed = s * 77 + 1; new_(0); run(2, 0, 0, j); float a = jit(3.14f);
		for (int t = 1; t <= 40; t++) run(0.5f, t * cosf(a), t * sinf(a), 1);
		run(6, 0, 0, j); at(240, 136); if (moved(10, 0, 0, j) > 2) light++;
	}
	int lost = 0;                                                       /* any pushes after a thumb at the start: the real rest is found in the end */
	for (int s = 0; s < 4000; s++) {
		seed = s * 7919 + 3; float a = jit(3.1416f), t = 65 + jit(20), x = jit(8), y = jit(8), w = s % 3; new_(0); run(1.7f + jit(1.3f), t * cosf(a), t * sinf(a), w);
		for (int q = 0; q < 5; q++) { float b = q & 1 ? a + jit(0.4f) : jit(3.1416f), u = 75 + jit(45); run(4.2f + jit(3.8f), u * cosf(b), u * sinf(b), w); if (jit(1) > 0) run(1.5f, x, y, 1); }
		run(20, x, y, 1); at(240, 136); if (moved(10, x, y, 1) > 2) lost++;
	}
	OK(lost == 0);
	/* review 4: at the centre several times without letting go in between; a thumb at the start, the stick rests 26-44 off */
	int stay = 0, across = 0;
	for (int k = 0; k < 5; k++) for (int n = 1; n <= 5; n++) for (int j = 0; j <= 4; j += 2) for (int s = 0; s < 100; s++) {
		static const float hold[4] = {0.7f, 0.9f, 1.2f, 1.5f}; float x = worn[k][0], y = worn[k][1];
		seed = s * 77 + 1; new_(0); run(3, x, y, j);
		for (int i = 0; i < n; i++) { run(hold[s % 4], 0, 0, 1); run(1, s & 4 ? 90 : 0, s & 4 ? 0 : 90, 2); }
		run(hold[s % 4], 0, 0, 1); run(6, x, y, j); at(240, 136); if (moved(20, x, y, j) > 2) stay++;
	}
	for (int d = 26; d <= 44; d += 3) for (int tilt = 60; tilt <= 80; tilt += 10) for (int j = 0; j <= 1; j++) for (int s = 0; s < 72; s++) {
		float a = s * 0.0873f, x = d * cosf(a), y = d * sinf(a);
		seed = s * 77 + 1; new_(0); run(1, 0, tilt, 1); run(8, x, y, j); at(240, 136); if (moved(20, x, y, j) > 2) across++;
	}
	printf("centre without letting go %d, rest across from the thumb %d\n", stay, across);
	OK(stay == 0); OK(across == 0);
	/* review 5: many places held without letting go fill the table: the place measured at the start stays in it */
	int full = 0;
	for (int s = 0; s < 300; s++) {
		seed = s * 7919 + 3; new_(0); run(3, -60, -55, 1);
		for (int i = 0; i < 20; i++) { float a = jit(3.1416f), t = 42 + jit(22); run(5, t * cosf(a), t * sinf(a), 1); }
		run(15, -60, -55, 1); at(240, 136); if (moved(20, -60, -55, 1) > 2) full++;
	}
	printf("many places held, never let go %d\n", full);
	OK(full == 0);
	printf("held against the drift %d, thumb moves on %d, two places held %d, dragged along %d, lost %d\n", stopped, third, two, light, lost);
	OK(stopped == 0); OK(third == 0); OK(two == 0); OK(light == 0);
	/* healthy, any pushes of 0.2-12 s: the same cursor as the old logic; its own mistake (a thumb held dead still below 48
	 * for 4 s taken for the rest) is over sooner */
	float worst = 0; int differ = 0, sooner = 0;
	for (int s = 0; s < 3000; s++) {
		seed = s * 7919 + 3; float cx = jit(9), cy = jit(9), j = 0.6f + jit(0.9f); if (j < 0) j = 0;
		new_(0); run(1, cx, cy, j);
		for (int p = 0; p < 6; p++) {
			float a = jit(3.1416f), t = 70 + jit(57), secs = p == 5 ? 9 + jit(3) : 1.6f + jit(1.4f), w = 2 + jit(2);
			float px = cx + t * cosf(a), py = cy + t * sinf(a);
			run(secs, px, py, w); if (!o.took && apart() > worst) worst = apart();
			run(1.5f, cx, cy, j); if (o.took) { sooner++; if (hypotf(r.cx - cx, r.cy - cy) > 14) differ++; break; }
			if (apart() > 1 && hypotf(r.cx - cx, r.cy - cy) > hypotf(o.cx - cx, o.cy - cy)) differ++;      /* (else the old rest went after a light thumb) */
			at(240, 136);
		}
	}
	printf("healthy: worst %.2f px from the old logic, %d of its mistakes over sooner\n", worst, sooner);
	OK(differ == 0); OK(worst < 1);
	printf("stops scrolling %d, runs away %d, straight push %d, thumb at the start %d, 9 s in a corner %d\n%s\n", stop, away, straight, start, jcorner, fails ? "FAILED" : "ok");
	return fails != 0;
}
'''
with tempfile.TemporaryDirectory() as d:
    d = pathlib.Path(d)
    (d / "t.c").write_text(C)
    inc = sys.argv[1] if len(sys.argv) > 1 else str(HERE / "psp")
    subprocess.run(["gcc", "-O2", "-Wall", "-Wno-misleading-indentation", "-Wno-unused-function", "-I", inc, str(d / "t.c"), "-lm", "-o", str(d / "t")], check=True)
    r = subprocess.run([str(d / "t")], capture_output=True, text=True, timeout=300)
    print(r.stdout, end="")
    raise SystemExit(r.returncode)
