/* particles.h: a particle effect (particles.c) */
#pragma once
#define PT_MAX 300
typedef struct { float x, y, vx, vy, zoom; unsigned char alpha; } Flake;
typedef struct { int first, pt; unsigned short n; unsigned char alpha, pic; unsigned short zoom; unsigned char shade, pad; } RecSeg;     /* one flake's way: seen from step first, n steps, stored places from pt; zoom * 4096; shade: how bright */
typedef struct {                /* a game's own particle class, recorded (convert.py flakesim.py): steps of 1/rate s, every every-th place kept */
	int once, loop, end, rate, every, npic, nseg, npt; int pic[8]; RecSeg *seg; short *pt;
} PartPath;
typedef struct {
	int fid, img, n, flags; float border, xs[2], ys[2], start, al[2], zo[2]; int path, mw, mh, cell; unsigned char *mask;    /* flags: 1 = fast (starts all over the screen), 2 = sideways */
	Flake *fl; int live; float t; float *starts; unsigned last_ms, last_frame;
} PartRec;
static PartRec *parts; static int npart;
static PartPath *ppath; static int nppath;
static unsigned char *paths_read(unsigned char *p, unsigned char *end);
