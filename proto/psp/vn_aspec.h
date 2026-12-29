#ifndef VN_ASPEC_H
#define VN_ASPEC_H
/* Ren'Py's partial playback, "<from 1.5 to 7 loop 2 volume 0.5>music.ogg" and "<silence 1.3>" (renpy/audio/audio.py,
 * split_filename): clauses in any order, seconds. Pure: tests/test_partial.py compiles it on the PC. */
#include <stdlib.h>
#include <string.h>
typedef struct { double from, to, loop, volume; int silence, bad; char sync[24]; } ASpec;     /* to, loop: < 0 = not given */

/* returns the file name behind the spec (the whole string when there is none) */
static const char *aspec_parse(const char *s, ASpec *a) {
	memset(a, 0, sizeof *a); a->to = a->loop = -1; a->volume = 1;
	const char *e = s[0] == '<' ? strrchr(s, '>') : NULL;
	if (!e) return s;
	for (const char *p = s + 1; ; ) {
		char w[2][24]; int k;
		for (k = 0; k < 2; k++) {
			int n = 0;
			while (p < e && (*p == ' ' || *p == '\t')) p++;
			while (p < e && *p != ' ' && *p != '\t') { if (n < 23) w[k][n++] = *p; p++; }
			w[k][n] = 0; if (!n) break;
		}
		if (!k) break;
		if (k < 2) { a->bad = 1; break; }
		char *end; double v = strtod(w[1], &end);
		if (!strcmp(w[0], "sync")) { strcpy(a->sync, w[1]); continue; }
		if (*end || v != v) { a->bad = 1; break; }
		if (!strcmp(w[0], "from")) a->from = v > 0 ? v : 0;
		else if (!strcmp(w[0], "to")) a->to = v;
		else if (!strcmp(w[0], "loop")) a->loop = v > 0 ? v : 0;
		else if (!strcmp(w[0], "volume")) a->volume = v > 0 ? v : 0;
		else if (!strcmp(w[0], "silence")) { a->silence = 1; a->to = v > 0 ? v : 0; }
		else { a->bad = 1; break; }
	}
	return e + 1;
}
/* where one play of it starts: the loop point only counts from the second time on */
static double aspec_start(const ASpec *a, int looped) { return looped && a->loop >= 0 ? a->loop : a->from; }
/* seconds -> samples, kept inside an int */
static int aspec_samples(double sec, int rate) { double x = sec * rate + 0.5; return x >= 2000000000.0 ? 2000000000 : x > 0 ? (int)x : 0; }
#endif
