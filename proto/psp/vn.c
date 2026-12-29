/* PSPURP Ren'Py-subset player (prototype). MIT.
 * Plays the output of proto/convert.py: script.bin + img/*.tex + aud/*.mp3|pcm + font.bin.
 * argv[1] = game folder (else the EBOOT's folder), argv[2] = EBOOT to return to. L+R+Start quits.
 * Cross: advance / choose. Start: Save/Load/Quit menu. Triangle held: skip. Square: history. Circle: back in menus (say: hide the box; mouse mode: game menu, L hides the box).
 * Mouse mode: stick = cursor, Cross = click, d-pad Up/Down = wheel, Left/Right/L/R = focus moves (hide the cursor), Select+R toggles. */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspctrl.h>
#include <psppower.h>
#include <pspsdk.h>
#include <pspdebug.h>
#include <time.h>
#include <psprtc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <malloc.h>
#include <zlib.h>
#include <math.h>

#include "vn_audio.h"
#include "vn_movie.h"
#include "psp_exec.h"
#include "lastrun.h"
#include "pspurp_flip.h"
#include "pspurp_remote.h"
#include "vn_mem.h"

PSP_MODULE_INFO("PSPURPRenPy", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(-1024);
PSP_HEAP_THRESHOLD_SIZE_KB(4096);   /* this PSPSDK ignores a negative heap size: the heap is the largest free block minus
                                     * this threshold (default ~1 MB). 4 MB stay outside it: thread stacks, audio / video,
                                     * the PSPURP HOME menu's 272 KB overlay (STP: HOME went to the XMB dialog) and the
                                     * Memory Stick driver, which froze the card below ~1 MB free (HW 2026-12-04). Heap
                                     * memory never goes back to the system (one partition block), so this is the only
                                     * place the textures' share can be given to it: 3 MB left sessions at 2283 KB free
                                     * after init; the heap (46 MB on a 64 MB PSP) has far more room than STP's 24 MB peak */

#ifndef VN_VERSION
#define VN_VERSION "proto"
#endif
#ifndef SCR_W                   /* the host build (proto/host) draws at the game's own size: -DSCR_W=1920 -DSCR_H=1080 -DBUF_W=2048 */
#define SCR_W 480
#define SCR_H 272
#define BUF_W 512
#endif
#define FB_BYTES (BUF_W * SCR_H * 4)
#define SNAP_OFF (2 * FB_BYTES)

/* ------------------------------------------------------------------------------------------------ globals */
static volatile int exit_requested;
static int debug_flags;
/* ---- memory floors (HW 2026-12-04: with ~1 MB of user memory free STP froze within 20 s and the card lost ALL its
 * free space as one lost cluster chain; with 2.2 MB it ran clean; every earlier freeze started at 2283 KB).
 * Below MEM_SOFT the player gives back the user memory it holds outside the heap (the 256 KB reserve held from boot,
 * the idle movie decoder: sceMpegFinish + MPEGBASE) and logs what that freed; a movie starts only when what it takes
 * (measured at the first open) leaves free memory above MEM_CRIT. Only below MEM_CRIT, after that freeing, does it
 * refuse: no voice line or movie start, no background load, no card write (log lines go to stdout; saves, prefs and
 * persistent.bin wait in RAM and are written once memory is back, a save shows "Not saved - low memory").
 * Each floor clears MEM_HYST above itself. Textures live in the libc heap, which never returns memory to the
 * system: evicting them cannot raise free user memory (the heap's share is set by PSP_HEAP_THRESHOLD_SIZE_KB). */
#define MEM_SOFT_KB 1536
#define MEM_CRIT_KB 1024
#define MEM_HYST_KB 128
#define MEM_RESERVE_KB 256
static volatile int mem_low_flag, mem_soft_flag;           /* below MEM_CRIT / below MEM_SOFT */
static unsigned mem_checked_ms, mem_low_count, mem_soft_count;
static SceUID mem_reserve = -1;
#define MEMHOLD_MAX 1024
static SceUID memhold[MEMHOLD_MAX]; static int memhold_n; static unsigned memhold_until;   /* debug: memfree.txt */
static unsigned now_ms(void);
static void mem_free_own(unsigned fk);
static int mem_low(void) {               /* main thread only (it may close the movie decoder) */
	unsigned t = now_ms();
	if (t - mem_checked_ms >= 250 || !mem_checked_ms) {
		mem_checked_ms = t | 1;
		unsigned fk = vm_free_kb();
		int soft = fk < (mem_soft_flag ? MEM_SOFT_KB + MEM_HYST_KB : MEM_SOFT_KB);
		if (soft) { if (!mem_soft_flag) mem_soft_count++; mem_soft_flag = 1; mem_free_own(fk); fk = vm_free_kb(); }
		else mem_soft_flag = 0;
		int low = fk < (mem_low_flag ? MEM_CRIT_KB + MEM_HYST_KB : MEM_CRIT_KB);
		if (low != mem_low_flag) {
			char m[64]; snprintf(m, sizeof m, "free_kb=%u", fk);
			lr_tty_line(low ? "memory CRITICAL: no voice/movie starts, no card writes, " : "memory back above the critical floor, ", m);
			if (low) mem_low_count++;
			mem_low_flag = low;
			if (!low) lr_printf("mem", "critical floor cleared free_kb=%u (lows=%u)", fk, mem_low_count);
		}
	}
	return mem_low_flag;
}
static int mem_ok_gate(void) { return !mem_low_flag; }      /* for lastrun.c (no clock call from other threads) */
static char own_dir[256] = "ms0:/PSP/GAME/RENPY", game_dir[256], return_path[256];
static unsigned int __attribute__((aligned(64))) gu_list[128 * 1024];
static PspurpFlip flip;

static unsigned now_ms(void) { return (unsigned)(sceKernelGetSystemTimeWide() / 1000); }
static unsigned now_us(void) { return sceKernelGetSystemTimeLow(); }

/* ---- lastrun.log lines a game can repeat many times a second (a repeating screen timer, a screen shown / returned
 * per chat message, print() in a loop): every line is a Memory Stick open / write / close, so each kind is rate
 * limited per window of LQ_WIN_MS: each key (the screen, the timer node, the text...) is logged LQ_SAME times, at
 * most LQ_MAX lines of the kind in all. What is held back is counted and reported with the periodic stats (lq_flush). */
#define LQ_WIN_MS 30000u
#define LQ_MAX 40u
#define LQ_SAME 2u
#define LQ_KEYS 12
typedef struct { const char *what; unsigned t0, n, dropped, nk; int key[LQ_KEYS]; unsigned cnt[LQ_KEYS]; } LQuiet;
static LQuiet lq_show = { "screen show" }, lq_timer = { "screen timer" }, lq_ret = { "screen return / jump" },
              lq_act = { "screen input" }, lq_py = { "py print" }, lq_trans = { "trans" };
static LQuiet *const lq_all[] = { &lq_show, &lq_timer, &lq_ret, &lq_act, &lq_py, &lq_trans };
static int lq_ok(LQuiet *q, int key) {
	unsigned t = now_ms();
	if (!q->t0 || t - q->t0 >= LQ_WIN_MS) { q->t0 = t | 1; q->n = 0; q->nk = 0; }
	unsigned k = 0; while (k < q->nk && q->key[k] != key) k++;
	if (k == q->nk && k < LQ_KEYS) { q->key[k] = key; q->cnt[k] = 0; q->nk++; }
	if (q->n >= LQ_MAX || (k < LQ_KEYS && q->cnt[k] >= LQ_SAME)) { q->dropped++; return 0; }
	q->n++; if (k < LQ_KEYS) q->cnt[k]++;
	return 1;
}
static void lq_flush(void) {
	for (unsigned i = 0; i < sizeof lq_all / sizeof lq_all[0]; i++) if (lq_all[i]->dropped) {
		lr_printf("note", "%u %s line(s) not logged (repeats, rate limit)", lq_all[i]->dropped, lq_all[i]->what);
		lq_all[i]->dropped = 0;
	}
}
static int lq_hash(const char *s) { unsigned h = 2166136261u; while (*s) h = (h ^ (unsigned char)*s++) * 16777619u; return (int)h; }

/* ---- frame cost (lag on hardware): per frame the time of its parts and the work done, summed into windows that
 * lastrun.log reports as `frames=` lines (periodic, per transition, per shown-screen set). Times in us:
 * upd = update() (input, script, screen pass 0), scr0 = screen layout passes without drawing (in update),
 * scene = scene images, scr1 = screen pass that lays out + draws, emit = text / picture draw emission (scene + screens),
 * sync = waiting for the GE to finish the frame, idle = present + vsync pacing. Work per frame: nodes laid out,
 * s_measure calls (meas) / computed (mcalc, the rest came from the per-pass cache), word wraps, expression ops,
 * GE draw calls, texture binds (TexImage / CLUT loads), viewport nodes skipped in the draw pass (culled). */
typedef struct { unsigned upd, scr0, scene, scr1, emit, sync, idle, nodes, meas, mcalc, wraps, ops, draws, texs, culled; } FCost;
typedef struct { unsigned n, hist[64], max; unsigned long long sum; FCost c; unsigned long long w[8]; } FStat;
static FCost fc;                                /* the frame being made */
static FStat fs_per, fs_tr, fs_win;
static void fstat_add(FStat *s, unsigned period) {
	unsigned b = period / 1000; if (b > 63) b = 63;
	s->hist[b]++; s->n++; s->sum += period; if (period > s->max) s->max = period;
	s->c.upd += fc.upd; s->c.scr0 += fc.scr0; s->c.scene += fc.scene; s->c.scr1 += fc.scr1; s->c.emit += fc.emit; s->c.sync += fc.sync; s->c.idle += fc.idle;
	s->w[0] += fc.nodes; s->w[1] += fc.meas; s->w[2] += fc.mcalc; s->w[3] += fc.wraps; s->w[4] += fc.ops; s->w[5] += fc.draws; s->w[6] += fc.texs; s->w[7] += fc.culled;
}
static unsigned fstat_pct(const FStat *s, unsigned pct) {     /* ms bucket holding that percentile (63 = 63 ms or more) */
	unsigned want = (s->n * pct + 99) / 100, acc = 0;
	for (int b = 0; b < 64; b++) { acc += s->hist[b]; if (acc >= want) return b; }
	return 63;
}
static void fstat_log(FStat *s, const char *when) {
	if (s->n >= 2) {
		unsigned n = s->n;
		lr_printf("frames", "%s n=%u avg_us=%u p50_ms=%u p90_ms=%u p99_ms=%u max_us=%u | us/frame upd=%u scr0=%u scene=%u scr1=%u emit=%u sync=%u idle=%u | per frame nodes=%u meas=%u mcalc=%u wraps=%u ops=%u draws=%u texs=%u culled=%u",
		          when, n, (unsigned)(s->sum / n), fstat_pct(s, 50), fstat_pct(s, 90), fstat_pct(s, 99), s->max,
		          s->c.upd / n, s->c.scr0 / n, s->c.scene / n, s->c.scr1 / n, s->c.emit / n, s->c.sync / n, s->c.idle / n,
		          (unsigned)(s->w[0] / n), (unsigned)(s->w[1] / n), (unsigned)(s->w[2] / n), (unsigned)(s->w[3] / n), (unsigned)(s->w[4] / n), (unsigned)(s->w[5] / n), (unsigned)(s->w[6] / n), (unsigned)(s->w[7] / n));
	}
	memset(s, 0, sizeof *s);
}

static void leave(const char *reason) __attribute__((noreturn));
static void fatal(const char *msg) __attribute__((noreturn));

/* ------------------------------------------------------------------------------------------------ script data */
#define ES_MAX 64                /* expression stack: a define of 10 dicts x 13 keys needs 35 */
enum { OP_SAY = 1, OP_SHOW, OP_SCENE, OP_HIDE, OP_WITH, OP_PLAY, OP_STOP, OP_PAUSE, OP_MENU, OP_JUMP, OP_CALL, OP_RETURN,
       OP_JMPF, OP_SET, OP_QUEUE, OP_NOP, OP_MOVIE, OP_NVLCLEAR, OP_CAMERA, OP_INPUT,
       OP_JUMPV, OP_LEAVE, OP_ARET, OP_AUTOSAVE,         /* python blocks (pycompile.py): jump/call by name, leave / end a screen action subroutine */
       OP_EVAL, OP_SETL, OP_PRET, OP_LOG,                /* classes and objects (pyobj.c): call statement, set local, function return, print() */
       OP_SCALL, OP_FRCLR,                               /* a call that may interact (VM frame, pyobj.c vm_enter), leave every frame (renpy.jump) */
       OP_SAYNW,                                         /* who(what, interact=False): the box is shown under the next interaction */
       OP_ZORDER,                                        /* show ... zorder z: the next SHOW's zorder */
       OP_SCREEN = 64 /* screen.c */ };
enum { E_END, E_INT, E_VAR, E_STR, E_BIN, E_NOT, E_NEG, E_RAND, E_CHOICE, E_LIST, E_DICT, E_IN, E_LEN, E_INDEX, E_APPEND, E_REMOVE, E_CLEAR, E_SETITEM, E_ADD, E_PLAYING,
       E_TIME, E_SHUFFLE, E_PICK, E_FLT, E_SCRSHOWN };       /* value types: 0 int, 1 string id, 2 list, 3 dict, 4 float (bits) */
typedef struct { int path; short ox, oy, w, h; unsigned short ow, oh; unsigned char kind, fmt; unsigned color; } FileRec;
typedef struct { int attr, group, file; unsigned char dflt; short own; int cond; } Ent;   /* cond: 1 + its LCN1 words offset, 0: none; own: 1 + its OWNP row */
/* OWNP section: the place a picture has of its own (`show text`, Text(xalign=)). Bit i of set / rel: x, y, x anchor, y anchor given / a fraction */
typedef struct { int set, rel; float v[4]; } OwnP;
static OwnP *ownp; static int nownp;
static int *lcw;                  /* LCN1 words per conditional layer: n_all, n_any, n_not, then the attribute sids */
typedef struct { int name, layered, n; Ent *e; } Tag;
typedef struct { short x, xa, y, ya, zoom, alpha; } Place;
typedef struct { int name; unsigned color; int image; unsigned char nvl, centered; } Char;
static int novlf, ovlf[8];          /* OVLF: overlay functions (screen action lists run at the start of each interaction) */
static int ncscr, (*cscr)[3];      /* CSCR: a character's own say screen (Character(screen=)) + its who / what parameter variables */
static int say_cps_over;          /* the say screen's `what` text slow_cps (0: the preference) */
static int nvl_scr = -1, nvl_dvar = -1;
static int afm_var = -2;            /* preferences.afm_enable: the game's session auto-forward switch (-1: none) */
static int var_by_name(const char *nm);   /* NVLS: the game's nvl screen shows NVL lines (dialogue = [[who, what], ...]) */

static int scr_w, scr_h, mm_bg, mm_music, start_pc, game_name;
/* Ren'Py's special labels: `splashscreen` once at launch, `before_main_menu` each time before the title
 * (boot_phase 1 / 2 while they run; their final return opens the title) */
static int boot_splash_pc = -1, boot_bmm_pc = -1, boot_phase;
static void boot_next(void);
static void scr_reset(void);
#define SCRIPT_FORMAT 9        /* script.bin version this player reads (convert.py SCRIPT_VERSION; 7: OP_ZORDER used; 8: stereo / 44.1 kHz effects; 9: parts of sounds, sounds named at run time) */
#define SCRIPT_FORMAT_MIN 3    /* 3: no classes / objects; lists are copied on assignment */
static int script_fmt = SCRIPT_FORMAT;
static int pyc_load(const int *w, int nw);
static int nstr; static char **str;
#define NDYN 32
static int ndyn, dyn_sid[NDYN];          /* string ids that hold typed text (renpy.input) */
static int nfile; static FileRec *files;
static int ntag; static Tag *tags;
static int nplace; static Place *places;
static int nchar; static Char *chars;
static int nvar; static int *var_name, *var_init, *vars; static unsigned char *var_str, *var_str_init;
static int nlabel; static int *label_name, *label_pc; static unsigned *label_fp;    /* LFP1: per-label fingerprints (saves) */
static int nexpr; static int *exprs;
static int ncode; static int *code;
static unsigned script_bytes;
/* MOVI section (script.bin v2): movies (file kind 5, PSMF + poster still + audio) and frame loops (kind 6) */
typedef struct { int fid; unsigned char kind, flags; short pad; int first, n, ticks, audio; } MovieRec;
static int ncsw, *csw_fid, *csw_n, **csw_rows;     /* CSW1: run-time ConditionSwitch pictures (file kind 7) */
static int neach; static int *each_fid, *each_var, *each_n; static int **each_rows;
typedef struct { int var, maxc, n; unsigned char *blend; unsigned *col; float *th; } RcSpec;   /* col/th: [n][4 ch][maxc] */
static int nrc; static RcSpec *rcs;
#include "particles.h"
/* GRP1: groups (Composite / Fixed / layeredimage): children (x, y offsets in screen pixels, file) */
typedef struct { float x, y; int f; } GKid;
static int ngrp; static int *grp_fid, *grp_n; static GKid **grp_kids;
static int nmovie; static MovieRec *movies; static short *movie_of_file;   /* file -> movie index (-1) */
/* ATL1 section: animated transforms (see convert.py atl_compile); Shown.place < -1 = program at -2 - place */
static int natl; static int *atl_words;
static int ngui; static int *gui_key, *gui_val;
/* SAYL: per character say look: what font, colour (ABGR, 0 = default), text align (permil, -1), x, y (-99999 = default), width, who font */
typedef struct { int font; unsigned color; int align, x, y, w, who_font; } SayRow;
/* SIDE: per character side image tag (-1 none) and image name; side_attr: its last say attributes */
static int nside; static int (*side)[2]; static char (*side_attr)[64];
static int nsayl; static SayRow *sayl;
static int nfvar; static int (*fvar)[3];          /* FVAR: font -> its Small / Large variant */
static int nsfmap, *sfmap;                        /* FMAP: screen text fonts -> atlas entry */
static int nlinit; static unsigned char *linit_kind; static int *linit_n; static int **linit_v; static unsigned char **linit_f;
void var_list_reset(int var);
typedef struct { int font, w, align; float x, y; unsigned color; } SayCol;
static SayCol say_col(int c, int by);
static const SayRow *say_row(int c) { return c >= 0 && c < nsayl ? &sayl[c] : NULL; }   /* GUI1 section: the game's GUI (skin.c) */
/* TXST section: text outlines; row 0 = the game's say styles, row 1 + c = character c (size 255 = inherit) */
typedef struct { unsigned char what, who; unsigned what_col, who_col; } TxOutline;
static int ntxst; static TxOutline *txst;
static int eval(int e);
static int scr_shown_name(int nm);
/* a ConditionSwitch picture (kind 7): the file of the first branch whose condition holds now (-1: none) */
static int ent_file(int f) {
	for (int d = 0; d < 4 && f >= 0 && f < nfile && files[f].kind == 7; d++) {
		int k; for (k = 0; k < ncsw && csw_fid[k] != f; k++) ;
		if (k == ncsw) return -1;
		int nf = -1; for (int j = 0; j < csw_n[k]; j++) if (eval(csw_rows[k][2 * j])) { nf = csw_rows[k][2 * j + 1]; break; }
		f = nf;
	}
	return f;
}
static int movie_idx(int f) { return f >= 0 && f < nfile && movie_of_file && movie_of_file[f] >= 0 ? movie_of_file[f] : -1; }
static int gx = 0, gy = 1, gw = SCR_W, gh = SCR_H - 2;    /* game area on screen: scaled to fit, centred (pillar/letterbox) */
static float atl_sc = 1;      /* game pixels -> PSP pixels (ATL values from expressions) */

/* data.pak (RPK1): all game data in one file; a path "@<offset> <size> <pak path>" names a member */
static char pak_file[300]; static int npak; static char **pak_name; static unsigned *pak_off, *pak_size;
static void pak_open(void) {
	snprintf(pak_file, sizeof pak_file, "%s/data.pak", game_dir);
	SceUID f = sceIoOpen(pak_file, PSP_O_RDONLY, 0);
	if (f < 0) { pak_file[0] = 0; return; }
	unsigned h[4];
	if (sceIoRead(f, h, 12) != 12 || (memcmp(h, "RPK1", 4) && memcmp(h, "RPK2", 4))) { sceIoClose(f); pak_file[0] = 0; return; }
	if (!memcmp(h, "RPK2", 4) && sceIoRead(f, &h[3], 4) != 4) { sceIoClose(f); pak_file[0] = 0; return; }   /* RPK2: + format version */
	char *idx = malloc(h[2]);
	if (!idx || sceIoRead(f, idx, h[2]) != (int)h[2]) { free(idx); sceIoClose(f); pak_file[0] = 0; return; }
	sceIoClose(f);
	npak = h[1]; pak_name = malloc(npak * sizeof(char *)); pak_off = malloc(npak * 4); pak_size = malloc(npak * 4);
	char *p = idx;
	for (int i = 0; i < npak; i++) {        /* names stay in idx; the length field becomes the terminator slot */
		unsigned short l; memcpy(&l, p, 2); char *nm = p + 2;
		memcpy(&pak_off[i], nm + l, 4); memcpy(&pak_size[i], nm + l + 4, 4);
		memmove(p, nm, l); p[l] = 0; pak_name[i] = p; p = nm + l + 8;
	}
}
static int pak_find(const char *rel) {                /* names are sorted (script.bin, font.bin first) */
	for (int i = 0; i < 2 && i < npak; i++) if (!strcmp(pak_name[i], rel)) return i;
	int lo = 2, hi = npak - 1;
	while (lo <= hi) { int m = (lo + hi) / 2, c = strcmp(pak_name[m], rel); if (!c) return m; if (c < 0) lo = m + 1; else hi = m - 1; }
	return -1;
}
static void data_path(const char *rel, char *out, int n) {
	int i = pak_file[0] ? pak_find(rel) : -1;
	if (i >= 0) snprintf(out, n, "@%u %u %s", pak_off[i], pak_size[i], pak_file);
	else snprintf(out, n, "%s/%s", game_dir, rel);
}
/* data.pak stays open: one fd for the main thread, one for the loader thread (fd positions are per fd) */
static SceUID pak_fd_main = -1, pak_fd_loader = -1;
static unsigned io_reads, io_bytes, io_us;
/* reads a whole file / pak member into memory (one seek, large reads) */
static unsigned char *vread(const char *path, int *len, SceUID *pfd) {
	unsigned off = 0, sz = 0; char real[300]; SceUID f; int own = 1;
	unsigned t0 = sceKernelGetSystemTimeLow();
	if (path[0] == '@') {
		if (sscanf(path + 1, "%u %u %299[^\n]", &off, &sz, real) != 3) return NULL;
		if (*pfd < 0) *pfd = sceIoOpen(real, PSP_O_RDONLY, 0);
		f = *pfd; own = 0;
		if (f < 0) return NULL;
		sceIoLseek32(f, off, PSP_SEEK_SET);
	} else {
		f = sceIoOpen(path, PSP_O_RDONLY, 0);
		if (f < 0) return NULL;
		sz = sceIoLseek32(f, 0, PSP_SEEK_END); sceIoLseek32(f, 0, PSP_SEEK_SET);
	}
	unsigned char *b = malloc(sz + 1);
	int got = 0, retried = 0;
again:
	while (b && got < (int)sz) {        /* 256 KB pieces: the audio threads get reads in between */
		int want = sz - got > 262144 ? 262144 : sz - got, r = sceIoRead(f, b + got, want);
		if (r <= 0) break;
		got += r;
	}
	if (b && got != (int)sz && !own && !retried) {    /* the pak fd went stale (sleep/resume): reopen once */
		sceIoClose(*pfd); *pfd = f = sceIoOpen(real, PSP_O_RDONLY, 0); retried = 1; got = 0;
		if (f >= 0) { sceIoLseek32(f, off, PSP_SEEK_SET); goto again; }
	}
	if (own) sceIoClose(f);
	if (!b || got != (int)sz) { free(b); return NULL; }
	b[sz] = 0; if (len) *len = sz;
	io_reads++; io_bytes += sz; io_us += sceKernelGetSystemTimeLow() - t0;
	return b;
}
/* opens a plain path or a pak member, positioned at its start */
static SceUID vopen(const char *path, int *size) {
	if (path[0] == '@') {
		unsigned off, sz; char real[300];
		if (sscanf(path + 1, "%u %u %299[^\n]", &off, &sz, real) != 3) return -1;
		SceUID f = sceIoOpen(real, PSP_O_RDONLY, 0);
		if (f >= 0) sceIoLseek32(f, off, PSP_SEEK_SET);
		if (size) *size = sz;
		return f;
	}
	SceUID f = sceIoOpen(path, PSP_O_RDONLY, 0);
	if (f >= 0 && size) { *size = sceIoLseek32(f, 0, PSP_SEEK_END); sceIoLseek32(f, 0, PSP_SEEK_SET); }
	return f;
}
static unsigned char *slurp(const char *path, int *len) {
	if (path[0] == '@') return vread(path, len, &pak_fd_main);
	int n;
	SceUID f = vopen(path, &n);
	if (f < 0) return NULL;
	unsigned char *b = malloc(n + 1);
	if (!b) { sceIoClose(f); return NULL; }
	int r = sceIoRead(f, b, n); sceIoClose(f);
	if (r != n) { free(b); return NULL; }
	b[n] = 0; if (len) *len = n;
	return b;
}

#define RD(T) ({ T v_; memcpy(&v_, p, sizeof(T)); p += sizeof(T); v_; })
static int (*tlay)[2], ntlay;                             /* TLAY: tag -> a layer other than master the script shows it on */
static int (*anam)[4], nanam;                             /* ANAM: original name -> file for music, voice, effects (-1 = not played there; audio_items.c) */
static void load_script(void) {
	char path[320]; int len;
	data_path("script.bin", path, sizeof path);
	unsigned char *b = slurp(path, &len), *p = b;
	if (!b) fatal("script.bin not found in the game folder (run proto/convert.py)");
	script_bytes = len;
	if (memcmp(p, "RVN1", 4)) fatal("script.bin: bad magic");
	p += 4;
	{   /* format version: games converted for another player version are refused with a plain message */
		unsigned ver = RD(unsigned);
		lr_printf("script", "format=%u player_format=%u", ver, SCRIPT_FORMAT);
		script_fmt = (int)ver;
		if (ver < SCRIPT_FORMAT_MIN) fatal("This game needs re-converting: it was converted for an older PSPURP Ren'Py player. Add it to PSPURP again (Rebuild for the PSP).");
		if (ver > SCRIPT_FORMAT) fatal("This game was converted for a newer PSPURP Ren'Py player. Update PSPURP and sync the PSP again.");
	}
	scr_w = RD(unsigned short); scr_h = RD(unsigned short); mm_bg = RD(int); mm_music = RD(int);
	start_pc = RD(int); game_name = RD(int);
	nstr = RD(unsigned); unsigned sbl = RD(unsigned);
	str = malloc((nstr + 1) * sizeof(char *)); char *sb = malloc(sbl + nstr + 1);
	for (int i = 0; i < nstr; i++) { int l = RD(unsigned short); memcpy(sb, p, l); sb[l] = 0; str[i] = sb; sb += l + 1; p += l; }
	ndyn = 0;      /* renpy.input slots: 64-byte placeholders "\x7fDYNnn..." the typed text is written into */
	for (int i = 0; i < nstr; i++) if (str[i][0] == 0x7f && !strncmp(str[i] + 1, "DYN", 3) && ndyn < NDYN) { dyn_sid[ndyn++] = i; str[i][0] = 0; }
	str[nstr] = sb; *sb = 0;   /* "": target of every out-of-range string id (validated below) */
	nfile = RD(unsigned); files = calloc(nfile, sizeof(FileRec));
	for (int i = 0; i < nfile; i++) {
		FileRec *f = &files[i]; f->path = RD(unsigned short); f->ox = RD(short); f->oy = RD(short); f->w = RD(short); f->h = RD(short);
		f->ow = RD(unsigned short); f->oh = RD(unsigned short); f->kind = RD(unsigned char); f->fmt = RD(unsigned char);
	}
	RD(unsigned); for (int i = 0; i < nfile; i++) files[i].color = RD(unsigned);
	ntag = RD(unsigned); tags = calloc(ntag, sizeof(Tag));
	for (int i = 0; i < ntag; i++) {
		tags[i].name = RD(int); tags[i].layered = RD(unsigned char);
		if (tags[i].layered & 0x80) { tags[i].layered &= 1; tags[i].n = RD(unsigned short); } else tags[i].n = RD(unsigned char);
		tags[i].e = calloc(tags[i].n + 1, sizeof(Ent));
		for (int j = 0; j < tags[i].n; j++) { Ent *e = &tags[i].e[j]; e->attr = RD(int); e->group = RD(int); e->file = RD(int); e->dflt = RD(unsigned char); }
	}
	nplace = RD(unsigned); places = malloc(nplace * sizeof(Place) + 1); memcpy(places, p, nplace * sizeof(Place)); p += nplace * sizeof(Place);
	nchar = RD(unsigned); chars = calloc(nchar + 1, sizeof(Char));
	for (int i = 0; i < nchar; i++) { chars[i].name = RD(int); chars[i].color = RD(unsigned); chars[i].image = RD(int); chars[i].nvl = RD(unsigned char); chars[i].centered = RD(unsigned char); }
	nvar = RD(unsigned); var_name = malloc(nvar * 4 + 4); var_init = malloc(nvar * 4 + 4); vars = malloc(nvar * 4 + 4);
	var_str = calloc(nvar + 1, 1); var_str_init = calloc(nvar + 1, 1);
	for (int i = 0; i < nvar; i++) { var_name[i] = RD(int); var_str_init[i] = var_str[i] = RD(unsigned char); var_init[i] = RD(int); vars[i] = var_init[i]; }
	nlabel = RD(unsigned); label_name = malloc(nlabel * 4 + 4); label_pc = malloc(nlabel * 4 + 4);
	for (int i = 0; i < nlabel; i++) { label_name[i] = RD(int); label_pc[i] = RD(int); }
	nexpr = RD(unsigned); exprs = malloc(nexpr * 4 + 4); memcpy(exprs, p, nexpr * 4); p += nexpr * 4;
	ncode = RD(unsigned); code = malloc(ncode * 4 + 4); memcpy(code, p, ncode * 4); p += ncode * 4;
	while (p + 8 <= b + len) {             /* v2 trailing sections */
		char tag[4]; memcpy(tag, p, 4); p += 4; unsigned cnt = RD(unsigned);
		if (!memcmp(tag, "MOVI", 4) && p + cnt * sizeof(MovieRec) <= b + len) {
			nmovie = cnt; movies = malloc(cnt * sizeof(MovieRec) + 1); memcpy(movies, p, cnt * sizeof(MovieRec)); p += cnt * sizeof(MovieRec);
		} else if (!memcmp(tag, "CSW1", 4)) {
			ncsw = cnt; csw_fid = calloc(cnt + 1, 4); csw_n = calloc(cnt + 1, 4); csw_rows = calloc(cnt + 1, sizeof(int *));
			for (unsigned i = 0; i < cnt && p + 8 <= b + len; i++) {
				csw_fid[i] = RD(int); int k = RD(int); if (k < 0 || p + k * 8 > b + len) { ncsw = i; break; }
				csw_n[i] = k; csw_rows[i] = malloc(k * 8 + 8); memcpy(csw_rows[i], p, k * 8); p += k * 8;
			}
		} else if (!memcmp(tag, "FVAR", 4) && p + cnt * 12 <= b + len) {   /* text size variants: font, small, large */
			nfvar = cnt; fvar = malloc(cnt * 12 + 12); memcpy(fvar, p, cnt * 12); p += cnt * 12;
		} else if (!memcmp(tag, "LST1", 4)) {        /* initial values of list/dict variables */
			nlinit = cnt; linit_kind = calloc(cnt + 1, 1); linit_n = calloc(cnt + 1, 4); linit_v = calloc(cnt + 1, sizeof(int *)); linit_f = calloc(cnt + 1, sizeof(char *));
			for (unsigned i = 0; i < cnt && p + 5 <= b + len; i++) {
				linit_kind[i] = RD(unsigned char); unsigned k = RD(unsigned);
				if (p + k * 5 > b + len) { nlinit = i; break; }
				linit_n[i] = k; linit_v[i] = malloc(k * 4 + 4); linit_f[i] = malloc(k + 1);
				for (unsigned j = 0; j < k; j++) { linit_f[i][j] = RD(unsigned char); linit_v[i][j] = RD(int); }
			}
		} else if (!memcmp(tag, "NVLS", 4) && p + cnt * 8 <= b + len) {      /* the game's nvl screen + its dialogue variable */
			if (cnt) { int v2[2]; memcpy(v2, p, 8); nvl_scr = v2[0]; nvl_dvar = v2[1]; } p += cnt * 8;
		} else if (!memcmp(tag, "OVLF", 4) && p + cnt * 4 <= b + len) {      /* config.overlay_functions: action lists */
			novlf = cnt < 8 ? cnt : 8; memcpy(ovlf, p, novlf * 4); p += cnt * 4;
		} else if (!memcmp(tag, "CSCR", 4) && p + cnt * 12 <= b + len) {      /* per character: say screen, who / what variables */
			ncscr = cnt < nchar ? cnt : nchar; cscr = malloc(cnt * 12 + 12); memcpy(cscr, p, cnt * 12); p += cnt * 12;
		} else if (!memcmp(tag, "SIDE", 4) && p + cnt * 8 <= b + len) {
			nside = cnt; side = malloc(cnt * 8 + 8); memcpy(side, p, cnt * 8); p += cnt * 8;
			side_attr = calloc(cnt + 1, sizeof *side_attr);
		} else if (!memcmp(tag, "SAYL", 4) && p + cnt * 28 <= b + len) {
			nsayl = cnt; sayl = malloc(cnt * sizeof(SayRow) + 1); memcpy(sayl, p, cnt * sizeof(SayRow)); p += cnt * sizeof(SayRow);
		} else if (!memcmp(tag, "GUI1", 4) && p + cnt * 8 <= b + len) {
			ngui = cnt; gui_key = malloc(cnt * 4 + 4); gui_val = malloc(cnt * 4 + 4);
			for (unsigned i = 0; i < cnt; i++) { gui_key[i] = RD(int); gui_val[i] = RD(int); if ((unsigned)gui_key[i] >= (unsigned)nstr) gui_key[i] = nstr; }
		} else if (!memcmp(tag, "ATL1", 4) && p + cnt * 4 <= b + len) {
			natl = cnt; atl_words = malloc(cnt * 4 + 4); memcpy(atl_words, p, cnt * 4); p += cnt * 4;
		} else if (!memcmp(tag, "TXST", 4) && p + cnt * 10 <= b + len) {
			txst = malloc(cnt * sizeof(TxOutline) + 1); ntxst = cnt;
			for (unsigned i = 0; i < cnt; i++) { txst[i].what = RD(unsigned char); txst[i].what_col = RD(unsigned); txst[i].who = RD(unsigned char); txst[i].who_col = RD(unsigned); }
		} else if (!memcmp(tag, "FMAP", 4) && p + cnt * 4 <= b + len) {
			nsfmap = cnt; sfmap = malloc(cnt * 4 + 4); memcpy(sfmap, p, cnt * 4); p += cnt * 4;
		} else if (!memcmp(tag, "PYC1", 4) && p + cnt * 4 <= b + len) {      /* subroutines + classes (pyobj.c) */
			int *w = malloc(cnt * 4 + 4); memcpy(w, p, cnt * 4); p += cnt * 4;
			if (pyc_load(w, cnt) < 0) lr_printf("warn", "script.bin: bad PYC1 section");
			free(w);
		} else if (!memcmp(tag, "ANAM", 4) && p + cnt * 16 <= b + len) {      /* sounds the game names at run time (audio_items.c) */
			nanam = cnt; anam = malloc(cnt * 16 + 16); memcpy(anam, p, cnt * 16); p += cnt * 16;
		} else if (!memcmp(tag, "LFP1", 4) && p + cnt * 4 <= b + len) {
			if ((int)cnt == nlabel) { label_fp = malloc(cnt * 4 + 4); memcpy(label_fp, p, cnt * 4); }
			p += cnt * 4;
		} else if (!memcmp(tag, "BOOT", 4) && p + cnt * 8 <= b + len) {      /* splashscreen / before_main_menu labels */
			/* p is not 4-byte aligned here (TXST rows are 10 bytes): the real PSP faults on unaligned int loads
			 * (PPSSPP does not), so section readers copy with memcpy / RD, never through pointer casts */
			if (cnt >= 1) { memcpy(&boot_splash_pc, p, 4); memcpy(&boot_bmm_pc, p + 4, 4); }
			p += cnt * 8;
		} else if (!memcmp(tag, "GRP1", 4)) {
			ngrp = cnt; grp_fid = calloc(cnt + 1, 4); grp_n = calloc(cnt + 1, 4); grp_kids = calloc(cnt + 1, sizeof(GKid *));
			for (unsigned i = 0; i < cnt && p + 8 <= b + len; i++) {
				grp_fid[i] = RD(int); int k = RD(int); if (k < 0 || p + k * 12 > b + len) { ngrp = i; break; }
				grp_n[i] = k; grp_kids[i] = malloc(k * sizeof(GKid) + 4); memcpy(grp_kids[i], p, k * 12); p += k * 12;
			}
		} else if (!memcmp(tag, "EACH", 4)) {
			neach = cnt; each_fid = calloc(cnt + 1, 4); each_var = calloc(cnt + 1, 4); each_n = calloc(cnt + 1, 4); each_rows = calloc(cnt + 1, sizeof(int *));
			for (unsigned i = 0; i < cnt && p + 12 <= b + len; i++) {
				each_fid[i] = RD(int); each_var[i] = RD(int); int k = RD(int); if (k < 0 || p + k * 8 > b + len) { neach = i; break; }
				each_n[i] = k; each_rows[i] = malloc(k * 8 + 8); memcpy(each_rows[i], p, k * 8); p += k * 8;
			}
		} else if (!memcmp(tag, "LCN1", 4)) {          /* layeredimage layers' if_all / if_any / if_not */
			int nw = 0, cap = 0; free(lcw); lcw = NULL;
			for (unsigned i = 0; i < cnt && p + 20 <= b + len; i++) {
				int ti = RD(int), ej = RD(int), na = RD(int), ny = RD(int), nn = RD(int), k = na + ny + nn;
				if (na < 0 || ny < 0 || nn < 0 || k > 4096 || p + k * 4 > b + len) break;
				if (nw + 3 + k > cap) { cap = (nw + 3 + k) * 2 + 64; int *nl = realloc(lcw, cap * 4); if (!nl) break; lcw = nl; }
				lcw[nw] = na; lcw[nw + 1] = ny; lcw[nw + 2] = nn; memcpy(&lcw[nw + 3], p, k * 4); p += k * 4;
				if (ti >= 0 && ti < ntag && ej >= 0 && ej < tags[ti].n) tags[ti].e[ej].cond = nw + 1;
				nw += 3 + k;
			}
		} else if (!memcmp(tag, "TLAY", 4) && p + cnt * 8 <= b + len) {
			ntlay = cnt; tlay = malloc(cnt * 8 + 8); memcpy(tlay, p, cnt * 8); p += cnt * 8;
		} else if (!memcmp(tag, "OWNP", 4) && cnt < 32767 && p + cnt * 32 <= b + len) {
			nownp = 0; ownp = malloc(cnt * sizeof(OwnP) + 1); if (!ownp) break;
			for (unsigned i = 0; i < cnt; i++) {
				int ti = RD(int), ej = RD(int); OwnP *o = &ownp[nownp++]; memcpy(o, p, sizeof *o); p += sizeof *o;
				if (ti >= 0 && ti < ntag && ej >= 0 && ej < tags[ti].n) tags[ti].e[ej].own = nownp;
			}
		} else if (!memcmp(tag, "RCL1", 4)) {
			nrc = 0; rcs = calloc(cnt + 1, sizeof(RcSpec));
			for (unsigned i = 0; i < cnt && p + 12 <= b + len; i++) {
				RcSpec *r = &rcs[i]; r->var = RD(int); r->maxc = RD(int); r->n = RD(int);
				if (r->maxc < 2 || r->maxc > 8 || r->n < 2 || r->n > 64 || p + r->n * (4 + 32 * r->maxc) > b + len) break;
				r->blend = malloc(r->n); r->col = malloc(r->n * 16 * r->maxc); r->th = malloc(r->n * 16 * r->maxc);
				for (int j = 0; j < r->n; j++) {
					r->blend[j] = RD(int);
					for (int ch = 0; ch < 4; ch++) {
						memcpy(&r->col[(j * 4 + ch) * r->maxc], p, 4 * r->maxc); p += 4 * r->maxc;
						memcpy(&r->th[(j * 4 + ch) * r->maxc], p, 4 * r->maxc); p += 4 * r->maxc;
					}
				}
				nrc = i + 1;
			}
		} else if (!memcmp(tag, "PART", 4)) {          /* moving particles: their file record is an empty group */
			npart = 0; parts = calloc(cnt < 256 ? cnt + 1 : 1, sizeof(PartRec));
			for (unsigned i = 0; parts && cnt < 256 && i < cnt && p + 72 <= b + len; i++) {
				PartRec *r = &parts[npart]; r->fid = RD(int); r->img = RD(int); r->n = RD(int); r->flags = RD(int);
				r->border = RD(float); for (int j = 0; j < 2; j++) r->xs[j] = RD(float); for (int j = 0; j < 2; j++) r->ys[j] = RD(float); r->start = RD(float);
				for (int j = 0; j < 2; j++) r->al[j] = RD(float); for (int j = 0; j < 2; j++) r->zo[j] = RD(float);
				r->path = RD(int); r->mw = RD(int); r->mh = RD(int); r->cell = RD(int); int mb = r->mw * r->mh;
				if (r->mw < 0 || r->mh < 0 || r->mw > 512 || r->mh > 512 || p + mb > b + len) break;
				if (mb && r->cell > 0 && (r->mask = malloc(mb))) memcpy(r->mask, p, mb);
				p += (mb + 3) & ~3;
				if (r->n > PT_MAX) r->n = PT_MAX;
				if (r->fid < 0 || r->fid >= nfile || r->img < 0 || r->img >= nfile || r->n < 1) { free(r->mask); r->mask = NULL; continue; }
				files[r->fid].kind = 11; npart++;
			}
			if (p + 4 <= b + len) p = paths_read(p, b + len);
			for (int i = 0; i < npart; i++) if (parts[i].path >= nppath) parts[i].path = -2;       /* its paths are missing: not drawn */
		} else break;                        /* unknown section: stop (newer converter) */
	}
	for (int i = 0; i < nvar; i++) if (var_str_init[i] == 2 || var_str_init[i] == 3) var_list_reset(i);
	movie_of_file = malloc((nfile + 1) * sizeof(short)); for (int i = 0; i <= nfile; i++) movie_of_file[i] = -1;
	for (int i = 0; i < nmovie && i < 32767; i++)
		if (movies[i].fid >= 0 && movies[i].fid < nfile && movies[i].first >= 0 && movies[i].first + (movies[i].kind == 6 ? movies[i].n : 1) <= nfile) movie_of_file[movies[i].fid] = i;
	free(b);
	/* validate every string id the tables hold (a bad id would dereference string bytes as a pointer) */
	unsigned bad = 0;
#define SID(x) do { if ((unsigned)(x) >= (unsigned)nstr && (x) != -1) { (x) = nstr; bad++; } } while (0)
	for (int i = 0; i < nfile; i++) { int v = files[i].path; SID(v); files[i].path = v; }
	for (int i = 0; i < ntag; i++) { SID(tags[i].name); for (int j = 0; j < tags[i].n; j++) SID(tags[i].e[j].attr); }
	for (int i = 0; i < nchar; i++) SID(chars[i].name);
	for (int i = 0; i < nvar; i++) SID(var_name[i]);
	for (int i = 0; i < nlabel; i++) SID(label_name[i]);
	SID(game_name);
	if (bad) lr_printf("warn", "script.bin: %u out-of-range string ids (old converter?)", bad);
	{	/* same fit as convert.py geom(): min(480/w, 272/h), centred */
		float sc = (float)SCR_W / scr_w < (float)SCR_H / scr_h ? (float)SCR_W / scr_w : (float)SCR_H / scr_h;
		gw = (int)(scr_w * sc + 0.5f); gh = (int)(scr_h * sc + 0.5f); gx = (SCR_W - gw) / 2; gy = (SCR_H - gh) / 2; atl_sc = sc;
	}
}

/* ------------------------------------------------------------------------------------------------ memory stats */
static unsigned heap_peak, tex_bytes, tex_peak, tex_budget;
static void mem_sample(void) {
	struct mallinfo mi = mallinfo();
	if ((unsigned)mi.uordblks > heap_peak) heap_peak = mi.uordblks;
	if (tex_bytes > tex_peak) tex_peak = tex_bytes;
}

/* ------------------------------------------------------------------------------------------------ textures (LRU cache) */
/* A texture = one converted image: up to 512x512 tiles (RTX2), 16-bit, each tile its own GE texture. */
typedef struct { void *px; short x, y, w, h, stride; } Tile;
typedef struct { int file; int w, h, fmt, extra, bytes, ntiles; Tile *tl; unsigned used; unsigned *pal, *clut; float clut_v; } Tex;   /* fmt 2: 8-bit indexed, pal = source palette, clut = recoloured */
#define MAXTEX 128
static Tex texs[MAXTEX]; static int ntex;
static unsigned frame_no, tex_loads, tex_load_us_total, tex_load_us_max, tex_evictions, tex_over_budget, preloads;

static void free_tex(Tex *t) { for (int i = 0; i < t->ntiles; i++) free(t->tl[i].px); free(t->tl); t->tl = NULL; t->ntiles = 0; free(t->pal); free(t->clut); t->pal = t->clut = NULL; }

/* -2 = out of memory (caller may evict and retry), -1 = bad file. The whole member is read at once (pfd: the
 * calling thread's pak fd), then its tiles are inflated from memory. */
static int read_tex_fd(const char *path, Tex *t, SceUID *pfd) {
	int len; unsigned char *m = vread(path, &len, pfd);
	if (!m) return -1;
	unsigned char *h = m;
	if (len < 24 || memcmp(h, "RTX2", 4)) { free(m); return -1; }
	unsigned short fmt, w, hh, nt; unsigned extra;
	memcpy(&fmt, h + 4, 2); memcpy(&w, h + 6, 2); memcpy(&hh, h + 8, 2); memcpy(&extra, h + 18, 4); memcpy(&nt, h + 22, 2);
	if (nt == 0 || nt > 64 || 24 + nt * 14 > len) { free(m); return -1; }
	unsigned char *th = h + 24, *z = th + nt * 14;
	int bpp = fmt == 2 ? 1 : 2;
	unsigned *pal = NULL, *clut = NULL;
	if (fmt == 2) {                       /* indexed: 256 RGBA palette entries after the tile table */
		if (z + 1024 > m + len) { free(m); return -1; }
		pal = malloc(1024); clut = memalign(16, 1024);
		if (!pal || !clut) { free(pal); free(clut); free(m); return -2; }
		memcpy(pal, z, 1024); memcpy(clut, z, 1024); z += 1024;
	}
	Tile *tl = calloc(nt, sizeof(Tile));
	if (!tl) { free(pal); free(clut); pal = clut = NULL; }
	if (!tl) { free(m); return -2; }
	int bytes = 0, r = 0;
	for (int i = 0; i < nt && r == 0; i++) {
		unsigned short v[5]; unsigned zl;
		memcpy(v, th + i * 14, 10); memcpy(&zl, th + i * 14 + 10, 4);
		tl[i].x = v[0]; tl[i].y = v[1]; tl[i].w = v[2]; tl[i].h = v[3]; tl[i].stride = v[4];
		if (z + zl > m + len) { r = -1; break; }
		uLongf outlen = (uLongf)v[4] * v[3] * bpp;
		tl[i].px = memalign(16, outlen + 1024);   /* slack: a row is fetched as a power-of-two width */
		if (!tl[i].px) { r = -2; break; }
		if (uncompress(tl[i].px, &outlen, z, zl) != Z_OK) { r = -1; break; }
		z += zl;
		sceKernelDcacheWritebackRange(tl[i].px, outlen);
		bytes += outlen;
	}
	free(m);
	t->tl = tl; t->ntiles = nt; t->pal = pal; t->clut = clut; t->clut_v = -1e9f;
	if (r < 0) { for (int i = 0; i < nt; i++) free(tl[i].px); free(tl); t->tl = NULL; t->ntiles = 0; free(pal); free(clut); t->pal = t->clut = NULL; return r; }
	t->w = w; t->h = hh; t->fmt = fmt; t->extra = extra ? extra : 1000; t->bytes = bytes;
	return 0;
}
static int read_tex(const char *path, Tex *t) { return read_tex_fd(path, t, &pak_fd_main); }

/* evicts the least recently used texture not drawn since frame `older_than` (0 = any not drawn this frame) */
static int evict_one(unsigned older_than) {
	int best = -1;
	for (int i = 0; i < ntex; i++)
		if (texs[i].used != frame_no && (!older_than || texs[i].used < older_than) && (best < 0 || texs[i].used < texs[best].used)) best = i;
	if (best < 0) return 0;
	free_tex(&texs[best]); tex_bytes -= texs[best].bytes; tex_evictions++;
	texs[best] = texs[--ntex];
	return 1;
}

static Tex *find_tex(int file) { for (int i = 0; i < ntex; i++) if (texs[i].file == file) return &texs[i]; return NULL; }
static unsigned tex_need(int file) {
	FileRec *fr = &files[file];
	if (fr->fmt == 2) return (unsigned)((fr->w + 15) & ~15) * fr->h + 2048;
	return (unsigned)((fr->w + 7) & ~7) * fr->h * 2;
}

/* loads a texture; preload = only if it fits the budget without evicting anything drawn in the last ~5 s */
static Tex *load_tex(int file, int preload) {
	FileRec *fr = &files[file];
	unsigned need = tex_need(file);
	unsigned old = frame_no > 300 ? frame_no - 300 : 1;
	while (tex_bytes + need > tex_budget || ntex >= MAXTEX)
		if (!evict_one(preload ? old : 0)) break;
	if (tex_bytes + need > tex_budget || ntex >= MAXTEX) {
		if (preload) return NULL;
		tex_over_budget++;                      /* one frame needs more than the budget: allowed, logged */
	}
	char path[320]; data_path(str[fr->path], path, sizeof path);
	Tex t; memset(&t, 0, sizeof t);
	unsigned t0 = now_us();
	int r = read_tex(path, &t);
	while (r == -2 && evict_one(0)) r = read_tex(path, &t);
	if (r < 0 || ntex >= MAXTEX) { static unsigned warned; if (warned++ < 4) lr_printf("warn", "texture %s failed (%d)", path, r); return NULL; }
	unsigned dt = now_us() - t0;
	tex_loads++; tex_load_us_total += dt; if (dt > tex_load_us_max) tex_load_us_max = dt;
	if (preload) preloads++;
	if (tex_loads <= 6) lr_printf("texload", "%s %dx%d tiles=%d fmt=%d %u us%s", str[fr->path], t.w, t.h, t.ntiles, t.fmt, dt, preload ? " (preload)" : "");
	t.file = file; t.used = preload ? frame_no - 1 : frame_no;
	texs[ntex] = t; tex_bytes += t.bytes; mem_sample();
	return &texs[ntex++];
}

/* ---- background loader: preloads the textures coming SHOW statements need, in a thread below the main thread
 * (and far below the audio threads) with its own pak fd; the main thread adopts finished textures between frames */
#define LQN 4
static volatile int lq_file[LQN], lq_state[LQN];     /* state: 0 free, 1 requested, 2 loaded, 3 failed */
static Tex lq_tex[LQN]; static SceUID lq_sema = -1; static volatile int lq_quit; static unsigned lq_us_max, lq_loads;
static int loader_main(SceSize a, void *b) {
	(void)a; (void)b;
	while (!lq_quit) {
		sceKernelWaitSema(lq_sema, 1, NULL);
		for (int i = 0; i < LQN && !lq_quit; i++) {
			if (lq_state[i] != 1) continue;
			char path[320]; data_path(str[files[lq_file[i]].path], path, sizeof path);
			Tex t; memset(&t, 0, sizeof t);
			unsigned t0 = sceKernelGetSystemTimeLow();
			int r = read_tex_fd(path, &t, &pak_fd_loader);
			unsigned dt = sceKernelGetSystemTimeLow() - t0; if (dt > lq_us_max) lq_us_max = dt;
			lq_tex[i] = t; __asm__ volatile("" ::: "memory"); lq_state[i] = r == 0 ? 2 : 3;
		}
	}
	return 0;
}
static void loader_start(void) {
	for (int i = 0; i < LQN; i++) lq_state[i] = 0;
	lq_sema = sceKernelCreateSema("vn loader", 0, 0, 64, NULL);
	SceUID th = sceKernelCreateThread("vn loader", loader_main, 0x30, 0x8000, PSP_THREAD_ATTR_USER, NULL);
	if (lq_sema < 0 || th < 0 || sceKernelStartThread(th, 0, NULL) < 0) { lr_line("warn", "loader thread not started"); lq_sema = -1; }
}
static int loader_busy(int file) { for (int i = 0; i < LQN; i++) if (lq_state[i] && lq_file[i] == file) return i; return -1; }
static void loader_collect(void) {       /* adopt finished preloads when they fit the budget without evicting recent ones */
	for (int i = 0; i < LQN; i++) {
		if (lq_state[i] == 3) { lq_state[i] = 0; continue; }
		if (lq_state[i] != 2) continue;
		__asm__ volatile("" ::: "memory");
		Tex t = lq_tex[i];
		unsigned old = frame_no > 300 ? frame_no - 300 : 1;
		while (tex_bytes + t.bytes > tex_budget || ntex >= MAXTEX) if (!evict_one(old)) break;
		if (tex_bytes + t.bytes > tex_budget || ntex >= MAXTEX || find_tex(lq_file[i])) free_tex(&t);
		else {
			t.file = lq_file[i]; t.used = frame_no - 1; texs[ntex++] = t; tex_bytes += t.bytes; preloads++; lq_loads++; mem_sample();
			if (lq_loads <= 3) lr_printf("texload", "%s %dx%d tiles=%d (background)", str[files[t.file].path], t.w, t.h, t.ntiles);
		}
		lq_state[i] = 0;
	}
}
static int loader_request(int file) {
	if (lq_sema < 0 || find_tex(file) || loader_busy(file) >= 0 || mem_low()) return 0;
	if (tex_bytes + tex_need(file) > tex_budget) return 0;
	for (int i = 0; i < LQN; i++) if (!lq_state[i]) { lq_file[i] = file; lq_state[i] = 1; sceKernelSignalSema(lq_sema, 1); return 1; }
	return 0;
}

static Tex *get_tex(int file) {
	Tex *t = find_tex(file);
	if (t) { t->used = frame_no; return t; }
	int q = loader_busy(file);
	if (q >= 0) {                        /* being preloaded: wait for it rather than reading it twice */
		for (int k = 0; k < 400 && lq_state[q] == 1; k++) sceKernelDelayThread(1000);
		loader_collect();
		if ((t = find_tex(file))) { t->used = frame_no; return t; }
	}
	return load_tex(file, 0);
}

/* ------------------------------------------------------------------------------------------------ drawing */
typedef struct { float u, v; unsigned c; float x, y, z; } TV;
typedef struct { unsigned c; float x, y, z; } CV;
#define TVT (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)
#define CVT (GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)
static int p2(int v) { int r = 1; while (r < v) r <<= 1; return r; }
/* The frame's display list is a fixed 512 KB: a frame with very many draws (texts with outlines, big screens) ran
 * past its end into the statics behind it (KC on hardware: a crash back to the XMB). Before each list allocation,
 * when the rest would not fit, the list so far is run and a new one starts in the same buffer (the GE keeps its
 * state; the draw buffer is set again: sceGuStart re-sends only the one from sceGuDrawBuffer). */
static void *gu_fb; static unsigned gu_flushes;
static void gu_set_fb(void *fb) { gu_fb = fb; sceGuDrawBufferList(GU_PSM_8888, fb, BUF_W); }
static void gu_room(int size) {
	if (sceGuCheckList() + size + 16384 <= (int)sizeof gu_list) return;
	sceGuFinish(); sceGuSync(0, 0);
	sceGuStart(GU_DIRECT, gu_list); sceGuDrawBufferList(GU_PSM_8888, gu_fb, BUF_W);
	if (!gu_flushes++) lr_printf("warn", "display list full: flushed mid-frame");
}
static void *gu_mem(int size) { gu_room(size); return sceGuGetMemory(size); }
/* every draw goes through here: a screen node's transform (rotate about a centre, alpha) applies to everything
 * drawn under it (sprites become two triangles when rotated) */
static float g_rot, g_rcx, g_rcy, g_alpha = 1;
static unsigned g_mulc(unsigned c) { return g_alpha >= 1 ? c : (c & 0xFFFFFF) | ((unsigned)((c >> 24) * g_alpha + .5f) << 24); }
static void gu_draw(int prim, int vtype, int n, const void *idx, void *vv) {
	fc.draws++;
	if (g_rot == 0 && g_alpha >= 1) { sceGuDrawArray(prim, vtype, n, idx, vv); return; }
	int tex = (vtype & 3) != 0, sz = tex ? (int)sizeof(TV) : (int)sizeof(CV);
	float cs = cosf(g_rot), sn = sinf(g_rot);
	#define G_XY(p) (tex ? &((TV *)(p))->x : &((CV *)(p))->x)
	#define G_C(p) (tex ? &((TV *)(p))->c : &((CV *)(p))->c)
	if (g_rot == 0 || prim != GU_SPRITES) {
		for (int i = 0; i < n; i++) {
			char *p = (char *)vv + i * sz; *G_C(p) = g_mulc(*G_C(p));
			if (g_rot != 0) { float *xy = G_XY(p), dx = xy[0] - g_rcx, dy = xy[1] - g_rcy; xy[0] = g_rcx + dx * cs - dy * sn; xy[1] = g_rcy + dx * sn + dy * cs; }
		}
		sceGuDrawArray(prim, vtype, n, idx, vv); return;
	}
	char *out = gu_mem(n / 2 * 6 * sz);
	static const int order[6] = { 0, 1, 2, 1, 3, 2 };
	for (int i = 0; i + 1 < n; i += 2) {
		char *a = (char *)vv + i * sz, *b = a + sz;
		for (int k = 0; k < 6; k++) {
			int c = order[k]; char *o = out + ((i / 2) * 6 + k) * sz;
			memcpy(o, b, sz);                                          /* colour (flat) from the second vertex */
			float x = (c & 1) ? G_XY(b)[0] : G_XY(a)[0], y = (c & 2) ? G_XY(b)[1] : G_XY(a)[1];
			if (tex) { ((TV *)o)->u = (c & 1) ? ((TV *)b)->u : ((TV *)a)->u; ((TV *)o)->v = (c & 2) ? ((TV *)b)->v : ((TV *)a)->v; }
			float dx = x - g_rcx, dy = y - g_rcy; G_XY(o)[0] = g_rcx + dx * cs - dy * sn; G_XY(o)[1] = g_rcy + dx * sn + dy * cs;
			*G_C(o) = g_mulc(*G_C(o));
		}
	}
	sceGuDrawArray(GU_TRIANGLES, vtype, n / 2 * 6, idx, out);
	#undef G_XY
	#undef G_C
}

static void fill_rect(float x, float y, float w, float h, unsigned abgr) {
	if (debug_flags & 64) return;
	sceGuDisable(GU_TEXTURE_2D);
	CV *v = gu_mem(2 * sizeof(CV));
	v[0].c = v[1].c = abgr; v[0].x = x; v[0].y = y; v[1].x = x + w; v[1].y = y + h; v[0].z = v[1].z = 0;
	gu_draw(GU_SPRITES, CVT, 2, 0, v);
	sceGuEnable(GU_TEXTURE_2D);
}

/* ---- recoloured pictures (RCL1): a gradient-map colorize (the better_colorize plugin's shader) evaluated per
 * palette entry of an indexed texture; the GE looks the colours up (CLUT) at draw time */
static float var_num(int v);
static float rc_col(unsigned c, int k) { return ((c >> (8 * k)) & 255) / 255.f; }
static void rc_build(const RcSpec *r, float value, const unsigned *pal, unsigned *out) {
	int M = r->maxc, n = r->n; if (M > 8) M = 8;
	float sec = 100.f / (n - 1.f);
	int i0 = (int)floorf(value / sec); if (i0 > n - 2) i0 = n - 2; if (i0 < 0) i0 = 0;     /* Python: int(min(n-2, value // sec)) */
	float pct = (value - sec * i0) / sec;
	float C[4][8][4], T[4][8];             /* channel (r g b gray), colour slot, rgba */
	for (int ch = 0; ch < 4; ch++) for (int k = 0; k < M; k++) {
		unsigned a = r->col[((i0) * 4 + ch) * r->maxc + k], b = r->col[((i0 + 1) * 4 + ch) * r->maxc + k];
		for (int q = 0; q < 4; q++) C[ch][k][q] = rc_col(a, q) + (rc_col(b, q) - rc_col(a, q)) * pct;
		float ta = r->th[(i0 * 4 + ch) * r->maxc + k], tb = r->th[((i0 + 1) * 4 + ch) * r->maxc + k];
		T[ch][k] = (tb - ta) * pct + ta;
	}
	int blend = r->blend[i0];
	out[0] = 0;
	for (int e = 1; e < 256; e++) {
		unsigned p = pal[e];
		float oa = rc_col(p, 3), orr = rc_col(p, 0), og = rc_col(p, 1), ob = rc_col(p, 2);
		if (oa <= 0) { out[e] = 0; continue; }
		float v = orr > og ? orr : og; if (ob > v) v = ob;
		float F[4][4], mix = 1;
		for (int ch = 0; ch < 4; ch++) {
			const float *t = T[ch]; float (*c)[4] = C[ch]; int L, R; float lo = 0, hi = 0;
			/* slots: 0 highlight/lightest, 1 colour/midpoint, 2..M-2 colours/midpoints, M-1 shadow/darkest */
			if (v <= t[M - 1]) { L = R = M - 1; }
			else if (v >= t[0]) { L = R = 0; }
			else {
				int k; for (k = M - 2; k >= 1 && !(v <= t[k]); k--) ;
				if (k < 1) { L = 1; R = 0; lo = t[1]; hi = t[0]; } else { L = k + 1; R = k; lo = t[k + 1]; hi = t[k]; }
				mix = hi > lo ? (v - lo) / (hi - lo) : 1; if (mix < 0) mix = 0; if (mix > 1) mix = 1;
			}
			if (!blend) mix = 1;
			for (int q = 0; q < 3; q++) F[ch][q] = c[L][q] * c[L][3] + (c[R][q] * c[R][3] - c[L][q] * c[L][3]) * mix;
			F[ch][3] = c[L][3] + (c[R][3] - c[L][3]) * mix;
		}
		float fc[4];
		const float th = 0.004f;
		if (fabsf(orr - og) <= th && fabsf(ob - og) <= th && fabsf(orr - ob) <= th) { for (int q = 0; q < 4; q++) fc[q] = F[3][q]; }
		else {
			float mn = orr < og ? orr : og; if (ob < mn) mn = ob;
			float rp = (orr - mn) / (v - mn), gp = (og - mn) / (v - mn), bp = (ob - mn) / (v - mn);
			float rb = bp / (rp + bp); if (!(rb >= 0)) rb = 0; if (rb > 1) rb = 1;
			for (int q = 0; q < 4; q++) fc[q] = F[0][q] + (F[2][q] - F[0][q]) * rb;
			float gm = gp / (rp + bp + gp); if (!(gm >= 0)) gm = 0; if (gm > 1) gm = 1;
			for (int q = 0; q < 4; q++) fc[q] = fc[q] + (F[1][q] - fc[q]) * gm;
			float dm = mn / v; if (!(dm >= 0)) dm = 0; if (dm > 1) dm = 1;
			for (int q = 0; q < 4; q++) fc[q] = fc[q] + (F[3][q] - fc[q]) * dm;
		}
		/* premultiplied (colour * a) -> straight alpha for the GE */
		float A = fc[3] * oa; if (A > 1) A = 1;
		unsigned o = (unsigned)(A * 255 + .5f) << 24;
		for (int q = 0; q < 3; q++) { float x = fc[3] > 0 ? fc[q] / fc[3] : 0; if (x > 1) x = 1; if (x < 0) x = 0; o |= (unsigned)(x * 255 + .5f) << (8 * q); }
		out[e] = o;
	}
}
/* the GE pixel format of a texture; indexed: the CLUT for its recolour variable's value now is loaded */
static int tex_psm(Tex *tx) {
	if (tx->fmt != 2) return tx->fmt ? GU_PSM_4444 : GU_PSM_5650;
	unsigned sp = tx->file >= 0 && tx->file < nfile ? files[tx->file].color : 0;
	if (sp >= 1 && (int)sp <= nrc && tx->pal && tx->clut) {
		float v = var_num(rcs[sp - 1].var);
		if (v != tx->clut_v) { rc_build(&rcs[sp - 1], v, tx->pal, tx->clut); tx->clut_v = v; sceKernelDcacheWritebackRange(tx->clut, 1024); }
	}
	sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
	sceGuClutLoad(256 / 8, tx->clut); fc.texs++;
	return GU_PSM_T8;
}
static void s_draw_file(int f, float x, float y, float w, float h, unsigned color);
/* EACH: one picture per element of a list variable (string element -> file) */
static int each_of(int f) { for (int k = 0; k < neach; k++) if (each_fid[k] == f) return k; return -1; }
static void draw_parts(int f, float x, float y, float w, float h, unsigned color);      /* particles.c */
static int grp_of(int f) { for (int k = 0; k < ngrp; k++) if (grp_fid[k] == f) return k; return -1; }

/* textured quad in 64-texel strips (GE texture cache friendly) and power-of-two row bands (the declared
 * texture never reaches past the pixel buffer: PPSSPP decodes the whole declared size) */
static int blit_flip;   /* mirror the next blits horizontally (negative xzoom) */
static int blit_vflip, blit_vflip_next;   /* mirror vertically (negative yzoom) */
static float blit_rot, blit_cx, blit_cy;  /* rotation (radians) about (blit_cx, blit_cy): drawn as triangles */
static int blit_rgb;    /* ignore the texture's alpha (decoded movie pictures carry alpha 0) */
static int blit_uoff;   /* the picture starts this many texels into the (16-byte aligned) texture row */
static void blit(void *px, int fmt, int tw, int th, int stride, float x, float y, float w, float h, unsigned color, int linear) {
	if (debug_flags & 4) return;
	unsigned e0 = now_us();
	int bpp = fmt == GU_PSM_8888 ? 4 : fmt == GU_PSM_T8 ? 1 : 2, pw = p2(tw + blit_uoff) > 512 ? 512 : p2(tw + blit_uoff);
	sceGuTexMode(fmt, 0, 0, 0);
	sceGuTexFunc(GU_TFX_MODULATE, blit_rgb ? GU_TCC_RGB : GU_TCC_RGBA);
	sceGuTexFilter(linear ? GU_LINEAR : GU_NEAREST, linear ? GU_LINEAR : GU_NEAREST);
	sceGuTexWrap(GU_CLAMP, GU_CLAMP);
	float sx = w / tw, sy = h / th, cs = cosf(blit_rot), sn = sinf(blit_rot);
	for (int row = 0; row < th;) {
		int bh = 1; while (bh * 2 <= th - row && bh * 2 <= 512) bh *= 2;
		sceGuTexImage(0, pw, bh, stride, (char *)px + row * stride * bpp); fc.texs++;
		sceGuTexFlush();
		float y0 = y + row * sy, y1 = y + (row + bh) * sy, v0 = 0, v1 = bh;
		if (blit_vflip) { y0 = y + h - (row + bh) * sy; y1 = y + h - row * sy; v0 = bh; v1 = 0; }
		for (int u0 = 0; u0 < tw; u0 += 64) {
			int u1 = u0 + 64 > tw ? tw : u0 + 64;
			float x0 = x + u0 * sx, x1 = x + u1 * sx, U0 = u0 + blit_uoff, U1 = u1 + blit_uoff;
			if (blit_flip) { x0 = x + w - u1 * sx; x1 = x + w - u0 * sx; U0 = u1; U1 = u0; }
			if (blit_rot != 0) {
				TV *v = gu_mem(6 * sizeof(TV));
				float cx[4] = { x0, x1, x0, x1 }, cy[4] = { y0, y0, y1, y1 }, cu[4] = { U0, U1, U0, U1 }, cv[4] = { v0, v0, v1, v1 };
				static const int order[6] = { 0, 1, 2, 1, 3, 2 };
				for (int k = 0; k < 6; k++) {
					int c = order[k]; float dx = cx[c] - blit_cx, dy = cy[c] - blit_cy;
					v[k].u = cu[c]; v[k].v = cv[c]; v[k].c = color; v[k].z = 0;
					v[k].x = blit_cx + dx * cs - dy * sn; v[k].y = blit_cy + dx * sn + dy * cs;
				}
				gu_draw(GU_TRIANGLES, TVT, 6, 0, v);
				continue;
			}
			TV *v = gu_mem(2 * sizeof(TV));
			v[0].u = U0; v[0].v = v0; v[1].u = U1; v[1].v = v1;
			v[0].x = x0; v[1].x = x1; v[0].y = y0; v[1].y = y1;
			v[0].c = v[1].c = color; v[0].z = v[1].z = 0;
			gu_draw(GU_SPRITES, TVT, 2, 0, v);
		}
		row += bh;
	}
	fc.emit += now_us() - e0;
}

/* ---- font */
typedef struct { unsigned cp; unsigned short x, y; unsigned char w, h; signed char xo, yo; unsigned char adv; signed char af; } Glyph;   /* af: ADVF, exact advance - adv in 1/128 px */
typedef struct { int size, lineh, asc, n; Glyph *g; } Font;
#define MAXFONT 96             /* atlas entries (the converter merges sizes down to 12 for the PSP, 96 at original scale) */
static Font fonts[MAXFONT];
static unsigned char *atlas; static int atlas_w, atlas_h;
typedef struct { unsigned cp; int file; } Emoji;
static Emoji *emoji; static int nemoji, emoji_px = 1, emoji_asc;
static struct { unsigned cp; char *name; } *inl_img; static int ninl_img;
static void draw_tex2(Tex *tx, float x, float y, float scx, float scy, unsigned color);    /* font.bin EMJ1: code point -> picture file (rendered at emoji_px) */
static unsigned int __attribute__((aligned(16))) clut[256];

static void load_font(void) {
	char path[320]; int len;
	data_path("font.bin", path, sizeof path);
	unsigned char *b = slurp(path, &len), *p = b;
	if (!b || memcmp(b, "RFN1", 4)) fatal("font.bin missing or bad");
	p += 4; atlas_w = RD(unsigned short); atlas_h = RD(unsigned short); int nf = RD(unsigned short);
	for (int i = 0; i < nf && i < MAXFONT; i++) {
		Font *f = &fonts[i]; f->size = RD(unsigned short); f->lineh = RD(unsigned short); f->asc = RD(unsigned short); f->n = RD(unsigned short);
		f->g = malloc(f->n * sizeof(Glyph));
		for (int j = 0; j < f->n; j++) {
			Glyph *g = &f->g[j]; g->cp = RD(unsigned); g->x = RD(unsigned short); g->y = RD(unsigned short);
			g->w = RD(unsigned char); g->h = RD(unsigned char); g->xo = RD(signed char); g->yo = RD(signed char); g->adv = RD(unsigned char); g->af = 0;
		}
	}
	unsigned zl = RD(unsigned);
	uLongf ol = atlas_w * atlas_h;
	atlas = memalign(16, ol);
	if (uncompress(atlas, &ol, p, zl) != Z_OK) fatal("font atlas corrupt");
	sceKernelDcacheWritebackRange(atlas, ol);
	/* glyph edge alpha through a contrast curve (alpha^TEXT_GAMMA): thin 13 px strokes come out darker and
	 * crisper instead of mostly grey; the layout and sizes are unchanged */
#ifndef TEXT_GAMMA
#define TEXT_GAMMA 0.7f
#endif
	for (int i = 0; i < 256; i++) {
		int a = i ? (int)(255.f * powf(i / 255.f, TEXT_GAMMA) + 0.5f) : 0;
		clut[i] = (unsigned)(a > 255 ? 255 : a) << 24 | 0xFFFFFF;
	}
	sceKernelDcacheWritebackRange(clut, sizeof clut);
	p += zl;
	if (p + 12 <= b + len && !memcmp(p, "EMJ1", 4)) {     /* colour emoji: pictures drawn in place of blank glyphs */
		p += 4; emoji_px = RD(unsigned short); emoji_asc = RD(unsigned short); int ne = RD(unsigned);
		if (ne > 0 && ne <= (int)((b + len - p) / 8)) {     /* (a table too long to be real: the rest of font.bin is unreadable anyway) */
			emoji = malloc(ne * sizeof *emoji);
			for (int i = 0; i < ne; i++) { emoji[i].cp = RD(unsigned); emoji[i].file = RD(int); }
			nemoji = ne;
		}
		if (p + 8 <= b + len && !memcmp(p, "IMG1", 4)) {     /* {image=NAME} text tags: NAME -> the code point of its picture */
			p += 4; int ni = RD(unsigned);
			if (ni > 0 && ni < 4096) {
				inl_img = malloc(ni * sizeof *inl_img);
				for (int i = 0; i < ni && p + 5 <= b + len; i++) {
					inl_img[i].cp = RD(unsigned); int l = *p++;
					if (p + l > b + len) break;
					inl_img[i].name = malloc(l + 1); memcpy(inl_img[i].name, p, l); inl_img[i].name[l] = 0; p += l; ninl_img = i + 1;
				}
			}
		}
	}
	if (p + 8 <= b + len && !memcmp(p, "ADVF", 4)) {     /* advance fractions, one per glyph in font order (older data: none) */
		p += 4; int na = RD(unsigned);
		for (int i = 0; i < nf && i < MAXFONT && na > 0; i++)
			for (int j = 0; j < fonts[i].n && na > 0 && p < b + len; j++, na--) fonts[i].g[j].af = (signed char)*p++;
	}
	free(b);
}
/* UTF-8 of the inline picture for an {image=NAME} tag at s ("{image=" ... "}"), into out; 0 = not one */
static int inline_img_utf8(const char *s, const char *close, char *out) {
	if (strncmp(s, "{image=", 7)) return 0;
	const char *n = s + 7; while (*n == ' ') n++;
	const char *e = close; while (e > n && e[-1] == ' ') e--;
	for (int i = 0; i < ninl_img; i++)
		if ((int)strlen(inl_img[i].name) == e - n && !memcmp(inl_img[i].name, n, e - n)) {
			unsigned c = inl_img[i].cp;
			out[0] = 0xF0 | c >> 18; out[1] = 0x80 | (c >> 12 & 63); out[2] = 0x80 | (c >> 6 & 63); out[3] = 0x80 | (c & 63);
			return 4;
		}
	return 0;
}
static int emoji_file(unsigned cp) {
	int lo = 0, hi = nemoji - 1;
	while (lo <= hi) { int m = (lo + hi) / 2; if (emoji[m].cp == cp) return emoji[m].file; if (emoji[m].cp < cp) lo = m + 1; else hi = m - 1; }
	return -1;
}

static const Glyph *glyph(const Font *f, unsigned cp) {
	int lo = 0, hi = f->n - 1;
	while (lo <= hi) { int m = (lo + hi) / 2; if (f->g[m].cp == cp) return &f->g[m]; if (f->g[m].cp < cp) lo = m + 1; else hi = m - 1; }
	return cp != '?' ? glyph(f, '?') : NULL;
}
static unsigned utf8(const char **s) {
	const unsigned char *p = (const unsigned char *)*s; unsigned c = *p++;
	if (c >= 0xF0) { c = (c & 7) << 18 | (p[0] & 63) << 12 | (p[1] & 63) << 6 | (p[2] & 63); p += 3; }
	else if (c >= 0xE0) { c = (c & 15) << 12 | (p[0] & 63) << 6 | (p[1] & 63); p += 2; }
	else if (c >= 0xC0) { c = (c & 31) << 6 | (p[0] & 63); p += 1; }
	*s = (const char *)p; return c;
}
/* ---- styled text. Strings carry zero-width markup from the converter: ESC + letter [+ argument + ';']
 * i/I italic, b/B bold, u/U underline, s/S strike, c<rrggbbaa>;/C colour, o<rrggbbaa>;/O outline colour,
 * z<pct>;/Z size, a<pct>;/A alpha (stacks), w<ms>; wait, f fast, n no-wait, p<cps>;/P speed, q<pct>; speed x.
 * Italic is a synthesized shear, bold a second pass 1 px to the right (as Ren'Py fakes missing font styles). */
#define MK 27
typedef struct { unsigned col[8], ocol[8]; short size[8], alpha[8]; unsigned char nc, no, nz, na, it, bo, un, st; } TStyle;
static int text_outline;            /* outline width in px for the text being drawn (0 = drop shadow); set_outline() */
static unsigned text_outline_col = 0xFF000000;
static void ts_init(TStyle *t) { memset(t, 0, sizeof *t); }
static unsigned mk_hex(const char *p) { unsigned v = 0; for (int i = 0; i < 8 && p[i] && p[i] != ';'; i++) v = v << 4 | (unsigned)(p[i] <= '9' ? p[i] - '0' : (p[i] | 32) - 'a' + 10); return v; }
static unsigned rgba_to_abgr(unsigned v) { return (v >> 24) | (v >> 8 & 0xFF00) | (v << 8 & 0xFF0000) | (v << 24); }
/* p at MK: applies one command to t (may be NULL), returns the pointer after it */
static const char *mk_step(const char *p, TStyle *t) {
	char c = p[1]; const char *arg = p + 2, *q = p + 2;
	if (!c) return p + 1;
	if (strchr("cozawpq", c)) { while (*q && *q != ';') q++; if (*q) q++; } 
	if (!t) return q;
	switch (c) {
	case 'i': t->it = 1; break; case 'I': t->it = 0; break; case 'b': t->bo = 1; break; case 'B': t->bo = 0; break;
	case 'u': t->un = 1; break; case 'U': t->un = 0; break; case 's': t->st = 1; break; case 'S': t->st = 0; break;
	case 'c': if (t->nc < 8) t->col[t->nc++] = rgba_to_abgr(mk_hex(arg)); break;
	case 'C': if (t->nc) t->nc--; break;
	case 'o': if (t->no < 8) t->ocol[t->no++] = rgba_to_abgr(mk_hex(arg)); break;
	case 'O': if (t->no) t->no--; break;
	case 'z': if (t->nz < 8) t->size[t->nz++] = (short)atoi(arg); break;
	case 'Z': if (t->nz) t->nz--; break;
	case 'a': if (t->na < 8) t->alpha[t->na++] = (short)atoi(arg); break;
	case 'A': if (t->na) t->na--; break;
	}
	return q;
}
static int ts_size(const TStyle *t) { return t->nz ? t->size[t->nz - 1] : 100; }
static float glyph_adv(const Font *f, const Glyph *g, const TStyle *t) {
	if (!g) return 0;
	float a = g->adv + g->af * (1.f / 128);          /* the exact advance: pen positions do not drift (rounded ones did) */
	int sz = t ? ts_size(t) : 100;
	if (sz != 100) a = a * sz / 100;
	return a + (t && t->bo ? 1 : 0);
}
/* style in effect at s, scanning from origin */
static void ts_at(TStyle *t, const char *origin, const char *s) {
	ts_init(t);
	for (const char *q = origin; q && q < s && *q;) { if (*q == MK) q = mk_step(q, t); else q++; }
}
static int text_w(const Font *f, const char *s, const char *end) {
	TStyle t; ts_init(&t); float w = 0;
	while (*s && (!end || s < end)) {
		if (*s == MK) { s = mk_step(s, &t); continue; }
		w += glyph_adv(f, glyph(f, utf8(&s)), &t);
	}
	return (int)ceilf(w - 0.02f);       /* (whole pixels, never narrower than the drawn text) */
}
static int font_page(const Font *f) { return f->n && atlas_h > 512 ? f->g[0].y / 512 : 0; }   /* 512 px atlas pages (PSP texture limit) */
static void text_begin(const Font *f) {
	int pg = font_page(f), h = atlas_h > 512 ? (atlas_h - pg * 512 < 512 ? atlas_h - pg * 512 : 512) : atlas_h;
#ifdef VN_HOST
	pg = 0; h = atlas_h;
#endif
	sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
	sceGuClutLoad(256 / 8, clut);
	sceGuTexMode(GU_PSM_T8, 0, 0, 0);
	sceGuTexImage(0, atlas_w, h, atlas_w, atlas + (size_t)pg * 512 * atlas_w); fc.texs++;
	sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
	sceGuTexFilter(GU_NEAREST, GU_NEAREST);
	sceGuTexFlush();
}
/* text drawn this frame that a choice panel must not cover (say / caption text = 2, free screen text = 1) */
#define TXR_MAX 64
typedef struct { short x0, y0, x1, y1; char p; } TxRect;
static TxRect txr[TXR_MAX]; static int ntxr, txr_prio;
static unsigned col_alpha(unsigned c, int pct) { return pct >= 100 ? c : (c & 0xFFFFFF) | ((((c >> 24) * (unsigned)pct) / 100) << 24); }
/* draws [s, end) of a string whose markup starts at origin (style carried across wrapped lines) */
static void draw_line(int fi, float x, float y, const char *origin, const char *s, const char *end, unsigned color, int shadow) {
	if (debug_flags & 2) return;
	const Font *f = &fonts[fi];
	x = floorf(x + 0.5f); y = floorf(y + 0.5f);     /* whole pixels: the atlas is sampled 1:1 (nearest), so a fractional
	                                                  * origin dropped or doubled glyph columns at random */
	int n = 0; const char *q = s;
	while (*q && (!end || q < end)) { if (*q == MK) { q = mk_step(q, NULL); continue; } utf8(&q); n++; }
	if (!n) return;
	unsigned e0 = now_us();
	text_begin(f);
	float pgv = 0;
#ifndef VN_HOST
	pgv = font_page(f) * 512.f;
#endif
	TStyle t0; ts_at(&t0, origin, s);
	int outline = shadow ? text_outline : 0;
	if (outline && sceGuCheckList() + n * 9 * 4 * (int)sizeof(TV) > (int)sizeof gu_list - 16384) outline = 0;   /* list nearly full: shadow only */
	static const signed char off8[8][2] = { {-1,-1},{0,-1},{1,-1},{-1,0},{1,0},{-1,1},{0,1},{1,1} };
	static const signed char off4[4][2] = { {-1,0},{1,0},{0,-1},{0,1} };
	int npass = outline == 1 ? 5 : outline ? 9 : shadow ? 2 : 1;
	float rx[64], rw[64], ry[64]; unsigned rc[64]; int nr = 0; float endx = x;
	float ex_[32], ek_[32]; int ef_[32], ea_[32], ne_ = 0;
	for (int pass = 0; pass < npass; pass++) {
		int main_pass = pass == npass - 1;
		float ox = 0, oy = 0;
		if (!main_pass) { if (outline == 1) { ox = off4[pass][0]; oy = off4[pass][1]; } else if (outline) { ox = off8[pass][0] * outline; oy = off8[pass][1] * outline; } else ox = oy = 1; }
		TStyle t = t0; float cx = x; int k = 0, kt = 0;
		/* count italic glyphs for the triangle batch */
		gu_room(n * 2 * 2 * sizeof(TV) + n * 2 * 6 * sizeof(TV));     /* both batches below in one list */
		TV *v = sceGuGetMemory(n * 2 * 2 * sizeof(TV)), *tv = NULL; int nit = 0;
		{ TStyle tt = t0; for (q = s; *q && (!end || q < end);) { if (*q == MK) { q = mk_step(q, &tt); continue; } utf8(&q); if (tt.it) nit++; } }
		if (nit) tv = sceGuGetMemory(nit * 2 * 6 * sizeof(TV));
		for (q = s; *q && (!end || q < end);) {
			if (*q == MK) { q = mk_step(q, &t); continue; }
			unsigned cp_ = utf8(&q);
			const Glyph *g = glyph(f, cp_);
			if (!g) continue;
			int sz = ts_size(&t); float k_ = sz / 100.f;
			if (cp_ >= 0x2100 && nemoji && g->cp == cp_ && g->w <= 2) {      /* a colour emoji: its picture after the text */
				int ef = emoji_file(cp_);
				if (ef >= 0 && main_pass && ne_ < 32) { ex_[ne_] = cx; ek_[ne_] = f->size * k_ / emoji_px; ef_[ne_] = ef; ea_[ne_] = t.na ? t.alpha[t.na - 1] : 100; ne_++; }
			}
			unsigned col = t.nc ? (t.col[t.nc - 1] | 0) : color;
			if (t.nc && !(col >> 24)) col |= 0xFF000000;
			col = col_alpha(col, t.na ? t.alpha[t.na - 1] : 100);
			if (!main_pass) { unsigned oc = outline ? (t.no ? t.ocol[t.no - 1] : text_outline_col) : 0xFF000000; col = (oc & 0xFFFFFF) | ((((oc >> 24) * (col >> 24)) / 255) << 24); }
			if (g->w > 2) {
				/* 1:1 glyphs at the nearest whole pixel of the exact pen position (nearest sampling) */
				float gx = (sz == 100 ? floorf(cx + 0.5f) : cx) + g->xo * k_ + ox, gy = y + f->asc + (g->yo - f->asc) * k_ + oy, gw = g->w * k_, gh = g->h * k_;
				for (int b = 0; b <= (t.bo ? 1 : 0); b++) {
					if (t.it) {          /* shear: the top leans right by 0.2 of the glyph's height above the baseline */
						float base = y + f->asc, sh = 0.2f, xt = gx + b + (base - gy) * sh, xb = gx + b + (base - gy - gh) * sh;
						TV *w = &tv[kt]; float U0 = g->x, U1 = g->x + g->w, V0 = g->y, V1 = g->y + g->h;
						TV qd[4] = { { U0, V0 - pgv, col, xt, gy, 0 }, { U1, V0 - pgv, col, xt + gw, gy, 0 }, { U0, V1 - pgv, col, xb, gy + gh, 0 }, { U1, V1 - pgv, col, xb + gw, gy + gh, 0 } };
						w[0] = qd[0]; w[1] = qd[1]; w[2] = qd[2]; w[3] = qd[1]; w[4] = qd[3]; w[5] = qd[2]; kt += 6;
					} else {
						v[k].u = g->x; v[k].v = g->y - pgv; v[k].x = gx + b; v[k].y = gy;
						v[k + 1].u = g->x + g->w; v[k + 1].v = g->y + g->h - pgv; v[k + 1].x = gx + b + gw; v[k + 1].y = gy + gh;
						v[k].c = v[k + 1].c = col; v[k].z = v[k + 1].z = 0; k += 2;
					}
				}
			}
			float adv = glyph_adv(f, g, &t);
			if (main_pass && (t.un || t.st) && nr < 64) {
				rx[nr] = cx; rw[nr] = adv; ry[nr] = t.un ? y + f->asc + 2 : y + f->asc * 0.6f; rc[nr] = col; nr++;
				if (t.un && t.st && nr < 64) { rx[nr] = cx; rw[nr] = adv; ry[nr] = y + f->asc * 0.6f; rc[nr] = col; nr++; }
			}
			cx += adv;
		}
		if (k) gu_draw(GU_SPRITES, TVT, k, 0, v);
		if (kt) { sceGuTexFilter(GU_LINEAR, GU_LINEAR); gu_draw(GU_TRIANGLES, TVT, kt, 0, tv); sceGuTexFilter(GU_NEAREST, GU_NEAREST); }
		endx = cx;
	}
	for (int i = 0; i < ne_; i++) {
		if (ef_[i] >= nfile || files[ef_[i]].kind != 0) continue;
		Tex *tx = find_tex(ef_[i]); if (!tx) tx = load_tex(ef_[i], 0);
		if (!tx) continue;
		FileRec *fr = &files[ef_[i]];
		draw_tex2(tx, ex_[i] + fr->ox * ek_[i], y + f->asc - emoji_asc * ek_[i] + fr->oy * ek_[i], ek_[i], ek_[i], col_alpha(0x00FFFFFF | (color & 0xFF000000), ea_[i]));
	}
	for (int i = 0; i < nr; i++) fill_rect(rx[i], ry[i], rw[i], 1, rc[i]);
	if (txr_prio && ntxr < TXR_MAX && endx > x + 1) { TxRect *r = &txr[ntxr++]; r->x0 = x; r->x1 = endx + 1; r->y0 = y; r->y1 = y + f->lineh; r->p = txr_prio; }
	fc.emit += now_us() - e0;
}
static void draw_text(int fi, float x, float y, const char *s, const char *end, unsigned color, int shadow) {
	draw_line(fi, x, y, s, s, end, color, shadow);
}

/* word wrap: fills line starts/ends, returns line count (markup is zero-width) */
#define MAXLINES 48
static int wrap_slack;          /* added to the trailing-space test (screens re-wrapping a measured box: plain greedy) */
static int wrap(int fi, const char *s, int maxw, const char **ls, const char **le) {
	const Font *f = &fonts[fi]; int n = 0; TStyle t; ts_init(&t);
	fc.wraps++;
	while (*s && n < MAXLINES) {
		const char *p = s, *brk = NULL; float w = 0; TStyle at_brk = t, tl = t;
		while (*p && *p != '\n') {
			if (*p == MK) { p = mk_step(p, &tl); continue; }
			const char *c0 = p; unsigned cp = utf8(&p); const Glyph *g = glyph(f, cp);
			float ga = glyph_adv(f, g, &tl);
			if (cp == ' ') {           /* Ren'Py counts a word's trailing space: the word fits only when it does too */
				if (w + ga > maxw + wrap_slack && brk) { p = brk; tl = at_brk; break; }     /* (the word before goes down) */
				brk = c0; at_brk = tl;
			}
			w += ga;
			if (w > maxw) {              /* a first word wider than the line stays whole (Ren'Py: it overflows); CJK breaks anywhere */
				if (brk) { p = brk; tl = at_brk; break; }
				if (cp >= 0x2E80 && c0 > s) { p = c0; break; }
#if SCR_W < 1280
				if (c0 - s >= 12) { p = c0; break; }   /* PSP: our text is relatively bigger - a long word (a link) breaks rather than run out of its box; short ones stay whole */
#endif
			}
		}
		ls[n] = s; le[n] = p; n++; t = tl;
		s = p; while (*s == ' ') s++;
		if (*s == '\n') s++;
	}
	return n;
}
/* wrap + each line's width, cached by the text's content (screens lay the same texts out twice a frame, every
 * frame: wrapping and measuring glyph by glyph was a third of a chat frame). Same results as wrap() + text_w(). */
#define TL_N 1024
#define TL_LINES 12
typedef struct { unsigned long long h; int len, fi, maxw, slack, nl; unsigned short off[2 * TL_LINES]; short lw[TL_LINES]; } TLay;
static TLay *tl_cache;
static int text_lay(int fi, const char *t, int maxw, const char **a, const char **b, int *lw) {
	unsigned long long h = 1469598103934665603ULL; int len = 0;
	for (const unsigned char *q = (const unsigned char *)t; *q; q++, len++) h = (h ^ *q) * 1099511628211ULL;
	if (!tl_cache) tl_cache = calloc(TL_N, sizeof *tl_cache);
	unsigned slot = (unsigned)(h ^ (h >> 29) ^ (unsigned)fi * 0x9E3779B1u ^ (unsigned)maxw * 0x85EBCA77u ^ (unsigned)wrap_slack) & (TL_N - 1);
	TLay *c = tl_cache ? &tl_cache[slot] : NULL;
	if (c && c->nl > 0 && c->h == h && c->len == len && c->fi == fi && c->maxw == maxw && c->slack == wrap_slack) {
		for (int i = 0; i < c->nl; i++) { a[i] = t + c->off[2 * i]; b[i] = t + c->off[2 * i + 1]; lw[i] = c->lw[i]; }
		return c->nl;
	}
	int nl = wrap(fi, t, maxw, a, b);
	for (int i = 0; i < nl; i++) lw[i] = text_w(&fonts[fi], a[i], b[i]);
	if (c && nl > 0 && nl <= TL_LINES && len < 65536) {
		c->h = h; c->len = len; c->fi = fi; c->maxw = maxw; c->slack = wrap_slack; c->nl = nl;
		for (int i = 0; i < nl; i++) { c->off[2 * i] = (unsigned short)(a[i] - t); c->off[2 * i + 1] = (unsigned short)(b[i] - t); c->lw[i] = (short)lw[i]; }
	}
	return nl;
}

/* ------------------------------------------------------------------------------------------------ scene state */
#define MAXATTR 16
typedef struct { int tag, place, layer, nattr; int attr[MAXATTR]; unsigned t0; int z, posn; } Shown;   /* layer: draw order, master = 0; t0: shown at (ms); z: zorder in its layer; posn: placed by a Position() (not in saves) */
static int show_z, show_z_set;     /* OP_ZORDER: the next SHOW's zorder */
static Shown *shown, *prev;        /* both show_cap long; as many as the game shows (a flipbook of `show f1`, `show f2` ... adds one picture a frame until the next scene) */
static int nshown, nprev, show_cap;
static int shown_grow(int n) {     /* room for n pictures; 0 = out of memory */
	if (n <= show_cap) return 1;
	int cap = show_cap ? show_cap : 32; while (cap < n) cap *= 2;
	Shown *a = realloc(shown, cap * sizeof *a); if (a) shown = a;
	Shown *b = realloc(prev, cap * sizeof *b); if (b) prev = b;
	if (a && b) { show_cap = cap; return 1; }
	static int warned; if (!warned++) lr_printf("warn", "no memory for %d shown pictures", n);
	return 0;
}

/* Ren'Py SceneLists.add: an image goes before the first image of its layer with a higher zorder (else last);
 * one shown again with its zorder unchanged keeps its place */
static void zorder_place(int i, int z, int isnew) {
	if (i < 0 || i >= nshown || (!isnew && shown[i].z == z)) return;
	Shown t = shown[i]; t.z = z;
	memmove(&shown[i], &shown[i + 1], (nshown - i - 1) * sizeof(Shown));
	int j = 0; while (j < nshown - 1 && !(shown[j].layer == t.layer && shown[j].z > z)) j++;
	memmove(&shown[j + 1], &shown[j], (nshown - 1 - j) * sizeof(Shown)); shown[j] = t;
}
static int find_shown(Shown *s, int n, int tag, int layer) { for (int i = 0; i < n; i++) if (s[i].tag == tag && s[i].layer == layer) return i; return -1; }
static int find_tag(Shown *s, int n, int tag) { for (int i = 0; i < n; i++) if (s[i].tag == tag) return i; return -1; }
static int has_attr(const Shown *s, int a) { for (int i = 0; i < s->nattr; i++) if (s->attr[i] == a) return 1; return 0; }
static void del_attr(Shown *s, int a) { for (int i = 0; i < s->nattr; i++) if (s->attr[i] == a) { s->attr[i] = s->attr[--s->nattr]; i--; } }
static unsigned misses;

static void own_base(const Shown *s), own_keep(Shown *s, const OwnP *old);
/* the place of its own the shown variant has, NULL: none */
static const OwnP *own_of(const Shown *s) {
	const Tag *t = &tags[s->tag]; int j = s->attr[0];
	return !t->layered && s->nattr && j >= 0 && j < t->n && t->e[j].own > 0 ? &ownp[t->e[j].own - 1] : NULL;
}
static void show_image(int tid, int place, int layer, int na, const int *attrs, int keep_if_hidden_only) {
	if (tid < 0 || tid >= ntag) return;
	Tag *t = &tags[tid];
	int i = keep_if_hidden_only ? find_tag(shown, nshown, tid) : find_shown(shown, nshown, tid, layer);
	if (i < 0) {
		if (keep_if_hidden_only) return;     /* say attributes for a hidden image: ignored (no side images) */
		if (!shown_grow(nshown + 1)) return;
		i = nshown++; memset(&shown[i], 0, sizeof(Shown)); shown[i].tag = tid; shown[i].place = -1; shown[i].layer = layer; shown[i].t0 = now_ms();
		if (t->layered) for (int j = 0; j < t->n; j++) if (t->e[j].dflt && shown[i].nattr < MAXATTR && !has_attr(&shown[i], t->e[j].attr)) shown[i].attr[shown[i].nattr++] = t->e[j].attr;
		if (!t->layered) shown[i].attr[0] = -1, shown[i].nattr = 1;
	}
	Shown *s = &shown[i];
	const OwnP *old = s->place == -1 ? own_of(s) : NULL;
	if (place != -1) { s->place = place; if (place < -1) s->t0 = now_ms(); }    /* ATL restarts when shown again */
	if (t->layered) {
		for (int k = 0; k < na; k++) {
			const char *an = str[attrs[k]];
			if (an[0] == '-') { for (int j = 0; j < t->n; j++) if (t->e[j].attr >= 0 && !strcmp(str[t->e[j].attr], an + 1)) del_attr(s, t->e[j].attr); continue; }
			int j; for (j = 0; j < t->n; j++) if (t->e[j].attr == attrs[k]) break;
			if (j == t->n) { misses++; continue; }
			if (t->e[j].group >= 0) for (int m = 0; m < t->n; m++) if (t->e[m].group == t->e[j].group && m != j) del_attr(s, t->e[m].attr);
			if (!has_attr(s, attrs[k]) && s->nattr < MAXATTR) s->attr[s->nattr++] = attrs[k];
		}
		/* Ren'Py recomputes defaults per display: a group left with none of its attributes (show x -sad) shows its default again */
		for (int j = 0; j < t->n; j++) {
			const Ent *e = &t->e[j];
			if (!e->dflt || e->group < 0 || e->attr < 0 || has_attr(s, e->attr) || s->nattr >= MAXATTR) continue;
			int any = 0; for (int m = 0; m < t->n && !any; m++) if (t->e[m].group == e->group && t->e[m].attr >= 0 && has_attr(s, t->e[m].attr)) any = 1;
			if (!any) s->attr[s->nattr++] = e->attr;
		}
	} else {
		char key[128] = ""; int kl = 0;
		for (int k = 0; k < na; k++) kl += snprintf(key + kl, sizeof key - kl, "%s%s", k ? " " : "", str[attrs[k]]);
		int found = -1;
		for (int j = 0; j < t->n; j++) if (!strcmp(str[t->e[j].attr], key)) { found = j; break; }
		if (found < 0 && na) for (int j = 0; j < t->n && found < 0; j++) {   /* partial: first entry holding every word */
			int all = 1; for (int k = 0; k < na && all; k++) if (!strstr(str[t->e[j].attr], str[attrs[k]])) all = 0;
			if (all) found = j;
		}
		if (found >= 0) s->attr[0] = found;
		else if (s->attr[0] < 0) { s->attr[0] = 0; misses++; }
		else if (na) misses++;
	}
	if (place == -1) own_keep(s, old);
	own_base(s);
}

/* flip_w > 0: mirror inside a canvas of that width starting at x (tiles and crop offsets mirrored too) */
/* scx/scy: scale; mirrored tiles (blit_flip / blit_vflip) are placed mirrored inside the image */
static void draw_tex2(Tex *tx, float x, float y, float scx, float scy, unsigned color) {
	float ex = tx->extra / 1000.f * scx, ey = tx->extra / 1000.f * scy;
	int fmt = tex_psm(tx);
	for (int i = 0; i < tx->ntiles; i++) {
		Tile *t = &tx->tl[i];
		float tx0 = blit_flip ? x + (tx->w - t->x - t->w) * ex : x + t->x * ex;
		float ty0 = blit_vflip ? y + (tx->h - t->y - t->h) * ey : y + t->y * ey;
		blit(t->px, fmt, t->w, t->h, t->stride, tx0, ty0, t->w * ex, t->h * ey, color, 1);
	}
}
static void draw_tex(Tex *tx, float x, float y, float sc, unsigned color) { draw_tex2(tx, x, y, sc, sc, color); }

/* ---- movies: one sceMpeg decoder (vn_movie.c); the file drawn this frame is the one that plays */
static int movie_want = -1, movie_active = -1, movie_idle, movie_clip, movie_gen;
/* below MEM_SOFT (mem_low): give back the user memory the player holds outside the heap, log what that freed */
static void mem_free_own(unsigned fk) {
	static unsigned logged_soft; char what[64] = ""; int n = 0;
	if (mem_reserve >= 0) { sceKernelFreePartitionMemory(mem_reserve); mem_reserve = -1; n += snprintf(what + n, sizeof what - n, " reserve %d KB", MEM_RESERVE_KB); }
	if (vn_movie_loaded() && vn_movie_unload())           /* only when no decoder thread exists */ n += snprintf(what + n, sizeof what - n, " movie decoder");
	if (!n && logged_soft == mem_soft_count) return;          /* nothing (more) to free: one line per dip */
	logged_soft = mem_soft_count;
	unsigned f1 = vm_free_kb();
	char t[160]; snprintf(t, sizeof t, "below %d KB: free_kb=%u, freed%s -> free_kb=%u (%+d KB)", MEM_SOFT_KB, fk, n ? what : " nothing (none held)", f1, (int)f1 - (int)fk);
	lr_tty_line("mem ", t);
	if (f1 >= MEM_CRIT_KB) lr_line("mem", t);
}
static void blit_frame(void *px, int w, int h, int stride, float x, float y, float dw, float dh, unsigned color) {
	blit_rgb = 1; blit(px, GU_PSM_8888, w, h, stride, x, y, dw, dh, color, 1); blit_rgb = 0;
}
/* draws the current picture of movie/anim file f in the logical box (x, y, w*zoom...); 0 = nothing to draw */
static int draw_movie_file(int f, float x, float y, float zoom, unsigned color, unsigned t0) {
	int mi = movie_idx(f); if (mi < 0) return 0;
	MovieRec *m = &movies[mi]; FileRec *fr = &files[f];
	if (m->kind == 6) {                  /* frame loop: every frame stays resident while it is on screen */
		unsigned el = now_ms() - t0; int k = (int)((unsigned long long)el * 90 / (m->ticks > 0 ? m->ticks : 7500));
		k = m->flags & 1 ? k % m->n : (k >= m->n ? m->n - 1 : k);
		for (int j = 0; j < m->n; j++) if (!find_tex(m->first + j)) { get_tex(m->first + j); break; }   /* one load per frame */
		for (int j = 0; j < m->n; j++) { Tex *t = find_tex(m->first + j); if (t) t->used = frame_no; }
		FileRec *ff = &files[m->first + k]; Tex *tx = find_tex(m->first + k);
		if (!tx) { for (int j = k; j >= 0 && !tx; j--) tx = find_tex(m->first + j), ff = &files[m->first + j]; }
		if (!tx) return 1;
		float lx = blit_flip ? x + (fr->ow - ff->ox - ff->w * tx->extra / 1000.f) * zoom : x + ff->ox * zoom;
		draw_tex(tx, lx, y + ff->oy * zoom, zoom, color);
		return 1;
	}
	if (movie_want < 0) movie_want = f;
	int w, h, stride; void *px = movie_active == f ? vn_movie_frame(&w, &h, &stride) : NULL;
	if (px) { int fl = blit_flip; blit_flip = 0; blit_frame(px, w, h, stride, x, y, fr->ow * zoom, fr->oh * zoom, color); blit_flip = fl; return 1; }
	Tex *st = get_tex(m->first);         /* poster still until the first picture (or when the decoder failed) */
	if (st) draw_tex(st, x + files[m->first].ox * zoom, y + files[m->first].oy * zoom, zoom, color);
	return 1;
}
static void sound_play(int ch, int f, int loop, int looped);
static void clips_stop(int c);
static void movie_sync(void) {         /* after a frame: start / stop the decoder to match what was drawn */
	vn_movie_poll();
	if (vn_suspending || vn_resume_gen != (unsigned)movie_gen) {      /* sleep: files are invalid; restart after */
		if (movie_active >= 0) { vn_movie_close(); if (movie_clip) clips_stop(2); movie_clip = 0; movie_active = -1; }
		if (!vn_suspending) movie_gen = vn_resume_gen;
		movie_want = -1; return;
	}
	int want = movie_want; movie_want = -1;
	if (want == movie_active) { movie_idle = 0; return; }
	if (want < 0 && ++movie_idle < 3) return;
	if (movie_active >= 0) { vn_movie_stop(); if (movie_clip) clips_stop(2); movie_clip = 0; movie_active = -1; }
	if (want >= 0 && (mem_low() || vm_free_kb() < MEM_CRIT_KB + vn_movie_need_kb())) {      /* it would take us below the critical floor */
		static unsigned nskip; char t[64]; snprintf(t, sizeof t, "free_kb=%u need_kb=%u", vm_free_kb(), vn_movie_need_kb());
		lr_tty_line("low memory: movie skipped ", t); if (!mem_low_flag && nskip++ < 8) lr_line("mem", t);
		movie_active = want; movie_idle = 0; return;
	}
	if (want >= 0) {
		MovieRec *m = &movies[movie_idx(want)];
		char path[320]; data_path(str[files[want].path], path, sizeof path);
		movie_active = want; movie_idle = 0;
		if (debug_flags & 128) lr_printf("moviereq", "%s audio=%d", str[files[want].path], (m->flags & 2) && m->audio >= 0 ? m->audio : -1);
		if (vn_movie_open(path, m->flags & 1, m->ticks) == 0 && (m->flags & 2) && m->audio >= 0 && files[m->audio].kind == 3) {
			clips_stop(2); sound_play(2, m->audio, m->flags & 1, 0); movie_clip = 1;
		}
	}
}

/* the layer entries of tag t drawn for this state (layered: always + active attributes; plain: one entry) */
static int ent_active(const Tag *t, const Shown *s, int j) {
	const Ent *e = &t->e[j];
	if (!t->layered) return j == s->attr[0];
	if (e->attr >= 0 && !has_attr(s, e->attr)) return 0;
	if (e->cond && lcw) {                 /* Ren'Py Layer.check: all of if_all, one of if_any (if any), none of if_not */
		const int *w = &lcw[e->cond - 1], *a = w + 3;
		for (int k = 0; k < w[0]; k++) if (!has_attr(s, a[k])) return 0;
		int any = !w[1]; for (int k = 0; k < w[1]; k++) if (has_attr(s, a[w[0] + k])) any = 1;
		if (!any) return 0;
		for (int k = 0; k < w[2]; k++) if (has_attr(s, a[w[0] + w[1] + k])) return 0;
	}
	return 1;
}

/* ---- ATL evaluation: the state at time e (ms) is computed from the start every frame (stateless) */
enum { AP_XPOS = 1, AP_YPOS, AP_XANCHOR, AP_YANCHOR, AP_XOFF, AP_YOFF, AP_ZOOM, AP_XZOOM, AP_YZOOM, AP_ALPHA, AP_ROT, AP_CROPX, AP_CROPY, AP_CROPW, AP_CROPH,
       AP_AROUNDX, AP_AROUNDY, AP_ANGLE, AP_RADIUS, AP_XSIZE, AP_YSIZE, AP_XTILE, AP_YTILE,
       /* 3D stage: zpos (px), zzoom (0/1), perspective (z11 in px, 0 = off), matrixtransform as per-axis scale - 1 and
        * offset (px), matrixanchor (unset = the box centre) */
       AP_ZPOS, AP_ZZOOM, AP_PERSP, AP_MSX, AP_MSY, AP_MSZ, AP_MOX, AP_MOY, AP_MOZ, AP_MAX, AP_MAY,
       AP_POLAR, AP_MANCH, AP_N };   /* AP_POLAR: 1 once angle/radius were set; AP_MANCH: 1 once matrixanchor was set;
                                      * sizes/crop w 0 = unset */
typedef struct { float v[AP_N]; unsigned char rel[AP_N]; float dim[AP_N]; } AtlState;   /* dim: px of 1.0 for fractions */
static float atl_f(int w) { union { int i; float f; } u; u.i = w; return u.f; }
static float atl_px(const AtlState *a, int k) { return a->rel[k] ? a->v[k] * a->dim[k] : a->v[k]; }
static void atl_put(AtlState *a, int pw, float v) { int k = pw & 255; if (k > 0 && k < AP_POLAR) { a->v[k] = v; a->rel[k] = (pw & 256) ? 1 : 0; if (k == AP_ANGLE || k == AP_RADIUS) a->v[AP_POLAR] = 1; if (k == AP_MAX || k == AP_MAY) a->v[AP_MANCH] = 1; } }
/* polar coordinates (around/angle/radius): Ren'Py sets the position from them, angle 0 = up, clockwise */
static void atl_polar(AtlState *a) {
	if (a->v[AP_POLAR] == 0) return;
	float r = a->v[AP_RADIUS], an = a->v[AP_ANGLE] * 0.017453293f;
	a->v[AP_XPOS] = atl_px(a, AP_AROUNDX) + r * sinf(an); a->rel[AP_XPOS] = 0;
	a->v[AP_YPOS] = atl_px(a, AP_AROUNDY) - r * cosf(an); a->rel[AP_YPOS] = 0;
}
/* crop rectangle (x, y, w, h) inside a w x h child; 0 = no crop */
static int atl_crop_rect(const AtlState *a, float w, float h, float *cr) {
	if (!(a->v[AP_CROPW] > 0) || !(a->v[AP_CROPH] > 0) || w <= 0 || h <= 0) return 0;
	float x = a->rel[AP_CROPX] ? a->v[AP_CROPX] * w : a->v[AP_CROPX], y = a->rel[AP_CROPY] ? a->v[AP_CROPY] * h : a->v[AP_CROPY];
	float cw = a->rel[AP_CROPW] ? a->v[AP_CROPW] * w : a->v[AP_CROPW], ch = a->rel[AP_CROPH] ? a->v[AP_CROPH] * h : a->v[AP_CROPH];
	if (x < 0) x = 0; if (y < 0) y = 0; if (x + cw > w) cw = w - x; if (y + ch > h) ch = h - y;
	if (cw <= 0 || ch <= 0) return 0;
	cr[0] = x; cr[1] = y; cr[2] = cw; cr[3] = ch; return 1;
}
/* a property value word: float bits, or (flag 512) an expression evaluated now: a float is a fraction for
 * positions / anchors, an int is game pixels (scaled to the PSP like the converter does for constants) */

static int eval(int e); static int expr_str; static float vf(int v, int f);
static float atl_val(int *pw, int word) {
	if (!(*pw & 512)) return atl_f(word);
	int r = eval(word), id = *pw & 255, pos = id == AP_XPOS || id == AP_YPOS || id == AP_XANCHOR || id == AP_YANCHOR;
	*pw &= 255;
	if (expr_str == 4) { float f = vf(r, 4); if (pos) *pw |= 256; return f; }
	return pos || id == AP_XOFF || id == AP_YOFF ? r * atl_sc : (float)r;
}
static int atl_ms(int d) { if (d >= 0) return d; int r = eval(-1 - d); return expr_str == 4 ? (int)(vf(r, 4) * 1000) : r * 1000; }
static float warp(int w, float t) {
	switch (w) { case 1: return .5f - cosf(3.14159265f * t) / 2; case 2: return cosf((1 - t) * 1.5707963f); case 3: return 1 - cosf(t * 1.5707963f); }
	return t;
}
/* runs words [w, w+len) at time e; returns the time it took (>= 0) or -1 when still running at e */
static float atl_block(const int *w, int len, float e, AtlState *a, int depth) {
	float used = 0; int i = 0;
	if (depth > 8) return 0;
	while (i < len) {
		int op = w[i];
		if (op == 0) break;
		if (op == 1) { int n = w[i + 1]; for (int k = 0; k < n; k++) { int pw = w[i + 2 + 2 * k]; float v = atl_val(&pw, w[i + 3 + 2 * k]); atl_put(a, pw, v); } i += 2 + 2 * n; }
		else if (op == 2) {
			int wp = w[i + 1], d = atl_ms(w[i + 2]), n = w[i + 3]; const int *pv = &w[i + 4]; i += 4 + 2 * n;
			if (e < d) {
				float t = warp(wp, d > 0 ? e / d : 1);
				for (int k = 0; k < n; k++) {
					int pw = pv[2 * k]; float to = atl_val(&pw, pv[2 * k + 1]); int id = pw & 255;
					if (id <= 0 || id >= AP_N) continue;
					if (id == AP_ANGLE || id == AP_RADIUS) a->v[AP_POLAR] = 1;
					if (((pw & 256) ? 1 : 0) == a->rel[id]) a->v[id] += (to - a->v[id]) * t;
					else { float from = atl_px(a, id), tpx = (pw & 256) ? to * a->dim[id] : to; a->v[id] = from + (tpx - from) * t; a->rel[id] = 0; }
				}
				return -1;
			}
			for (int k = 0; k < n; k++) { int pw = pv[2 * k]; float v = atl_val(&pw, pv[2 * k + 1]); atl_put(a, pw, v); }
			e -= d; used += d;
		}
		else if (op == 3) { int d = w[i + 1]; i += 2; if (e < d) return -1; e -= d; used += d; }
		else if (op == 4) {
			int count = w[i + 1]; i += 2;
			if (used <= 0) continue;
			float total = used + e;
			if (count <= 0 || total < count * used) {           /* again from the block start, values carried over */
				float ph = fmodf(total, used);
				atl_block(w, i - 2, ph, a, depth + 1);
				return -1;
			}
			e = total - count * used; used *= count;
		}
		else if (op == 5) { int n = w[i + 1]; float r = atl_block(&w[i + 2], n, e, a, depth + 1); i += 2 + n; if (r < 0) return -1; e -= r; used += r; }
		else if (op == 6) {                                    /* parallel group: consecutive A_PARALLEL items */
			float mx = 0; int blocked = 0;
			while (i < len && w[i] == 6) { int n = w[i + 1]; float r = atl_block(&w[i + 2], n, e, a, depth + 1); i += 2 + n; if (r < 0) blocked = 1; else if (r > mx) mx = r; }
			if (blocked) return -1;
			e -= mx; used += mx;
		}
		else break;
	}
	return used;
}
/* `show tag:` with a new ATL block on an image already showing: Ren'Py's new transform starts from the old one's
 * properties (position, zoom, alpha ...). Kept per (tag, layer) apart from Shown (whose layout is in the saves). */
typedef struct { int tag, layer, valid; float v[AP_N]; unsigned char rel[AP_N]; } AtlBase;
static AtlBase *atl_base; static int natl_base;
static const AtlBase *atl_base_cur;          /* the base the next atl_eval starts from */
static AtlBase *atl_base_of(int tag, int layer) { for (int i = 0; i < natl_base; i++) if (atl_base[i].valid && atl_base[i].tag == tag && atl_base[i].layer == layer) return &atl_base[i]; return NULL; }
static AtlBase *atl_base_new(void) {         /* a free entry (NULL: out of memory) */
	for (int i = 0; i < natl_base; i++) if (!atl_base[i].valid) return &atl_base[i];
	int n = natl_base ? natl_base * 2 : 16; AtlBase *b = realloc(atl_base, n * sizeof *b); if (!b) return NULL;
	memset(b + natl_base, 0, (n - natl_base) * sizeof *b); atl_base = b; b += natl_base; natl_base = n; return b;
}
static void atl_base_clear(void) { for (int i = 0; i < natl_base; i++) atl_base[i].valid = 0; }
static void own_into(AtlBase *b, const OwnP *o) {
	for (int i = 0; i < 4; i++) if (o->set >> i & 1) { b->v[AP_XPOS + i] = o->v[i]; b->rel[AP_XPOS + i] = o->rel >> i & 1; }
}
/* shown with a program: what the picture says about its own place comes before what its tag had and the default place (Ren'Py:
 * Transform.get_placement asks the child first). Also after a load, which has no starting points: the default one, then this */
static void own_base(const Shown *s) {
	const OwnP *o = s->place < -1 ? own_of(s) : NULL; if (!o) return;
	AtlBase *b = atl_base_of(s->tag, s->layer);
	if (!b) {
		if (!(b = atl_base_new())) return;
		memset(b, 0, sizeof *b); b->tag = s->tag; b->layer = s->layer; b->valid = 1;
		b->v[AP_XPOS] = b->v[AP_XANCHOR] = .5f; b->v[AP_YPOS] = b->v[AP_YANCHOR] = 1.f;
		b->rel[AP_XPOS] = b->rel[AP_YPOS] = b->rel[AP_XANCHOR] = b->rel[AP_YANCHOR] = 1;
		b->v[AP_ZOOM] = b->v[AP_XZOOM] = b->v[AP_YZOOM] = b->v[AP_ALPHA] = 1.f;
	}
	own_into(b, o);
}
static int atl_pos_unset;
static void atl_eval(int prog, unsigned t0, float img_w, float img_h, AtlState *a) {
	memset(a, 0, sizeof *a);
	a->v[AP_XPOS] = .5f; a->rel[AP_XPOS] = 1; a->v[AP_XANCHOR] = .5f; a->rel[AP_XANCHOR] = 1;
	a->v[AP_YPOS] = 1.f; a->rel[AP_YPOS] = 1; a->v[AP_YANCHOR] = 1.f; a->rel[AP_YANCHOR] = 1;
	a->v[AP_ZOOM] = a->v[AP_XZOOM] = a->v[AP_YZOOM] = a->v[AP_ALPHA] = 1.f;
	if (atl_pos_unset) a->v[AP_XPOS] = a->v[AP_YPOS] = a->v[AP_XANCHOR] = a->v[AP_YANCHOR] = NAN;   /* (screens: only what the transform sets) */
	if (atl_base_cur) { memcpy(a->v, atl_base_cur->v, sizeof a->v); memcpy(a->rel, atl_base_cur->rel, sizeof a->rel); atl_base_cur = NULL; }
	a->dim[AP_XPOS] = a->dim[AP_AROUNDX] = a->dim[AP_XSIZE] = gw; a->dim[AP_YPOS] = a->dim[AP_AROUNDY] = a->dim[AP_YSIZE] = gh; a->dim[AP_XANCHOR] = img_w; a->dim[AP_YANCHOR] = img_h;
	if (prog < 0 || prog >= natl) return;
	atl_block(&atl_words[prog], natl - prog, (float)(now_ms() - t0), a, 0);
	atl_polar(a);
}

static int cam_prog = -1; static unsigned cam_t0;   /* camera: an ATL program applied to the master layer */
/* the camera program's starting state: Ren'Py's camera statement keeps the old camera transform's properties
 * (perspective, anchors ...) and runs the new ATL from there; a new camera starts at the layer's top-left */
static AtlBase cam_base;
static void cam_eval(AtlState *cs) {
	if (cam_base.valid) atl_base_cur = &cam_base;
	else { static AtlBase d; memset(&d, 0, sizeof d); d.valid = 1; d.v[AP_ZOOM] = d.v[AP_XZOOM] = d.v[AP_YZOOM] = d.v[AP_ALPHA] = 1.f; atl_base_cur = &d; }
	atl_eval(-2 - cam_prog, cam_t0, gw, gh, cs);
}
static void cam_set(int prog) {
	AtlBase nb; memset(&nb, 0, sizeof nb);
	if (prog < -1 && cam_prog < -1) { AtlState cs; cam_eval(&cs); memcpy(nb.v, cs.v, sizeof nb.v); memcpy(nb.rel, cs.rel, sizeof nb.rel); nb.valid = 1; }
	cam_base = nb; cam_prog = prog; cam_t0 = now_ms();
}
/* 3D stage on one axis (0 = x, 1 = y), Ren'Py's matrix order: the image's box [b0, b0 + bl) (layer px) goes through its
 * own matrixtransform (about matrixanchor) and zzoom (about the box centre), then a perspective camera's placement
 * (moves the camera, so the scene the other way) and matrixtransform, then the projection z11 / (z11 - z) about the
 * layer centre (f). Every step is a scale + offset, so the result is k * x + d. */
static void stage_axis(int ax, const AtlState *as, const AtlState *cs, float q, float f, float b0, float bl, float gdim, float *k, float *d) {
	float a = b0, b = b0 + bl, m = b0 + bl / 2;
	if (as) {
		float s = 1 + as->v[AP_MSX + ax], o = as->v[AP_MOX + ax];
		float c = b0 + (as->v[AP_MANCH] ? (as->rel[AP_MAX + ax] ? as->v[AP_MAX + ax] * bl : as->v[AP_MAX + ax]) : bl / 2);
		a = s * (a - c) + c + o; b = s * (b - c) + c + o;
	}
	a = m + q * (a - m); b = m + q * (b - m);
	if (cs) {
		float an = cs->rel[AP_XANCHOR + ax] ? cs->v[AP_XANCHOR + ax] * gdim : cs->v[AP_XANCHOR + ax];
		float pl = atl_px(cs, AP_XPOS + ax) + cs->v[AP_XOFF + ax] - an;
		float s = 1 + cs->v[AP_MSX + ax], o = cs->v[AP_MOX + ax];
		float c = cs->v[AP_MANCH] ? (cs->rel[AP_MAX + ax] ? cs->v[AP_MAX + ax] * gdim : cs->v[AP_MAX + ax]) : gdim / 2;
		a -= pl; b -= pl;
		a = s * (a - c) + c + o; b = s * (b - c) + c + o;
		a = gdim / 2 + (a - gdim / 2) * f; b = gdim / 2 + (b - gdim / 2) * f;
	}
	*k = bl > 0 ? (b - a) / bl : 1; *d = a - *k * b0;
}
static float shake_x, shake_y;
static float move_t = 1; static int move_warp;   /* TR_MOVE progress: images glide from their place in prev[] */
/* file kind 8: dynamic text (template with \x01e<expr>\x02 interpolations) drawn from the font at w/10 px;
 * ox/oy = the picture's own anchor (per mille), mapped like a picture's crop box onto the default anchor (0.5, 1.0) */
static void expand(const char *src, char *out, int len);
static int dyn_text(const FileRec *fr, char *buf, int n, float *w, float *h) {
	int fi = fr->fmt < MAXFONT && fonts[fr->fmt].n ? fr->fmt : 0; const Font *f = &fonts[fi];
	int pct = f->size ? fr->w * 10 / f->size : 100; if (pct < 10) pct = 10; if (pct > 2000) pct = 2000;
	int o = snprintf(buf, n, "%cz%d;", MK, pct);
	expand(str[fr->path >= 0 && fr->path < nstr ? fr->path : nstr], buf + o, n - o);
	*w = text_w(f, buf, NULL); *h = f->lineh * pct / 100.f;
	return fi;
}
static void draw_dyn_text(const FileRec *fr, float x0, float y0, float zoom, unsigned a) {
	char buf[160]; float w, h; int fi = dyn_text(fr, buf, sizeof buf, &w, &h);
	const Font *f = &fonts[fi]; float k = h / (f->lineh ? f->lineh : 1);
	float lw = w * zoom, lh = h * zoom;      /* logical box = the text: own anchor shifts it within */
	float x = x0 + (0.5f - fr->ox / 1000.f) * lw, y = y0 + (1.0f - fr->oy / 1000.f) * lh;
	if (lw > SCR_W - 8 && lw > 0) { float k = (SCR_W - 8) / lw; zoom *= k; x += lw * (1 - k) / 2; lw *= k; lh *= k; }   /* on-screen guard */
	/* slid back inside when only a little is past an edge (the bigger PSP font); text mostly off screen is moving */
	if (x + lw > SCR_W - 4 && x + lw - (SCR_W - 4) < lw / 3) x = SCR_W - 4 - lw;
	if (x < 4 && 4 - x < lw / 3) x = 4;
	if (y + lh > SCR_H - 2 && y + lh - (SCR_H - 2) < lh / 2) y = SCR_H - 2 - lh;
	if (y < 2 && 2 - y < lh / 2) y = 2;
	unsigned c = fr->color; c = (c & 0xFFFFFF) | ((((c >> 24) * a) / 255) << 24);
	if (zoom != 1.f) { char b2[176]; snprintf(b2, sizeof b2, "%cz%d;%s", MK, (int)(zoom * 100), buf); draw_text(fi, x, y - f->asc * (1 - k * zoom), b2, NULL, c, 0); }
	else draw_text(fi, x, y - f->asc * (1 - k), buf, NULL, c, 0);
}
/* probe: draws nothing, returns 1 when the picture hides everything below it (opaque over the whole game area) */
static int draw_shown(const Shown *s, unsigned alpha_mul, int probe) {
	int covers = 0;
	Tag *t = &tags[s->tag];
	Place pl = { SCR_W / 2, 500, SCR_H - 1, 1000, 1000, 1000 };
	if (s->place >= 0 && s->place < nplace) pl = places[s->place];
	int flip = pl.zoom < 0, atl = s->place < -1;
	float zoom = (flip ? -pl.zoom : pl.zoom) / 1000.f, zoom_y = zoom;
	int first = 1; float x0 = 0, y0 = 0, W = 0;
	AtlState as;
	float cr[4] = { 0, 0, 0, 0 }; int clip = 0, clipped = 0, ntx = 1, nty = 1;     /* ATL crop / tile */
	if (atl) {
		int j0 = 0; while (j0 < t->n && !ent_active(t, s, j0)) j0++;
		int f0i = j0 < t->n ? ent_file(t->e[j0].file) : -1;
		FileRec *f0 = f0i >= 0 ? &files[f0i] : NULL;
		atl_base_cur = atl_base_of(s->tag, s->layer);
		atl_eval(-2 - s->place, s->t0, f0 ? f0->ow : 0, f0 ? f0->oh : 0, &as);
		float zx = as.v[AP_ZOOM] * as.v[AP_XZOOM], zy = as.v[AP_ZOOM] * as.v[AP_YZOOM];
		flip = zx < 0; blit_vflip_next = zy < 0; zoom = flip ? -zx : zx; zoom_y = zy < 0 ? -zy : zy;
		float a = as.v[AP_ALPHA]; pl.alpha = (short)(a < 0 ? 0 : a > 1 ? 1000 : a * 1000);
		/* Ren'Py order: crop, then size (xsize/ysize scale the cropped child), zoom, tile */
		float iw = f0 ? f0->ow : 0, ih = f0 ? f0->oh : 0;
		cr[2] = iw; cr[3] = ih; clip = atl_crop_rect(&as, iw, ih, cr);
		float xs = atl_px(&as, AP_XSIZE), ys = atl_px(&as, AP_YSIZE);
		if (xs > 0 && cr[2] > 0) { zoom *= xs / cr[2]; if (!(ys > 0)) zoom_y *= xs / cr[2]; }    /* one side: aspect kept */
		if (ys > 0 && cr[3] > 0) { zoom_y *= ys / cr[3]; if (!(xs > 0)) zoom *= ys / cr[3]; }
		ntx = as.v[AP_XTILE] >= 2 ? (int)as.v[AP_XTILE] : 1; nty = as.v[AP_YTILE] >= 2 ? (int)as.v[AP_YTILE] : 1;
		if (ntx > 16) ntx = 16; if (nty > 16) nty = 16;
	}
	for (int j = 0; j < t->n; j++) {
		if (!ent_active(t, s, j)) continue;
		Ent *e = &t->e[j];
		int ef = ent_file(e->file); if (ef < 0) continue;
		FileRec *fr = &files[ef];
		float fow = fr->ow, foh = fr->oh;
		if (fr->kind == 8) { char tb[160]; dyn_text(fr, tb, sizeof tb, &fow, &foh); }
		if (first) {
			W = fow * zoom; float H = foh * zoom_y;
			float bx, by, bw, bh;          /* the placed box (screen px), for the 3D stage below */
			if (atl) {
				float Wv = (clip ? cr[2] : fow) * zoom * ntx, Hv = (clip ? cr[3] : foh) * zoom_y * nty;   /* the visible box */
				as.dim[AP_XANCHOR] = Wv; as.dim[AP_YANCHOR] = Hv;
				x0 = gx + atl_px(&as, AP_XPOS) + as.v[AP_XOFF] - (as.rel[AP_XANCHOR] ? as.v[AP_XANCHOR] * Wv : as.v[AP_XANCHOR] * zoom) + shake_x;
				y0 = gy + atl_px(&as, AP_YPOS) + as.v[AP_YOFF] - (as.rel[AP_YANCHOR] ? as.v[AP_YANCHOR] * Hv : as.v[AP_YANCHOR] * zoom_y) + shake_y;
				blit_rot = as.v[AP_ROT] * 0.017453293f; blit_cx = x0 + Wv / 2; blit_cy = y0 + Hv / 2;
				bx = x0; by = y0; bw = Wv; bh = Hv;
				if (clip) { x0 -= cr[0] * zoom; y0 -= cr[1] * zoom_y; }     /* the image origin: the crop's corner at the box */
			} else {
				float px = pl.x, py = pl.y, ax = pl.xa / 1000.f * W, ay = pl.ya / 1000.f * H;
				const OwnP *o = s->place == -1 ? own_of(s) : NULL;      /* no at list: its own place */
				if (o) {
					if (o->set & 1) px = gx + (o->rel & 1 ? o->v[0] * gw : o->v[0]);
					if (o->set & 2) py = gy + (o->rel & 2 ? o->v[1] * gh : o->v[1]);
					if (o->set & 4) ax = o->rel & 4 ? o->v[2] * W : o->v[2] * zoom;
					if (o->set & 8) ay = o->rel & 8 ? o->v[3] * H : o->v[3] * zoom_y;
				}
				x0 = px - ax + shake_x; y0 = py - ay + shake_y; bx = x0; by = y0; bw = W; bh = H;
			}
			first = 0;
			AtlState cs; int cam = s->layer == 0 && cam_prog < -1;
			if (cam) cam_eval(&cs);
			float z11 = cam ? cs.v[AP_PERSP] : 0;
			int own = atl && (as.v[AP_MSX] || as.v[AP_MSY] || as.v[AP_MOX] || as.v[AP_MOY] || (z11 > 0 && (as.v[AP_ZPOS] || as.v[AP_MSZ] || as.v[AP_MOZ])));
			if (z11 > 0 || own) {          /* 3D stage: perspective camera and/or the image's own matrixtransform */
				float zp = atl ? as.v[AP_ZPOS] : 0, z = atl ? (1 + as.v[AP_MSZ]) * zp + as.v[AP_MOZ] : 0, f = 1, q = 1;
				if (z11 > 0) {
					z = (1 + cs.v[AP_MSZ]) * (z - cs.v[AP_ZPOS]) + cs.v[AP_MOZ];
					if (z11 - z < 1) { blit_rot = 0; blit_vflip_next = 0; return 0; }        /* at or behind the camera */
					f = z11 / (z11 - z);
					if (atl && as.v[AP_ZZOOM] && zp) q = (z11 - zp) / z11;
				}
				float kx, dx, ky, dy;
				stage_axis(0, atl ? &as : NULL, z11 > 0 ? &cs : NULL, q, f, bx - gx, bw, gw, &kx, &dx);
				stage_axis(1, atl ? &as : NULL, z11 > 0 ? &cs : NULL, q, f, by - gy, bh, gh, &ky, &dy);
				x0 = gx + kx * (x0 - gx) + dx; y0 = gy + ky * (y0 - gy) + dy; W *= kx; zoom *= kx; zoom_y *= ky;
				blit_cx = gx + kx * (bx + bw / 2 - gx) + dx; blit_cy = gy + ky * (by + bh / 2 - gy) + dy;
			}
			if (cam && !(z11 > 0)) {          /* camera: zoom and move the whole master layer */
				float cz = cs.v[AP_ZOOM] * cs.v[AP_XZOOM], czy = cs.v[AP_ZOOM] * cs.v[AP_YZOOM];
				if (cz < 0) cz = -cz; if (czy < 0) czy = -czy;
				float ox = gx + atl_px(&cs, AP_XPOS) + cs.v[AP_XOFF] - (cs.rel[AP_XANCHOR] ? cs.v[AP_XANCHOR] * gw : cs.v[AP_XANCHOR]) * cz;
				float oy = gy + atl_px(&cs, AP_YPOS) + cs.v[AP_YOFF] - (cs.rel[AP_YANCHOR] ? cs.v[AP_YANCHOR] * gh : cs.v[AP_YANCHOR]) * czy;
				x0 = ox + (x0 - gx) * cz; y0 = oy + (y0 - gy) * czy; W *= cz; zoom *= cz; zoom_y *= czy;
				blit_cx = x0 + W / 2; blit_cy = y0 + fr->oh * zoom_y / 2;
			}
			if (move_t < 1 && !atl) {          /* with move: from the old static place (same tag and layer) */
				for (int k = 0; k < nprev; k++) if (prev[k].tag == s->tag && prev[k].layer == s->layer && prev[k].place != s->place && prev[k].place >= 0 && prev[k].place < nplace) {
					Place *o = &places[prev[k].place]; float oz = (o->zoom < 0 ? -o->zoom : o->zoom) / 1000.f;
					float ox = o->x - o->xa / 1000.f * fr->ow * oz, oy = o->y - o->ya / 1000.f * fr->oh * oz, t = move_warp ? .5f - cosf(3.14159265f * move_t) / 2 : move_t;
					x0 = ox + (x0 - ox) * t; y0 = oy + (y0 - oy) * t; break;
				}
			}
			if (probe && (clip || blit_rot != 0)) break;
			if (clip) {           /* crop: clip to the box (inside the game area) */
				float cx = x0 + cr[0] * zoom, cy = y0 + cr[1] * zoom_y, cw = cr[2] * zoom * ntx, ch = cr[3] * zoom_y * nty;
				float x1 = cx + cw < gx + gw ? cx + cw : gx + gw, y1 = cy + ch < gy + gh ? cy + ch : gy + gh;
				if (cx < gx) cx = gx; if (cy < gy) cy = gy;
				if (x1 <= cx || y1 <= cy) { blit_rot = 0; blit_vflip_next = 0; return 0; }
				sceGuScissor((int)cx, (int)cy, (int)(x1 - cx + .5f), (int)(y1 - cy + .5f)); clipped = 1;
			}
		}
		unsigned a = (unsigned)(pl.alpha * alpha_mul / 1000);
		if (a > 255) a = 255;
		if (probe) {              /* fmt 0: a picture without any transparency */
			if (a < 255) break;
			if (fr->kind == 1) covers = (fr->color >> 24) == 255;
			else if (fr->kind == 0 && fr->fmt == 0 && x0 <= gx + .01f && y0 <= gy + .01f && x0 + W >= gx + gw - .01f && y0 + fr->oh * zoom_y >= gy + gh - .01f) {
				Tex *tx = get_tex(ef);     /* loaded and as big as its picture (not one part of a bigger one) */
				covers = tx && fr->ox <= 0 && fr->oy <= 0 && fr->ox + tx->w * tx->extra / 1000.f >= fr->ow - .01f && fr->oy + tx->h * tx->extra / 1000.f >= fr->oh - .01f;
			}
			if (covers) break;
			continue;
		}
		if (fr->kind == 1) { fill_rect(gx, gy, gw, gh, (fr->color & 0xFFFFFF) | ((((fr->color >> 24) * a) / 255) << 24)); continue; }
		if (fr->kind == 8) { draw_dyn_text(fr, x0, y0, zoom, a); continue; }
		if (fr->kind == 9 || fr->kind == 11) { s_draw_file(ef, x0, y0, fr->ow * zoom, fr->oh * zoom_y, a << 24 | 0xFFFFFF); continue; }
		if (fr->kind == 5 || fr->kind == 6) {
			blit_flip = flip;
			draw_movie_file(ef, x0, y0, zoom, a << 24 | 0xFFFFFF, s->t0);
			blit_flip = 0; continue;
		}
		Tex *tx = get_tex(ef);
		if (tx) {
			blit_flip = flip; blit_vflip = blit_vflip_next;
			float H = fr->oh * zoom_y;
			float lx = flip ? x0 + W - (fr->ox + fr->w * tx->extra / 1000.f) * zoom : x0 + fr->ox * zoom;   /* layer mirrored in the canvas */
			float ly = blit_vflip ? y0 + H - (fr->oy + fr->h * tx->extra / 1000.f) * zoom_y : y0 + fr->oy * zoom_y;
			float tw = (clip ? cr[2] : fr->ow) * zoom, th = (clip ? cr[3] : fr->oh) * zoom_y;    /* xtile/ytile: repeats */
			for (int ty = 0; ty < nty; ty++) for (int tx_ = 0; tx_ < ntx; tx_++) {
				draw_tex2(tx, lx + tx_ * tw, ly + ty * th, zoom, zoom_y, a << 24 | 0xFFFFFF);
			}
			blit_flip = 0; blit_vflip = 0;
		}
	}
	blit_rot = 0; blit_vflip_next = 0;
	if (clipped) { if (gw < SCR_W || gh < SCR_H - 2) sceGuScissor(gx, gy, gw, gh); else sceGuScissor(0, 0, SCR_W, SCR_H); }
	return covers;
}
static int shows_movie(const Shown *s) {     /* a movie runs on (with its sound) while something hides it */
	const Tag *t = &tags[s->tag];
	for (int j = 0; j < t->n; j++) if (ent_active(t, s, j)) { int f = ent_file(t->e[j].file); if (f >= 0 && files[f].kind == 5) return 1; }
	return 0;
}

static void draw_scene(Shown *s, int n) {
	int lo = 1 << 30, hi = -(1 << 30), cl = -(1 << 30), ci = -1;
	/* what is hidden by the topmost picture that covers the game area (layer cl, place ci) is not drawn: its textures
	 * can go, a long flipbook would need them all in every frame */
	for (int L = 1 << 30; n > 1 && ci < 0; ) {
		int next = -(1 << 30);
		for (int i = n - 1; i >= 0 && ci < 0; i--) { if (s[i].layer == L) { if (draw_shown(&s[i], 255, 1)) cl = L, ci = i; } else if (s[i].layer < L && s[i].layer > next) next = s[i].layer; }
		if (next == -(1 << 30)) break;
		L = next;
	}
	if (gw < SCR_W || gh < SCR_H - 2) sceGuScissor(gx, gy, gw, gh);     /* bars stay black */
	for (int i = 0; i < n; i++) { if (s[i].layer < lo) lo = s[i].layer; if (s[i].layer > hi) hi = s[i].layer; }
	for (int L = lo; L <= hi; ) {                  /* layers bottom to top, show order within a layer */
		int next = 1 << 30;
		for (int i = 0; i < n; i++) { if (s[i].layer == L) { if (L > cl || (L == cl && i >= ci) || shows_movie(&s[i])) draw_shown(&s[i], 255, 0); } else if (s[i].layer > L && s[i].layer < next) next = s[i].layer; }
		L = next;
	}
	sceGuScissor(0, 0, SCR_W, SCR_H);
}

/* ------------------------------------------------------------------------------------------------ interpreter state */
enum { ST_RUN, ST_SAY, ST_MENU, ST_PAUSE, ST_TRANS, ST_TITLE, ST_SYS, ST_SLOTS, ST_PREFS, ST_HISTORY, ST_END, ST_MOVIE, ST_SCREEN, ST_INPUT };
/* screen.c (screen-language subset), included below */
static int scr_op(const int *c); static void scr_scene(int layer); static void scr_draw(void); static void scr_title(void); static void scr_reset(void);
static int label_by_name(const char *nm); static void s_leave_call(void);
static int act_mode, act_pc, act_state;      /* a screen action subroutine is running (OP_ARET returns to act_pc / act_state) */
static int save_game(int slot);
#define SLOTS 6               /* save slots (the last one takes the game's own renpy.save checkpoints) */
static void scr_load(void); static int scr_input(void); static int scr_title_on;
static int scr_saved_list(const char **names, int *layers, int max); static void scr_restore(const char *name, int layer);   /* shown screens in saves (SCR1) */
static int state = ST_TITLE, pc, interact_pc, stack[64], sp;
/* say */
static int say_char = -1, say_text = -1, say_page, box_hidden;
static int say_keep;      /* a say without interaction (interact=False): its box stays under the next screen / pause */
static char say_buf[2048];
static const char *ls[MAXLINES], *le[MAXLINES]; static int nlines;
static unsigned say_start;
static int box_page_lines = 4;     /* say box lines per page (the game's textbox height decides, 3..5) */
static int say_ps = 4;             /* lines per page of the current say text (pages balanced) */
static int FD = 0, FN = 1, FU = 0, FC = 0;      /* fonts: dialogue, name, menus, choices (skin.c) */
static int say_wrap_w = SCR_W - 32;
static int say_font_cur = 0;
static int FD0, FC0;                  /* dialogue / choice fonts before the Text size preference */
static int fsz(int f);
static void apply_text_size(void); static void say_paginate(void);          /* font of the current speaker's dialogue (box height) */
#define BOX_LINES box_page_lines
static int box_lines = 4;          /* say box height in lines (menus: just what the caption needs) */
/* lists (script menus, title, system menu, slots, preferences) */
#define LISTBUF 640                      /* a choice's full text (markup and interpolation included) */
typedef struct { int n, sel, top; const char *text[16]; int val[16]; char buf[16][LISTBUF]; } List;
static List list;
static int choice_first;              /* first row of the choice scroll window (reset per menu) */
static unsigned choice_cut; static int choice_cut_seen = -1;   /* choices whose text did not fit (should stay 0) */
static int menu_caption_char = -1, menu_caption = -1;
static char menu_cap_dyn[2048];          /* an `extend` caption: the line said last (run time) + the extension */
static int back_state, slots_saving;
/* pause / transition */
static unsigned pause_until; static int pause_click;
static int tr_kind, tr_d1, tr_d2, tr_d3; static unsigned tr_start, tr_color = 0xFF000000;   /* kind: 1 dissolve, 2 fade (colour), 4 shake */
static unsigned tr_frames, tr_us_sum, tr_us_max, tr_last_us, tr_logged, tr_slow_frames;
static int autoplay_ms, autoplay_skip; static unsigned state_since;
static int skipping;
/* preferences (prefs.bin in the game folder) */
/* textsize: 0 small 1 normal 2 large; mouse: the virtual cursor (stick) on; mspeed 1..5 (fields after textsize were
 * added later: a shorter prefs.bin loads with their defaults) */
/* mdef: 1 = written by a player whose mouse default is on (an older prefs.bin's mouse = 0 was only the old default,
 * so it loads as on once; turned off since, it stays off) */
/* mdz: the smallest stick dead zone, 0 auto .. 3 (stick_rest.h) */
typedef struct { char magic[4]; int cps, afm, music, sfx, voice, textsize, mouse, mspeed, mdef, cdef, mdz; } Prefs;
#define PREFS_V2_SIZE 28
static Prefs prefs = { "RVP2", -1, 0, 70, 80, 100, 1, 1, 3, 1, 1, 0 };    /* cps -1: the game's own text speed */
/* mouse mode (Preferences > Mouse cursor): the analog stick moves a cursor, Cross clicks what is under it, Circle
 * is the right click. m_active: the stick moved last (the hover drives the focus, the cursor shows); a d-pad Left / Right or L press
 * gives the focus back to the d-pad where there is a focus to move (the cursor hides, as Ren'Py hides the mouse on keyboard use, and waits on the focus: m_focus_pos). Up / Down are the mouse wheel while it shows. Built-in lists
 * (title, game menu, slots, preferences, choices) register their rows as hit boxes while drawing (mh[]); screens
 * hit-test their focus list (screen.c). */
static float m_x = SCR_W / 2, m_y = SCR_H / 2;
static int m_active, m_warp;     /* m_warp: put the cursor on the selected row (just turned on: the row stays selected) */
static int m_on(void) { return prefs.mouse && m_active; }
typedef struct { short x, y, w, h, i; } MHit;
static MHit mh[48]; static int nmh, mh_gen, list_gen;
static void mhit_add(int x, int y, int w, int h, int i) {
	if (nmh < (int)(sizeof mh / sizeof mh[0])) { MHit *m = &mh[nmh++]; m->x = x; m->y = y; m->w = w; m->h = h; m->i = i; }
	mh_gen = list_gen;
}
/* mouse mode: the keyboard's key cells as hit boxes (registered while drawing; row KB_ROWS = Space / Del / Enter) */
static struct { short x, y, w, h; signed char r, c; } kbhit[96]; static int nkbhit;
static int kb_hit(void) {
	for (int k = 0; k < nkbhit; k++) if (m_x >= kbhit[k].x && m_x < kbhit[k].x + kbhit[k].w && m_y >= kbhit[k].y && m_y < kbhit[k].y + kbhit[k].h) return k;
	return -1;
}
static int mhit_list(void) {         /* the list row under the cursor (-1: none, or the rows drawn were another list's) */
	if (mh_gen != list_gen) return -1;
	for (int k = nmh - 1; k >= 0; k--) { MHit *m = &mh[k]; if (m_x >= m->x && m_x < m->x + m->w && m_y >= m->y && m_y < m->y + m->h) return m->i; }
	return -1;
}
#define NCPS 5
static const int cps_steps[NCPS] = { -1, 0, 120, 60, 30 };      /* Game default / Instant / Fast / Normal / Slow */
static const char *const cps_names[NCPS] = { "Game default", "Instant", "Fast", "Normal", "Slow" };
/* the text speed in use (0: instant): the PSP setting, or with "Game default" the game's preferences.text_cps (the
 * converter starts it at the game's default / config.default_text_cps, Ren'Py's 0 = instant without one; the game may
 * change it, it is kept in persistent.bin like Ren'Py's preferences) */
static int cps_var = -2; static int vi(int v, int f);
static int text_cps(void) {
	if (prefs.cps >= 0) return prefs.cps;
	if (cps_var == -2) cps_var = var_by_name("preferences.text_cps");
	if (cps_var < 0 || cps_var >= nvar || (var_str[cps_var] && var_str[cps_var] != 4)) return 0;
	int v = vi(vars[cps_var], var_str[cps_var]); return v > 0 ? v : 0;
}
static const char *const afm_names[] = { "Off", "Slow", "Normal", "Fast" };
/* history */
#define HIST 64
static struct { int c, text; } hist[HIST]; static int nhist, hist_head, hist_scroll;
/* music state (for saves) and requests coalesced while skipping */
typedef struct { int valid, kind, n, files[16], fi, fo, loop; unsigned t; } MusicReq;
static MusicReq cur_music, pend_music;
static int voice_n, voice_files[16];
/* for saves (Ren'Py keeps what a channel plays with loop and restarts it on load; the voice of the line being shown
 * plays again on load): the looping file of each sound slot, the current line's voice */
static int line_voice_n, line_voice[16];
static int expr_str;
static unsigned char *is_pers; static int pers_dirty;     /* persistent.* variables */
static int nvl_n, nvl_c[24], nvl_t[24];                    /* NVL page entries (character, text) */
/* renpy.movie_cutscene */
static int cut_file = -1, cut_stopm; static MusicReq cut_music;

/* ---- lists / sets (flag 2), dicts (flag 3, key/value pairs) and objects: heap handles (pyobj.c) */
static float vf(int v, int f); static int vi(int v, int f);
static int expr_id;                       /* a list result's pool entry */

static float vf(int v, int f) { union { int i; float f; } u; if (f != 4) return (float)v; u.i = v; return u.f; }
static float var_num(int v) { return v >= 0 && v < nvar ? vf(vars[v], var_str[v]) : 0; }
static int fv(float x) { union { int i; float f; } u; u.f = x; return u.i; }
static int vi(int v, int f) { return f == 4 ? (int)vf(v, 4) : v; }          /* a value as an int (indices, ms) */
#include "pyobj.c"
#ifdef VN_HOST
/* host scripts: `set name value` (int, float, 'string', True/False/None, ['a', 'b'] list of strings) */
static int vnh_str(const char **pp) {
	const char *p = *pp; char q = *p++; const char *e = strchr(p, q); if (!e) e = p + strlen(p);
	int id = rs_new(p, (int)(e - p)); *pp = *e ? e + 1 : e; return id;
}
static char vnh_jump[128];
static void input_type(char ch);
void vnhost_type(const char *t) { if (state != ST_INPUT) { fprintf(stderr, "vnhost: type: no keyboard open\n"); return; } for (; *t; t++) input_type(*t); }   /* host script `type TEXT`: keys typed on the open keyboard */
static int m_nav_ok(void);
void vnhost_mouse(const char *a) {    /* host script `mouse on|off|X Y`: mouse mode (as the preference) / the cursor moved there */
	if (!strcmp(a, "on")) { prefs.mouse = 1; m_active = 1; } else if (!strcmp(a, "off")) prefs.mouse = 0;
	else { float x, y; if (sscanf(a, "%f %f", &x, &y) == 2) { m_x = x; m_y = y; m_active = prefs.mouse; } }
	fprintf(stderr, "vnhost: mouse %s %s at %.0f,%.0f state=%d skip=%d box_hidden=%d nav=%d\n", prefs.mouse ? "on" : "off", m_active ? "shown" : "hidden", m_x, m_y, state, skipping, box_hidden, m_nav_ok());
	if (state == ST_INPUT) for (int k = 0; k < nkbhit; k++) if (kbhit[k].r >= 2 && kbhit[k].c < 3) fprintf(stderr, "vnhost: kbhit %d,%d rect=%d,%d %dx%d\n", kbhit[k].r, kbhit[k].c, kbhit[k].x, kbhit[k].y, kbhit[k].w, kbhit[k].h);
	for (int k = 0; k < nmh && mh_gen == list_gen; k++) fprintf(stderr, "vnhost: mhit row %d rect=%d,%d %dx%d %s\n", mh[k].i, mh[k].x, mh[k].y, mh[k].w, mh[k].h, list.text[mh[k].i]);
}
void vnhost_jump(const char *nm) { snprintf(vnh_jump, sizeof vnh_jump, "%s", nm); }     /* host script `jump LABEL`: next input frame */
void vnhost_print(const char *nm) {         /* host script `print a.b.c`: a store variable / object attribute path */
	char b[160]; snprintf(b, sizeof b, "%s", nm); char *dot = strchr(b, '.'); if (dot) *dot = 0;
	int vi = var_by_name(b); if (vi < 0 && dot) { *dot = '.'; vi = var_by_name(b); dot = NULL; }
	if (vi < 0) { fprintf(stderr, "vnhost: print: no variable %s\n", nm); return; }
	int v = vars[vi], f = var_str[vi];
	while (dot) {
		char *a = dot + 1, *nx = strchr(a, '.'); if (nx) *nx = 0;
		int ix = -1; char *br = strchr(a, '['); if (br) { ix = atoi(br + 1); *br = 0; }
		if (*a) { int sid = sx_find(a), rf = 0; v = sid >= 0 ? get_attr(v, f, sid, &rf) : 0; f = rf; }
		if (ix >= 0 && f == VT_LIST && ix < H(v)->cnt) { int k = ix; f = H(v)->f[k]; v = H(v)->v[k]; }
		dot = nx;
	}
	char o[600]; v_repr(v, f, o, sizeof o, 1);
	if (f == VT_LIST || f == VT_DICT) { HObj *l = H(v); fprintf(stderr, "vnhost: %s = %s (%d items)\n", nm, o, l->cnt); }
	else fprintf(stderr, "vnhost: %s = %s\n", nm, o);
}
void vnhost_set(const char *nm, const char *val) {
	int v = var_by_name(nm);
	if (v < 0) { fprintf(stderr, "vnhost: set: no variable %s\n", nm); return; }
	const char *p = val;
	if (*p == '[') {
		int h = h_new(VT_LIST, -1, 4); p++;
		while (*p && *p != ']') { while (*p == ' ' || *p == ',') p++; if (*p == '\'' || *p == '"') h_push(h, vnh_str(&p), VT_STR); else if (*p && *p != ']') p++; }
		vars[v] = h; var_str[v] = VT_LIST;
	} else if (*p == '\'' || *p == '"') { vars[v] = vnh_str(&p); var_str[v] = VT_STR; }
	else if (!strcmp(p, "True") || !strcmp(p, "False") || !strcmp(p, "None")) { vars[v] = p[0] == 'T'; var_str[v] = VT_INT; }
	else if (strchr(p, '.')) { union { float f; int i; } u; u.f = strtof(p, NULL); vars[v] = u.i; var_str[v] = VT_FLT; }
	else { vars[v] = atoi(p); var_str[v] = VT_INT; }
}
#endif
void var_list_reset(int var) {     /* back to its default value: a new list / dict */
	int k = var_init[var];
	if (k < 0 || k >= nlinit) return;
	int id = h_new(linit_kind[k], -1, linit_n[k]);
	for (int i = 0; i < linit_n[k]; i++) h_push(id, linit_v[k][i], linit_f[k][i]);
	vars[var] = id; var_str[var] = linit_kind[k];
}
static int eval_core(int e, int *st, int *sf, int *pn);
static int eval(int e) {         /* the stack is a GC root while it runs (method calls inside may collect) */
	int st[ES_MAX], sf[ES_MAX], n = 0, r;
	expr_id = 0; expr_str = 0;
	if (es_depth < 48) { es_v[es_depth] = st; es_f[es_depth] = sf; es_n[es_depth] = &n; }
	es_depth++;
	r = eval_core(e, st, sf, &n);
	es_depth--;
	return r;
}
static int eval_core(int e, int *st, int *sf, int *pn) {
#define n (*pn)
	for (;;) {
		int op = exprs[e++];
		fc.ops++;
		switch (op) {
		case E_END: expr_str = n ? sf[n - 1] : 0; expr_id = n ? st[n - 1] : 0;
			if (n && sf[n - 1] != 0 && sf[n - 1] != 1 && sf[n - 1] != 4) return truth(st[n - 1], sf[n - 1]);   /* a list is true when not empty, an object always */
			return n ? st[n - 1] : 0;
		case E_NONE: if (n < ES_MAX) { sf[n] = VT_NONE; st[n++] = 0; } break;
		case E_INT: case E_STR: case E_FLT: if (n < ES_MAX) { sf[n] = op == E_STR ? 1 : op == E_FLT ? 4 : 0; st[n++] = exprs[e]; } e++; break;
		case E_VAR: if (n < ES_MAX) { int v = exprs[e]; sf[n] = v < nvar ? var_str[v] : 0; st[n++] = v < nvar ? vars[v] : 0; } e++; break;
		case E_NOT: if (n) { st[n - 1] = !truth(st[n - 1], sf[n - 1]); sf[n - 1] = 0; } break;
		case E_NEG: if (n) { if (sf[n - 1] == 4) st[n - 1] ^= (int)0x80000000; else { st[n - 1] = -st[n - 1]; sf[n - 1] = 0; } } break;
		case E_TIME: if (n < ES_MAX) { sf[n] = 0; st[n++] = (int)(sceKernelGetSystemTimeWide() / 1000000); } break;
		case E_SHUFFLE: if (n && sf[n - 1] == 2 && h_ok(st[n - 1], 2)) { HObj *l = H(st[n - 1]);
			for (int i = l->cnt - 1; i > 0; i--) { int j = (int)((unsigned)rand() % (unsigned)(i + 1)), tv = l->v[i]; unsigned char tf = l->f[i]; l->v[i] = l->v[j]; l->f[i] = l->f[j]; l->v[j] = tv; l->f[j] = tf; }
			expr_id = st[n - 1]; } break;
		case E_PICK: if (n && sf[n - 1] == 2) { HObj *l = H(st[n - 1]);
			if (l->cnt) { int j = (int)((unsigned)rand() % (unsigned)l->cnt); st[n - 1] = l->v[j]; sf[n - 1] = l->f[j]; } else { st[n - 1] = 0; sf[n - 1] = 0; } } break;
		case E_SCRSHOWN: if (n < ES_MAX) { int nm = exprs[e++]; sf[n] = 0; st[n++] = scr_shown_name(nm); } else e++; break;
		case E_PLAYING: if (n < ES_MAX) { int ch = exprs[e++]; sf[n] = 0; st[n++] = vn_stream_playing(ch == 2 ? VN_VOICE : VN_MUSIC) ? 1 : 0; } else e++; break;
		case E_RAND: if (n >= 2) { int b = vi(st[n - 1], sf[n - 1]), a = vi(st[n - 2], sf[n - 2]); n--; unsigned span = (unsigned)b - (unsigned)a + 1; st[n - 1] = b >= a ? a + (int)(span ? (unsigned)rand() % span : (unsigned)rand()) : a; sf[n - 1] = 0; } break;
		case E_CHOICE: { int k = exprs[e++]; if (k > 0 && n >= k) { int pick = n - k + (int)((unsigned)rand() % (unsigned)k); st[n - k] = st[pick]; sf[n - k] = sf[pick]; n -= k - 1; } break; }
		case E_LIST: case E_DICT: {
			int k = exprs[e++], cnt = op == E_DICT ? k * 2 : k; if (n < cnt) return 0;
			int id = h_new(op == E_DICT ? 3 : 2, -1, cnt);       /* the items stay on the (rooted) stack meanwhile */
			for (int i = 0; i < cnt; i++) h_push(id, st[n - cnt + i], sf[n - cnt + i]);
			n -= cnt; st[n] = id; sf[n] = op == E_DICT ? 3 : 2; n++; break; }
		case E_IN: {
			if (n < 2) return 0;
			int c = st[--n], cf = sf[n], a = st[n - 1], af = sf[n - 1], r = 0;
			if (cf == 2 || cf == 3) r = h_find(c, cf, a, af) >= 0;
			else if (cf == 5) r = h_ok(c, 5) && af == 1 && attr_find(c, a) >= 0;
			else if (cf == 1 && af == 1) r = strstr(str[c < nstr && c >= 0 ? c : nstr], str[a < nstr && a >= 0 ? a : nstr]) != NULL;
			st[n - 1] = r; sf[n - 1] = 0; break; }
		case E_LEN:
			if (n) { int c = st[n - 1], cf = sf[n - 1]; st[n - 1] = cf == 2 || cf == 3 ? H(c)->cnt / (cf == 3 ? 2 : 1) : cf == 1 ? (int)strlen(str[c < nstr && c >= 0 ? c : nstr]) : 0; sf[n - 1] = 0; }
			break;
		case E_INDEX: {
			if (n < 2) return 0;
			int k = st[--n], kf = sf[n], c = st[n - 1], cf = sf[n - 1], v = 0, f = 0;
			if (cf == VT_OBJ) {                /* obj[k] -> obj.__getitem__(k) (menu entries are tuples in Ren'Py) */
				static int gsid = -2; if (gsid == -2) gsid = sx_find("__getitem__");
				int kind = 0, m = gsid >= 0 && h_ok(c, VT_OBJ) ? find_method(H(c)->cls, gsid, &kind) : -1;
				if (m >= 0) { int av[2] = { c, k }; unsigned char af[2] = { VT_OBJ, (unsigned char)kf }; n++; int rf = 0, r = call_sub(m, av, af, 2, &rf); n--; st[n - 1] = r; sf[n - 1] = rf; break; }
			}
			if (kf == 4 && cf == 2) { k = vi(k, 4); kf = 0; }
			if (cf == 2) { HObj *l = H(c); if (k < 0) k += l->cnt; if (k >= 0 && k < l->cnt) { v = l->v[k]; f = l->f[k]; } }
			else if (cf == 3) { int i = h_find(c, 3, k, kf); if (i >= 0) { v = H(c)->v[i + 1]; f = H(c)->f[i + 1]; } }
			else if (cf == 1) { const char *t = S_(c); int l = strlen(t); if (k < 0) k += l; if (k >= 0 && k < l) { n++; v = rs_new(t + k, 1); n--; f = 1; } }
			st[n - 1] = v; sf[n - 1] = f; break; }
		case E_APPEND: case E_ADD: case E_REMOVE: case E_SETITEM: case E_CLEAR: {
			int need = op == E_SETITEM ? 3 : op == E_CLEAR ? 1 : 2; if (n < need) return 0;
			int base = n - need, c = st[base], cf = sf[base];
			if (cf != 2 && cf != 3) { cf = op == E_SETITEM && sf[base + 1] == 1 ? 3 : 2; c = h_new(cf, -1, 4); st[base] = c; sf[base] = cf; }   /* None -> a new list */
			if (!h_ok(c, cf)) { n = base + 1; break; }
			int w = cf == 3 ? 2 : 1;
			if (op == E_CLEAR) hp[c].cnt = 0;
			else if (op == E_APPEND) h_push(c, st[base + 1], sf[base + 1]);
			else if (op == E_ADD) { if (h_find(c, cf, st[base + 1], sf[base + 1]) < 0) h_push(c, st[base + 1], sf[base + 1]); }
			else if (op == E_REMOVE) {
				int i = h_find(c, cf, st[base + 1], sf[base + 1]); HObj *l = &hp[c];
				if (i >= 0) { memmove(&l->v[i], &l->v[i + w], (l->cnt - i - w) * 4); memmove(&l->f[i], &l->f[i + w], l->cnt - i - w); l->cnt -= w; }
			} else {
				if (cf == 3) { int i = h_find(c, 3, st[base + 1], sf[base + 1]); if (i >= 0) { hp[c].v[i + 1] = st[base + 2]; hp[c].f[i + 1] = sf[base + 2]; } else { h_push(c, st[base + 1], sf[base + 1]); h_push(c, st[base + 2], sf[base + 2]); } }
				else { HObj *l = &hp[c]; int k = vi(st[base + 1], sf[base + 1]); if (k < 0) k += l->cnt; if (k >= 0 && k < l->cnt) { l->v[k] = st[base + 2]; l->f[k] = sf[base + 2]; } }
			}
			n = base + 1; break; }
		case E_BIN: {
			int k = exprs[e++]; if (n < 2) return 0;
			int b = st[--n], a = st[n - 1], r = 0;
			if (k == 12 || k == 13) {          /* and / or: the deciding operand (Python) */
				int ta = truth(a, sf[n - 1]);
				if ((k == 12) == (ta != 0)) { st[n - 1] = b; sf[n - 1] = sf[n]; }
				break;
			}
			if ((sf[n - 1] == VT_OBJ || sf[n] == VT_OBJ) && py_dunder(k, st, sf, &n)) break;     /* a + b -> a.__add__(b) (datetime, ...) */
			if (k == 6 || k == 7) { r = v_eq(a, sf[n - 1], b, sf[n], 0); st[n - 1] = k == 6 ? r : !r; sf[n - 1] = 0; break; }
			if ((sf[n] == 4 || sf[n - 1] == 4)) {          /* float arithmetic / comparison */
				float x = vf(a, sf[n - 1]), y = vf(b, sf[n]), z = 0; int isf = 1;
				switch (k) {
				case 1: z = x + y; break; case 2: z = x - y; break; case 3: z = x * y; break; case 4: z = y != 0 ? x / y : 0; break;
				case 14: z = y != 0 ? floorf(x / y) : 0; break; case 5: z = y != 0 ? x - floorf(x / y) * y : 0; break;
				case 15: z = x < y ? x : y; break; case 16: z = x > y ? x : y; break;
				default: isf = 0; r = k == 8 ? x < y : k == 9 ? x <= y : k == 10 ? x > y : k == 11 ? x >= y : 0;
				}
				if (isf) { st[n - 1] = fv(z); sf[n - 1] = 4; break; }
				st[n - 1] = r; sf[n - 1] = 0; break;
			}
			if (k == 1 && sf[n] == 2 && sf[n - 1] == 2) {        /* list + list: a new list */
				n++; int id = h_new(2, -1, H(a)->cnt + H(b)->cnt); n--;      /* b stays rooted while allocating */
				for (int i = 0; i < H(a)->cnt; i++) h_push(id, H(a)->v[i], H(a)->f[i]);
				for (int i = 0; i < H(b)->cnt; i++) h_push(id, H(b)->v[i], H(b)->f[i]);
				st[n - 1] = id; sf[n - 1] = 2; break;
			}
			if (sf[n - 1] == 1 && (sf[n] == 1 && k == 1)) {          /* run-time strings: a + b */
				n++; SB sb = { 0 }; sb_put(&sb, S_(a), -1); sb_put(&sb, S_(b), -1); int r2 = sb_done(&sb); n--;
				st[n - 1] = r2; sf[n - 1] = 1; break;
			}
			if (k == 3 && ((sf[n - 1] == 1 && sf[n] == 0) || (sf[n - 1] == 0 && sf[n] == 1))) {     /* "ab" * 3 */
				int s0 = sf[n - 1] == 1 ? a : b, c0 = sf[n - 1] == 1 ? b : a; n++; SB sb = { 0 };
				for (int i = 0; i < c0 && i < 4096; i++) sb_put(&sb, S_(s0), -1);
				int r2 = sb_done(&sb); n--; st[n - 1] = r2; sf[n - 1] = 1; break;
			}
			if (k == 5 && sf[n - 1] == 1) { n++; int r2 = str_percent(a, b, sf[n - 1]); n--; st[n - 1] = r2; sf[n - 1] = 1; break; }   /* "fmt" % args */
			if (sf[n] == 1 && sf[n - 1] == 1 && k >= 8 && k <= 11) { int c = strcmp(str[a >= 0 && a < nstr ? a : nstr], str[b >= 0 && b < nstr ? b : nstr]); r = k == 8 ? c < 0 : k == 9 ? c <= 0 : k == 10 ? c > 0 : c >= 0; st[n - 1] = r; sf[n - 1] = 0; break; }
			switch (k) {
			case 1: r = a + b; break; case 2: r = a - b; break; case 3: r = a * b; break; case 4: case 14: r = b ? a / b - ((a % b) && ((a < 0) != (b < 0))) : 0; break;     /* Python floors (2.x int division) */
			case 5: r = b ? a % b + (((a % b) && ((a < 0) != (b < 0))) ? b : 0) : 0; break; case 8: r = a < b; break;
			case 9: r = a <= b; break; case 10: r = a > b; break; case 11: r = a >= b; break;
			case 15: r = a < b ? a : b; break; case 16: r = a > b ? a : b; break;      /* min / max */
			case 17: r = a & b; break; case 18: r = a | b; break; case 19: r = a ^ b; break;     /* & | ^ (ints / bools) */
			}
			st[n - 1] = r; sf[n - 1] = 0; break; }
		default:
			e = py_op(op, e, st, sf, pn);
			if (e < 0) return 0;
			break;
		}
	}
#undef n
}
static int eval_v(int e, int *f) { eval(e); *f = expr_str; return expr_id; }    /* the value itself (lists: the handle) */
static int eval_cond(int e) { int r = eval(e); return expr_str == VT_STR ? truth(expr_id, VT_STR) : r; }   /* `if s:` - a string is true when not empty */

/* Ren'Py's substitution of a run-time string shown by a screen text: [[ -> [, [name], [a.b.c] (store variables and
   object attributes by name), conversion flags !u !l !c (others ignored); what does not resolve stays as written */
static void rt_subst(const char *val, char *out, int len) {
	int o = 0;
	while (*val && o < len - 1) {
		if (val[0] == '[' && val[1] == '[') { out[o++] = '['; val += 2; continue; }
		if (val[0] == '[') {
			const char *q = strchr(val + 1, ']'); char nm[96]; int l = q ? (int)(q - val - 1) : -1;
			if (q && l > 0 && l < (int)sizeof nm) {
				memcpy(nm, val + 1, l); nm[l] = 0;
				char flag = 0, *bang = strchr(nm, '!'); if (bang) { flag = bang[1]; *bang = 0; }
				char *dot = strchr(nm, '.'); if (dot) *dot = 0;
				int vi2 = var_by_name(nm), v = 0, f = 0, ok = vi2 >= 0;
				if (ok) { v = vars[vi2]; f = var_str[vi2]; }
				if (!ok && dot) { *dot = '.'; vi2 = var_by_name(nm); ok = vi2 >= 0; if (ok) { v = vars[vi2]; f = var_str[vi2]; } dot = NULL; }   /* a dotted store name */
				while (ok && dot) {
					char *a = dot + 1, *nx = strchr(a, '.'); if (nx) *nx = 0;
					int sid = sx_find(a); if (sid < 0 || (f != VT_OBJ && f != VT_CLS)) { ok = 0; break; }
					int rf; v = get_attr(v, f, sid, &rf); f = rf; dot = nx;
				}
				if (ok) {
					char t[512]; const char *p = t;
					if (f == VT_STR) p = str[v >= 0 && v < nstr ? v : nstr]; else v_str(v, f, t, sizeof t);
					for (; *p && o < len - 1; p++) {
						char c = *p;
						if (flag == 'u' || (flag == 'c' && p == t)) c = (char)toupper((unsigned char)c); else if (flag == 'l') c = (char)tolower((unsigned char)c);
						out[o++] = c;
					}
					if (flag == 'c' && f == VT_STR && o > 0) { }
					val = q + 1; continue;
				}
			}
		}
		out[o++] = *val++;
	}
	out[o] = 0;
}

/* a Ren'Py text tag found at run time (inside an interpolated value): {b} {i} {u} {s} {color=#rgb[a]} and their
 * closers become the converter's markup (convert.text_clean), other tags are dropped */
static int tag_markup(const char *t, int n, char *out, int o, int len) {
	int cl = n > 0 && t[0] == '/'; if (cl) { t++; n--; }
	if (n == 1 && strchr("bius", t[0])) { if (o < len - 2) { out[o++] = MK; out[o++] = cl ? (char)toupper((unsigned char)t[0]) : t[0]; } return o; }
	if (n >= 5 && !strncmp(t, "color", 5)) {
		if (cl) { if (o < len - 2) { out[o++] = MK; out[o++] = 'C'; } return o; }
		const char *h = t + 6; int hn = n - 6; char hx[9];
		if (n < 7 || t[5] != '=' || *h != '#') return o;
		h++; hn--;
		if (hn == 3 || hn == 4) { for (int i = 0; i < 4; i++) hx[2 * i] = hx[2 * i + 1] = i < hn ? h[i] : 'f'; }
		else if (hn == 6 || hn == 8) { for (int i = 0; i < 8; i++) hx[i] = i < hn ? h[i] : 'f'; }
		else return o;
		if (o < len - 12) { out[o++] = MK; out[o++] = 'c'; memcpy(out + o, hx, 8); o += 8; out[o++] = ';'; }
	}
	return o;
}
/* text with \x01<var>\x02 interpolations expanded */
static void expand(const char *src, char *out, int len) {
	int o = 0;
	while (*src && o < len - 1) {
		if (*src == 1) {
			int sub = src[1] == 's', quote = src[1] == 'q', isx = src[1] == 'e' || sub, v = atoi(src + 1 + (isx || quote));   /* \x01q<var>\x02: [var!q], tags shown raw */     /* \x01<var>\x02, \x01e<expression>\x02, \x01s<expression>\x02 (substituted) */
			while (*src && *src != 2) src++;
			if (*src) src++;
			char num[160]; const char *val = num;
			if (isx) { int r = v >= 0 && v < nexpr ? eval(v) : 0; if (expr_str == 1) val = str[expr_id >= 0 && expr_id < nstr ? expr_id : nstr]; else if (expr_str == 4) snprintf(num, sizeof num, "%g", vf(r, 4)); else if (expr_str) v_repr(expr_id, expr_str, num, sizeof num, 0); else snprintf(num, sizeof num, "%d", r); }
			else if (v >= 0 && v < nvar && var_str[v] == 4) snprintf(num, sizeof num, "%g", vf(vars[v], 4));
			else if (v >= 0 && v < nvar && var_str[v] == 1) val = str[vars[v] >= 0 && vars[v] < nstr ? vars[v] : nstr];
			else if (v >= 0 && v < nvar && var_str[v]) v_repr(vars[v], var_str[v], num, sizeof num, 0);
			else snprintf(num, sizeof num, "%d", v >= 0 && v < nvar ? vars[v] : 0);
			static char sb[1024];
			if (sub && strchr(val, '[')) { rt_subst(val, sb, sizeof sb); val = sb; }
			while (*val && o < len - 1) {       /* text tags inside a value: style tags -> markup, the rest ({w=0.5}) dropped; {{ is a brace */
				if (quote) { out[o++] = *val++; continue; }
				if (val[0] == '{' && val[1] == '{') { out[o++] = '{'; val += 2; continue; }
				if (val[0] == '{') { const char *q = strchr(val, '}'); if (q) {
					if (!strncmp(val, "{image=", 7)) { if (o < len - 5) o += inline_img_utf8(val, q, out + o); }   /* {image=NAME}: its picture */
					else o = tag_markup(val + 1, (int)(q - val - 1), out, o, len);                             /* style tags -> markup */
					val = q + 1; continue; } }
				out[o++] = *val++;
			}
		} else out[o++] = *src++;
	}
	out[o] = 0;
}
static const char *xs(int sid) { static char b[4][256]; static int k; k = (k + 1) & 3; expand(str[sid >= 0 && sid < nstr ? sid : nstr], b[k], 256); return b[k]; }

static void build_menu(int at);
static void scr_end_transient(void);
static void set_state(int s) { if (s == ST_RUN && state != ST_RUN && state != ST_TITLE) { scr_end_transient(); say_keep = 0; }    /* an interaction ended: transient screens (and a kept say box) go */
	state = s; state_since = now_ms(); if (s == ST_MENU && code[interact_pc] == OP_MENU) build_menu(interact_pc);
	if ((debug_flags & 0x80000) && (s == ST_SAY || s == ST_MENU || s == ST_PAUSE || s == ST_TRANS || s == ST_SCREEN || s == ST_INPUT || s == ST_MOVIE || s == ST_TITLE || s == ST_END))
		lr_printf("step", "st=%d pc=%d n=%d", s, interact_pc, s == ST_MENU ? list.n : 0); }   /* debug: every interaction start (step-synced parity rig maps pc -> file:line) */
static void interaction(void) { if (nshown) memcpy(prev, shown, nshown * sizeof *shown); nprev = nshown; }
/* debug 0x80000: past a {w}/{p} hold the say goes on in the same state, where Ren'Py starts a new interaction */
static void step_note(void) { if (debug_flags & 0x80000) lr_printf("step", "st=%d pc=%d n=0", ST_SAY, interact_pc); }

/* ---- audio glue */
#include "audio_items.c"
static void apply_volumes(void) { vn_audio_volumes(prefs.music, prefs.sfx, prefs.voice); }
static void stream_files(int stream, int kind, const int *f, int n, int fi, int fo, int loop) {
	if ((debug_flags & 16) && stream == VN_VOICE) return;     /* debug: no voice */
	if ((debug_flags & 32) && stream == VN_MUSIC) return;     /* debug: no music */
	if (debug_flags & 128) for (int i = 0; i < n; i++) lr_printf("audioreq", "stream=%d kind=%d %s", stream, kind, aud_name(f[i]));
	static char paths[16][200]; const char *pp[16]; int k = 0;
	for (int i = 0; i < n && k < 16; i++) if (aud_ok(f[i])) { aud_path(f[i], paths[k], 200); pp[k] = paths[k]; k++; }
	if (stream == VN_VOICE && kind != VN_STOP && mem_low()) { lr_tty_line("low memory: voice line skipped", NULL); return; }
	if (stream == VN_VOICE) { static unsigned nv; if (nv++ < 6) lr_printf("voicereq", "kind=%d n=%d k=%d %s", kind, n, k, k ? pp[0] : "-"); }
	vn_stream_request(stream, k ? kind : VN_STOP, pp, k, fi, fo, loop);
}
static void music_do(const MusicReq *r) {
	if (r->kind == VN_STOP) cur_music.valid = 0;
	else if (r->kind == VN_PLAY || !cur_music.valid) { cur_music = *r; cur_music.kind = VN_PLAY; }
	else {   /* queue: what plays after the current track */
		cur_music.n = 0;
		for (int i = 0; i < r->n; i++) cur_music.files[cur_music.n++] = r->files[i];
		cur_music.loop = r->loop;
	}
	stream_files(VN_MUSIC, r->kind, r->files, r->n, r->fi, r->fo, r->loop);
}
static void music_request(int kind, const int *f, int n, int fi, int fo, int loop) {
	MusicReq r; memset(&r, 0, sizeof r);
	r.valid = 1; r.kind = kind; r.n = n > 16 ? 16 : n; memcpy(r.files, f, r.n * 4); r.fi = fi; r.fo = fo; r.loop = loop; r.t = now_ms();
	if (skipping) {          /* coalesce while skipping: only the last change is played (when skip stops / settles) */
		if (kind == VN_QUEUE && pend_music.valid && pend_music.kind != VN_STOP) { r.kind = VN_PLAY; }
		pend_music = r; return;
	}
	pend_music.valid = 0;
	music_do(&r);
}
static void music_pending_tick(void) {
	if (pend_music.valid && (!skipping || now_ms() - pend_music.t > 1500)) {
		pend_music.fo = pend_music.fo < 300 ? pend_music.fo : 300;
		pend_music.valid = 0; music_do(&pend_music);
	}
}

/* ---- say */
/* typing: say_seg = where the current run of typing began (line start, after a {w}, a page turn or {fast}),
 * say_start = when. say_lim() walks from say_seg spending the elapsed time at the current speed ({cps} tags) and
 * stops at a {w} marker (say_hold). Skipping shows everything and ignores waits. */
static const char *say_seg, *say_hold, *say_hold_seen; static unsigned say_hold_since; static int say_hold_ms;
static const char *say_lim(void) {
	say_hold = NULL;
	if (skipping) return say_buf + strlen(say_buf);
	int cps = say_cps_over ? say_cps_over : text_cps(), mult = 100;
	for (const char *q = say_buf; q < say_seg && *q;) {
		if (*q != MK) { q++; continue; }
		if (q[1] == 'p') cps = atoi(q + 2); else if (q[1] == 'q') mult = atoi(q + 2); else if (q[1] == 'P') { cps = text_cps(); mult = 100; }
		q = mk_step(q, NULL);
	}
	unsigned long long budget = (unsigned long long)(now_ms() - say_start) * 1000;
	const char *p = say_seg;
	while (*p) {
		if (*p == MK) {
			if (p[1] == 'w') { say_hold = p; say_hold_ms = atoi(p + 2); return p; }
			if (p[1] == 'p') cps = atoi(p + 2); else if (p[1] == 'q') mult = atoi(p + 2); else if (p[1] == 'P') { cps = prefs.cps; mult = 100; }
			p = mk_step(p, NULL); continue;
		}
		if (cps > 0) {
			unsigned cost = 100000000u / ((unsigned)cps * (unsigned)(mult > 0 ? mult : 100));
			if (budget < cost) return p;
			budget -= cost;
		}
		utf8(&p);
	}
	return p;
}
static const char *page_end(void) { int last = (say_page + 1) * say_ps; if (last > nlines) last = nlines; return last > 0 ? le[last - 1] : say_buf; }
/* pages share the lines evenly (5 lines in a 4-line box: 3 + 2, not 4 + a lone line). Text the game places freely
 * (what_style with its own position, e.g. STP's Princess) is not in the dialogue box: like Ren'Py it shows all at
 * once and grows downward (the on-screen guard slides it up); pages only when it is taller than the screen */
static int say_scr(int c);
static void say_paginate(void) {
	const SayRow *r = say_row(say_char);
	if (say_scr(say_char) >= 0 || (say_char >= 0 && say_char < nchar && chars[say_char].nvl && nvl_scr >= 0)) {
		say_ps = nlines > 0 ? nlines : 1;     /* a game screen shows the line (Character(screen=), its nvl screen): it shows it
		                                       * whole, like Ren'Py - no box pages (a page turn retyped the text and took a Cross) */
		return;
	}
	if (r && r->y != -99999) {
		int lh = fonts[say_font_cur].lineh, fit = lh > 0 ? (SCR_H - 4) / lh : 1; if (fit < 1) fit = 1;
		int pages = (nlines + fit - 1) / fit; say_ps = pages > 1 ? (nlines + pages - 1) / pages : (nlines > 0 ? nlines : 1);
		return;
	}
	int pages = (nlines + box_page_lines - 1) / box_page_lines; say_ps = pages > 1 ? (nlines + pages - 1) / pages : box_page_lines;
}
static void scr_input_cancelled(int obj); static int scr_find(int id); static void scr_show(int id, int call, const int *pv, int np); static int scr_show_transient;
static int say_scr(int c) { return c >= 0 && c < ncscr && cscr[c][0] >= 0 ? cscr[c][0] : -1; }
static void start_say(int c, int text) {
	say_char = c; say_text = text; say_page = 0; say_start = now_ms(); say_keep = 0;
	expand(str[text], say_buf, sizeof say_buf);
	{ SayCol k = say_col(c, 0); int nv = c >= 0 && c < nchar && chars[c].nvl; say_font_cur = k.font; nlines = wrap(nv ? FD : k.font, say_buf, nv ? SCR_W - 48 : k.w, ls, le); }
	say_paginate();
	say_seg = say_buf; say_hold_seen = NULL;
	for (const char *q = say_buf; *q;) { if (*q == MK) { if (q[1] == 'f') say_seg = q + 2; q = mk_step(q, NULL); } else q++; }   /* {fast} */
	hist[hist_head].c = c; hist[hist_head].text = text; hist_head = (hist_head + 1) % HIST; if (nhist < HIST) nhist++;
	say_cps_over = 0;
	set_state(ST_SAY);
	if (c >= 0 && c < nchar && chars[c].nvl && nvl_scr >= 0 && nvl_dvar >= 0 && nvl_dvar < nvar) {    /* the game's nvl screen */
		gc_lock++;
		int l = h_new(VT_LIST, -1, nvl_n);
		for (int i = 0; i < nvl_n; i++) {
			int ok = nvl_c[i] >= 0 && nvl_c[i] < nchar, e = h_new(VT_LIST, -1, 3), w = ok ? chars[nvl_c[i]].name : -1;
			unsigned wc = ok ? chars[nvl_c[i]].color : 0xFFFFFFFFu;      /* [who, what, who colour (None = the style's)] */
			h_push(e, w >= 0 ? w : 0, w >= 0 ? VT_STR : VT_NONE); h_push(e, nvl_t[i], VT_STR);
			h_push(e, (int)wc, wc != 0xFFFFFFFFu ? VT_INT : VT_NONE); h_push(l, e, VT_LIST);
		}
		vars[nvl_dvar] = l; var_str[nvl_dvar] = VT_LIST; gc_lock--;
		scr_show_transient = 1; scr_show(nvl_scr, 0, NULL, 0);
	}
	if (say_scr(c) >= 0) {        /* Character(screen=X): X shows the line (transient: gone when the say ends) */
		int pv[6] = { cscr[c][1], chars[c].name >= 0 ? chars[c].name : 0, chars[c].name >= 0 ? VT_STR : VT_NONE, cscr[c][2], text, 1 };
		scr_show_transient = 1; scr_show(cscr[c][0], 0, pv, 2);
	}
}
static int say_has(char cmd) { for (const char *q = say_buf; *q;) { if (*q == MK) { if (q[1] == cmd) return 1; q = mk_step(q, NULL); } else q++; } return 0; }

static void start_trans(int kind, int d1, int d2, int d3);
static void build_menu(int at) {
	int n = code[at + 3]; const int *it = &code[at + 4];
	list.n = 0; list.sel = 0; list.top = -1; choice_first = 0;
	for (int i = 0; i < n && list.n < 16; i++) {
		if (it[i * 3 + 1] >= 0 && !eval(it[i * 3 + 1])) continue;
		int sid = it[i * 3]; const char *src = str[sid >= 0 && sid < nstr ? sid : nstr];
		expand(src, list.buf[list.n], LISTBUF);       /* the full text: never cut (a 96-byte copy cut long options) */
		if (strlen(list.buf[list.n]) + 1 >= LISTBUF) { static int w; if (w++ < 4) lr_printf("warn", "choice text longer than %d bytes cut: %.40s", LISTBUF, src); }
		list.text[list.n] = list.buf[list.n]; list.val[list.n] = it[i * 3 + 2]; list.n++;
	}
	menu_caption_char = code[at + 1]; menu_caption = code[at + 2]; menu_cap_dyn[0] = 0;
	if (menu_caption_char <= -2) {            /* extend "...": Ren'Py re-shows whoever spoke last, wherever that was */
		int stat = -3 - menu_caption_char;    /* the textually preceding speaker: fallback when nothing was said yet */
		menu_caption_char = stat;
		if (say_text >= 0 && menu_caption >= 0 && menu_caption < nstr) {
			const char *raw = str[menu_caption], *ext = NULL;
			for (const char *q = raw; *q; q++) if (*q == MK && q[1] == 'f') ext = q + 2;     /* the converter's join point */
			expand(str[say_text], menu_cap_dyn, sizeof menu_cap_dyn);
			if (ext && *ext) { size_t l = strlen(menu_cap_dyn); if (l + 3 < sizeof menu_cap_dyn) { menu_cap_dyn[l] = MK; menu_cap_dyn[l + 1] = 'f'; expand(ext, menu_cap_dyn + l + 2, sizeof menu_cap_dyn - l - 2); } }
			menu_caption_char = say_char;
			if (!menu_cap_dyn[0]) { menu_cap_dyn[0] = ' '; menu_cap_dyn[1] = 0; }
		}
	}
}
static const char *menu_cap_text(void) {    /* the caption shown with the menu (whole: no 256-byte xs() buffer) */
	static char b[2048];
	if (menu_cap_dyn[0]) return menu_cap_dyn;
	expand(str[menu_caption >= 0 && menu_caption < nstr ? menu_caption : nstr], b, sizeof b); return b;
}

/* ---- renpy.input: on-screen keyboard. INPUT var slot prompt default maxlen; d-pad + Cross types, Circle/Square
 * delete, Triangle = space, Start = done. The text goes into the slot string; saves carry the slot strings.
 * Screen `input value X` fields use the same keyboard (in_scr): Start / OK -> X.set_text(text), X.enter(). */
#define KB_ROWS 6
static char in_buf[304]; static int in_len, in_max, in_var, in_slot, in_prompt, in_row, in_col;
static int in_scr, in_obj, in_back, in_allow = -1, in_excl = -1;
static const char *KB[KB_ROWS] = { "ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "abcdefghijklm", "nopqrstuvwxyz", "0123456789.-'", "_!?,:;@#&()/+" };
static int in_ok_char(char ch) {
	if (in_allow >= 0 && !strchr(S_(in_allow), ch)) return 0;
	if (in_excl >= 0 && strchr(S_(in_excl), ch)) return 0;
	return 1;
}
static void input_begin(const int *c) {
	in_scr = 0; in_allow = in_excl = -1;
	in_var = c[1]; in_slot = c[2]; in_prompt = c[3]; in_max = c[5] < 1 ? 1 : c[5] > 60 ? 60 : c[5];
	snprintf(in_buf, sizeof in_buf, "%s", xs(c[4])); in_len = strlen(in_buf); if (in_len > in_max) in_buf[in_len = in_max] = 0;
	in_row = 0; in_col = 0;
}
static int py_mcall(int obj, int objf, const char *name, int *cache, const int *av, const unsigned char *af, int na, int *rf);
static void input_begin_screen(int obj, const char *text, int maxlen, int allow, int excl) {
	in_scr = 1; in_obj = obj; in_back = state; in_allow = allow; in_excl = excl; in_prompt = -1;
	in_max = maxlen < 1 ? 60 : maxlen > (int)sizeof in_buf - 1 ? (int)sizeof in_buf - 1 : maxlen;
	snprintf(in_buf, sizeof in_buf, "%s", text); in_len = strlen(in_buf); if (in_len > in_max) in_buf[in_len = in_max] = 0;
	in_row = 0; in_col = 0;
	for (int r = 0; r < KB_ROWS; r++) { const char *q = KB[r]; int c2 = 0; while (q[c2] && !in_ok_char(q[c2])) c2++; if (q[c2]) { in_row = r; in_col = c2; break; } }   /* the cursor on the first key it may type */
	lr_printf("input", "screen field opened (max %d)", in_max);
	set_state(ST_INPUT);
}
static void input_set_text(int obj) {       /* value.set_text(text): Ren'Py calls it on every edit (the screen shows it live) */
	static int c_set = -2; int rf;
	tmp_s[ntmp_s = 0] = 0;
	int sid = rs_new(in_buf, in_len); tmp_s[0] = sid; ntmp_s = 1;
	int a = sid; unsigned char af = 1;
	py_mcall(obj, VT_OBJ, "set_text", &c_set, &a, &af, 1, &rf);
	ntmp_s = 0;
}
static void input_edited(void) {
	if (!in_scr || !in_obj) return;
	tmp_root[ntmp] = in_obj; tmp_rootf[ntmp++] = VT_OBJ;
	int s0 = state; input_set_text(in_obj); state = s0;
	if (ntmp) ntmp--;
}
static void input_done(void) {
	if (in_scr) {          /* screen field: value.set_text(text), then value.enter(); the keyboard closes either way */
		static int c_enter = -2; int rf;
		int obj = in_obj; in_focus = in_focus_f = 0; in_scr = 0;
		tmp_root[ntmp] = obj; tmp_rootf[ntmp++] = VT_OBJ;
		input_set_text(obj);
		set_state(in_back);
		py_mcall(obj, VT_OBJ, "enter", &c_enter, NULL, NULL, 0, &rf);
		if (ntmp) ntmp--;
		scr_flush_deferred();
		lr_printf("input", "%s", in_buf);
		return;
	}
	if (in_slot >= 0 && in_slot < nstr) {
		memcpy(str[in_slot], in_buf, (in_len < 63 ? in_len : 63) + 1); str[in_slot][63] = 0;
		if (in_var >= 0 && in_var < nvar) { vars[in_var] = in_slot; var_str[in_var] = 1; if (is_pers && is_pers[in_var]) pers_dirty = 1; }
	}
	lr_printf("input", "%s", in_buf);
	pc = interact_pc + 6; set_state(ST_RUN);
}
static void input_cancel(void) {   /* screen field, Circle on an empty field: the keyboard closes without submitting (as clicking away in Ren'Py) */
	int obj = in_obj; in_focus = in_focus_f = 0; in_scr = 0;
	tmp_root[ntmp] = obj; tmp_rootf[ntmp++] = VT_OBJ;
	input_set_text(obj); set_state(in_back);
	scr_input_cancelled(obj);
	if (ntmp) ntmp--;
	scr_flush_deferred();
	lr_printf("input", "(cancelled)");
}
static void input_type(char ch) { if (in_len < in_max && in_ok_char(ch)) { in_buf[in_len++] = ch; in_buf[in_len] = 0; input_edited(); } }
static void input_del(void) { if (in_len) { in_buf[--in_len] = 0; input_edited(); } }
static void input_key(void) {
	if (in_row < KB_ROWS) input_type(KB[in_row][in_col]);
	else if (in_col < 4) input_type(' ');
	else if (in_col < 8) input_del();
	else input_done();
}
static int s_focus_rect(float *y, float *h);
/* the on-screen keyboard. Cells follow the menu font (native-size builds: big fonts, big cells; PSP: 26 x 16-18).
 * A screen's own field (in_scr) keeps its screen visible and shows the text there as it is typed (set_text per
 * edit, like Ren'Py): the keyboard is a panel at the bottom or top, away from the field; when it must cover the
 * field it shows the text in its own top row. renpy.input keeps the full panel with its prompt. */
static void draw_input(void) {
	nkbhit = 0;
	int cw = (int)text_w(&fonts[FU], "W", NULL) + 12, ch = fonts[FU].lineh + 4;
	if (cw < 26) cw = 26;
	if (ch < (in_scr ? 16 : 18)) ch = in_scr ? 16 : 18;
	int rowh = fonts[FD].lineh + 6, helph = fonts[FU].lineh + 2, kbh = (KB_ROWS + 1) * (ch + 2) + helph;
	int x0 = (SCR_W - 13 * cw) / 2, fy, y0, show_field = 1;
	if (in_scr) {
		float fyf = 0, fh = 0; int has = s_focus_rect(&fyf, &fh);
		int top = has && fyf + fh / 2 > SCR_H / 2;                   /* the field in the lower half: the panel goes up */
		int ph = kbh + 12;
		int py = top ? 4 : SCR_H - 4 - ph;
		show_field = !has || (fyf < py + ph + rowh + 8 && fyf + fh > py - rowh - 8);
		if (show_field) { ph += rowh + 8; py = top ? 4 : SCR_H - 4 - ph; }
		fill_rect(x0 - 8, py, 13 * cw + 16, ph, 0xE0101010);
		fy = py + 6; y0 = fy + (show_field ? rowh + 8 : 0);
		if (show_field) {
			fill_rect(x0, fy, 13 * cw, rowh, 0xFF303030);
			char shown[72]; int sk = in_len > 60 ? in_len - 60 : 0; snprintf(shown, sizeof shown, "%s%s", in_buf + sk, (now_ms() / 400) & 1 ? "_" : " ");
			draw_text(FD, x0 + 6, fy + 3, shown, NULL, 0xFFFFFFFF, 1);
		}
	} else {
		fill_rect(36, 22, SCR_W - 72, SCR_H - 44, 0xE0101010);
		const char *pr = in_prompt >= 0 ? xs(in_prompt) : ""; const char *a[MAXLINES], *b[MAXLINES];
		int n = wrap(FD, pr, SCR_W - 96, a, b); if (n > 3) n = 3;
		for (int i = 0; i < n; i++) draw_line(FD, 48, 30 + i * fonts[FD].lineh, pr, a[i], b[i], 0xFFFFFFFF, 1);
		fy = 30 + 3 * fonts[FD].lineh + 4;
		fill_rect(48, fy, SCR_W - 96, rowh, 0xFF303030);
		char shown[72]; int sk = in_len > 60 ? in_len - 60 : 0; snprintf(shown, sizeof shown, "%s%s", in_buf + sk, (now_ms() / 400) & 1 ? "_" : " ");
		draw_text(FD, 54, fy + 3, shown, NULL, 0xFFFFFFFF, 1);
		y0 = fy + fonts[FD].lineh + 14;
	}
	for (int r = 0; r <= KB_ROWS; r++) for (int col = 0; col < 13; col++) {
		if (r == KB_ROWS && col != 0 && col != 4 && col != 8) continue;
		int w = r < KB_ROWS ? cw : col == 8 ? 5 * cw : 4 * cw;
		int sel = r == in_row && (r < KB_ROWS ? col == in_col : (in_col < 4 ? 0 : in_col < 8 ? 4 : 8) == col);
		float x = x0 + col * cw, y = y0 + r * (ch + 2);
		int on = r < KB_ROWS ? in_ok_char(KB[r][col]) : col != 0 || in_ok_char(' ');
		fill_rect(x + 1, y, w - 2, ch, sel ? 0xFF4080E0 : on ? 0xFF404040 : 0xFF282828);
		if (nkbhit < 96) { kbhit[nkbhit].x = (short)x; kbhit[nkbhit].y = (short)y; kbhit[nkbhit].w = (short)w; kbhit[nkbhit].h = (short)(ch + 2); kbhit[nkbhit].r = (signed char)r; kbhit[nkbhit].c = (signed char)col; nkbhit++; }
		char t[8]; if (r < KB_ROWS) { t[0] = KB[r][col]; t[1] = 0; } else snprintf(t, sizeof t, "%s", col == 0 ? "Space" : col == 4 ? "Del" : "Enter");
		draw_text(FU, x + (w - text_w(&fonts[FU], t, NULL)) / 2, y + (ch - fonts[FU].lineh) / 2, t, NULL, on ? 0xFFFFFFFF : 0xFF707070, 0);
	}
	draw_text(FU, x0, y0 + (KB_ROWS + 1) * (ch + 2) + 2, in_scr ? (in_len ? "X type  O del  /\\ space  START confirm" : "X type  O cancel  /\\ space  START confirm")
	          : "X type  O del  /\\ space  START confirm", NULL, 0xFFB0B0B0, 0);
}

/* shown again without an at list, as another variant. A transform keeps running, what it sets holds (own_base has the rest). But a Position()
 * (posn) was part of the picture before: the new one's own place holds, what it leaves unset stays; and one without its own stays where the
 * variant before it (old: that one's own place) was */
static int place_of(const Place *pl);
static void own_keep(Shown *s, const OwnP *old) {
	const OwnP *o = own_of(s); if (s->place == -1 ? !old || old == o : !o || !s->posn) return;
	if (o && o->set == 15) { s->place = -1; return; }
	Place pl = { SCR_W / 2, 500, SCR_H - 1, 1000, 1000, 1000 };
	int fi = ent_file(tags[s->tag].e[s->attr[0]].file); float ow = fi >= 0 && files[fi].ow ? files[fi].ow : 1, oh = fi >= 0 && files[fi].oh ? files[fi].oh : 1;
	if (s->place >= 0 && s->place < nplace) pl = places[s->place];
	else if (s->place < -1) {
		AtlState as; atl_base_cur = atl_base_of(s->tag, s->layer); atl_eval(-2 - s->place, s->t0, ow, oh, &as); const float *v = as.v;
		pl.x = (short)lrintf(gx + atl_px(&as, AP_XPOS) + v[AP_XOFF]); pl.y = (short)lrintf(gy + atl_px(&as, AP_YPOS) + v[AP_YOFF]);
		pl.xa = (short)((as.rel[AP_XANCHOR] ? v[AP_XANCHOR] : v[AP_XANCHOR] / ow) * 1000); pl.ya = (short)((as.rel[AP_YANCHOR] ? v[AP_YANCHOR] : v[AP_YANCHOR] / oh) * 1000);
	}
	for (int k = s->place == -1 ? 0 : 1; k < 2; k++) {        /* what was, then the new picture's own */
		const OwnP *q = k ? o : old; if (!q) continue;
		if (q->set & 1) pl.x = (short)lrintf(gx + (q->rel & 1 ? q->v[0] * gw : q->v[0]));
		if (q->set & 2) pl.y = (short)lrintf(gy + (q->rel & 2 ? q->v[1] * gh : q->v[1]));
		if (q->set & 4) pl.xa = (short)((q->rel & 4 ? q->v[2] : q->v[2] / ow) * 1000);
		if (q->set & 8) pl.ya = (short)((q->rel & 8 ? q->v[3] : q->v[3] / oh) * 1000);
	}
	s->place = place_of(&pl); s->posn = 1;
}
/* OP_SHOW with a new ATL program: the image's current state becomes the program's starting point */
static void atl_inherit(int tag, int place, int layer, int newdef) {
	AtlBase *b = atl_base_of(tag, layer);
	int i = find_shown(shown, nshown, tag, layer);
	if (place >= -1) return;                          /* a static place / no transform: kept as before */
	AtlBase nb; memset(&nb, 0, sizeof nb); nb.tag = tag; nb.layer = layer; nb.valid = 1;
	if (i < 0) {      /* newly shown with a transform: Ren'Py applies no default transform to it (scenelists.add), so what
	                     the program doesn't set is 0 (the image's top-left at the top-left), zoom/alpha 1 */
		nb.v[AP_ZOOM] = nb.v[AP_XZOOM] = nb.v[AP_YZOOM] = nb.v[AP_ALPHA] = 1.f;
		if (newdef) {      /* at Position(...): no transform, Ren'Py puts the default one around it */
			nb.v[AP_XPOS] = nb.v[AP_XANCHOR] = .5f; nb.v[AP_YPOS] = nb.v[AP_YANCHOR] = 1.f;
			nb.rel[AP_XPOS] = nb.rel[AP_YPOS] = nb.rel[AP_XANCHOR] = nb.rel[AP_YANCHOR] = 1;
		}
		if (!b) b = atl_base_new();
		if (b) *b = nb;
		return;
	}
	Shown *s = &shown[i];
	if (s->place < -1) {
		AtlState as; atl_base_cur = b; atl_eval(-2 - s->place, s->t0, 0, 0, &as);
		memcpy(nb.v, as.v, sizeof nb.v); memcpy(nb.rel, as.rel, sizeof nb.rel);
	} else {
		Place pl = { SCR_W / 2, 500, SCR_H - 1, 1000, 1000, 1000 };
		if (s->place >= 0 && s->place < nplace) pl = places[s->place];
		nb.v[AP_XPOS] = pl.x - gx; nb.v[AP_YPOS] = pl.y - gy; nb.v[AP_XANCHOR] = pl.xa / 1000.f; nb.v[AP_YANCHOR] = pl.ya / 1000.f;
		nb.rel[AP_XANCHOR] = nb.rel[AP_YANCHOR] = 1;
		nb.v[AP_ZOOM] = (pl.zoom < 0 ? -pl.zoom : pl.zoom) / 1000.f; nb.v[AP_XZOOM] = pl.zoom < 0 ? -1 : 1; nb.v[AP_YZOOM] = 1; nb.v[AP_ALPHA] = pl.alpha / 1000.f;
		const OwnP *o = s->place == -1 ? own_of(s) : NULL; if (o) own_into(&nb, o);
	}
	if (!b) b = atl_base_new();
	if (b) *b = nb;
}
static void run(void) {
	for (int guard = 0; state == ST_RUN && guard < 20000; guard++) {
		if (pc < 0 || pc >= ncode) { if (sub_depth) { sub_done = 1; sub_rv = sub_rf = 0; return; } set_state(ST_END); return; }
		int *c = &code[pc];
#ifdef VN_HOST
		{ static int tr = -1; if (tr < 0) tr = getenv("VNHOST_TRACE") != NULL; if (tr) fprintf(stderr, "trace pc=%d op=%d %d %d %d\n", pc, c[0], c[1], c[2], c[3]); }
#endif
		switch (c[0]) {
		case OP_SAY: {
			int na = c[3];
			if (debug_flags & 2048) {      /* debug: the shown images (tag:layer:entry) at every say line */
				char b[400]; int l = 0; b[0] = 0;
				for (int i = 0; i < nshown && l < 360; i++) l += snprintf(b + l, sizeof b - l, " %s:%d:%d", str[tags[shown[i].tag].name], shown[i].layer, shown[i].attr[0]);
				lr_printf("shown", "pc=%d%s", pc, b);
			}
			if (c[1] >= 0 && c[1] < nchar && chars[c[1]].image >= 0 && na) show_image(chars[c[1]].image, -1, 0, na, &c[4], 1);
			line_voice_n = voice_n; memcpy(line_voice, voice_files, voice_n * 4);
			if (voice_n && !skipping) stream_files(VN_VOICE, VN_PLAY, voice_files, voice_n, 0, 0, 0);
			else if (vn_stream_playing(VN_VOICE)) vn_stream_request(VN_VOICE, VN_STOP, NULL, 0, 0, 0, 0);
			voice_n = 0;
			if (c[1] >= 0 && c[1] < nside && side[c[1]][0] >= 0 && na) {      /* side image attributes */
				char *k = side_attr[c[1]]; k[0] = 0;
				for (int i = 0; i < na; i++) { int l = strlen(k); snprintf(k + l, 64 - l, "%s%s", l ? " " : "", str[c[4 + i]]); }
			}
			if (c[1] >= 0 && c[1] < nchar && chars[c[1]].nvl) {
				if (nvl_n == 24) { memmove(nvl_c, nvl_c + 1, 23 * 4); memmove(nvl_t, nvl_t + 1, 23 * 4); nvl_n--; }
				nvl_c[nvl_n] = c[1]; nvl_t[nvl_n] = c[2]; nvl_n++;
			}
			interact_pc = pc; pc += 4 + na; interaction(); start_say(c[1], c[2]);
			return; }
		case OP_SHOW: {          /* layer word: layer (signed 16 bits) + (tag it goes behind + 1) << 16 + 1 << 30: see atl_inherit's newdef */
			int lay = (short)(c[3] & 0xFFFF), bt = ((c[3] - lay) >> 16) - 1, newdef = bt >= 0x3FFF;
			if (newdef) bt -= 0x4000;
			int was = find_shown(shown, nshown, c[1], lay) >= 0;
			atl_inherit(c[1], c[2], lay, newdef); show_image(c[1], c[2], lay, c[4], &c[5], 0);
			{ int i = find_shown(shown, nshown, c[1], lay);
			  if (i >= 0 && c[2] != -1) shown[i].posn = newdef;
			  /* zorder: given, else kept (config.preserve_zorder) / 0 */
			  if (i >= 0) zorder_place(i, show_z_set ? show_z : shown[i].z, !was); show_z_set = 0; }
			if (bt >= 0) {                                   /* show x behind y: drawn just below y */
				int i = find_shown(shown, nshown, c[1], lay), j = find_shown(shown, nshown, bt, lay);
				if (i > j && j >= 0 && shown[i].z == shown[j].z) { Shown t = shown[i];   /* (Ren'Py: behind only among the same zorder) */ memmove(&shown[j + 1], &shown[j], (i - j) * sizeof(Shown)); shown[j] = t; }
			}
			pc += 5 + c[4]; break; }
		case OP_SCENE: { int k = 0; for (int i = 0; i < nshown; i++) if (shown[i].layer != c[1]) shown[k++] = shown[i]; nshown = k; pc += 2; scr_scene(c[1]);
			for (int i = 0; i < natl_base; i++) if (atl_base[i].layer == c[1]) atl_base[i].valid = 0;
			break; }
		case OP_HIDE: { AtlBase *b = atl_base_of(c[1], c[2]); if (b) b->valid = 0; }
			{ int i = find_shown(shown, nshown, c[1], c[2]); if (i >= 0) { memmove(&shown[i], &shown[i + 1], (nshown - i - 1) * sizeof(Shown)); nshown--; } pc += 3; break; }
		case OP_WITH: pc += 5;
			if (act_mode) break;          /* renpy.transition() in a screen action: the action goes on (no dissolve) */
			if (c[1] == 3 && !skipping) { interaction(); pause_click = 0; pause_until = now_ms() + c[2]; interact_pc = pc - 5; set_state(ST_PAUSE); return; }
			if (c[1] && c[1] != 3 && !skipping) { start_trans(c[1], c[2], c[3], c[4]); return; }
			interaction(); break;
		case OP_PLAY: case OP_QUEUE: {
			int ch = c[1], f[16], n = aud_items(&c[6], c[5], ch, f, 16);
			if (ch == 0) music_request(c[0] == OP_QUEUE ? VN_QUEUE : VN_PLAY, f, n, c[2], c[3], c[4]);
			else if (ch == 2) { voice_n = n; memcpy(voice_files, f, n * 4); }
			else if (c[0] == OP_QUEUE) clips_queue(aud_slot(ch), f, n, c[4]);
			else clips_play(aud_slot(ch), f, n, c[4]);
			pc += 6 + c[5]; break; }
		case OP_STOP:
			if (c[1] == 0) music_request(VN_STOP, NULL, 0, 0, c[2], 0);
			else if (c[1] == 2) vn_stream_request(VN_VOICE, VN_STOP, NULL, 0, 0, 0, 0);
			else clips_stop(aud_slot(c[1]));
			pc += 3; break;
		case OP_PAUSE: {
			int ms = c[1];
			if (ms <= -2) { int r = eval(-2 - ms); ms = expr_str == 4 ? (int)(vf(r, 4) * 1000) : r * 1000; if (ms < 0) ms = 0; }   /* seconds from an expression */
			interact_pc = pc; pc += 2; interaction(); pause_click = ms < 0; pause_until = now_ms() + (ms < 0 ? 0 : ms); set_state(ST_PAUSE); return; }
		case OP_MENU: interact_pc = pc; interaction(); build_menu(pc); set_state(ST_MENU); return;
		case OP_MOVIE:                     /* MOVIE file loops stop_music: full-screen cutscene, Cross skips */
			pc += 4;
			if (skipping || movie_idx(c[1]) < 0 || files[c[1]].kind != 5) break;
			interact_pc = pc - 4; interaction();
			cut_file = c[1]; cut_stopm = c[3]; cut_music = cur_music;
			lr_printf("movie", "cutscene file=%d at %u ms", c[1], sceKernelGetSystemTimeLow() / 1000);
			if (cut_stopm) music_request(VN_STOP, NULL, 0, 0, 300, 0);
			set_state(ST_MOVIE); return;
		case OP_JUMP: pc = c[1]; break;
		case OP_CALL: if (sp < 64) stack[sp++] = pc + 2; pc = c[1]; break;
		case OP_RETURN: if (sp == 0) { if (boot_phase) { boot_next(); return; } set_state(ST_END); lr_milestone("end"); return; } pc = stack[--sp]; break;
		case OP_JMPF: pc = eval_cond(c[1]) ? pc + 3 : c[2]; break;
		case OP_SCREEN: if (scr_op(c)) return; pc += 4 + 2 * c[3]; break;
		case OP_SET: if (c[1] < nvar) {
			int v = eval(c[2]);
			if (script_fmt < 4 && (expr_str == 2 || expr_str == 3)) vars[c[1]] = h_copy(expr_id, expr_str);   /* format 3: lists are copied on assignment */
			else vars[c[1]] = expr_id;
			var_str[c[1]] = expr_str; if (is_pers && is_pers[c[1]]) pers_dirty = 1; } pc += 3; break;
		case OP_ZORDER: show_z = c[1]; show_z_set = 1; pc += 2; break;
		case OP_NVLCLEAR: nvl_n = 0; if (nvl_dvar >= 0 && nvl_dvar < nvar) { vars[nvl_dvar] = h_new(VT_LIST, -1, 0); var_str[nvl_dvar] = VT_LIST; } pc += 1; break;   /* (an NVL menu right after shows no old lines) */
		case OP_EVAL: eval(c[1]); pc += 2; break;                  /* a call statement: obj.method(...), f(...) */
		case OP_SETL: eval(c[2]); if (fr_base + c[1] < FR_MAX) { fr_v[fr_base + c[1]] = expr_id; fr_f[fr_base + c[1]] = (unsigned char)expr_str; } pc += 3; break;
		case OP_SCALL:
			vm_call_req = 1; vm_call_es = es_depth + 1; vm_target = -1; vm_ret_pc = pc + 2; vm_call_pc = nvf ? vfr[0].call_pc : pc;
			eval(c[1]); vm_call_req = 0;
			if (vm_target >= 0) { pc = vm_target; vm_target = -1; } else pc += 2;
			break;
		case OP_FRCLR: vm_frames_clear(); s_leave_call(); pc += 1; break;     /* renpy.jump / call from Python: the interaction ends (called screens go away) */
		case OP_SAYNW:                /* Ren'Py: the say screen is shown without waiting; the next interaction keeps it */
			say_char = c[1]; say_text = c[2]; say_page = 0; say_start = 0; say_keep = 1; pc += 3; break;
		case OP_PRET:                /* end of a game function / method: back to call_sub() or the VM-level caller */
			if (nvf && sub_depth == vfr[nvf - 1].sd) { nvf--; fr_top = fr_base; fr_base = vfr[nvf].base; pc = vfr[nvf].ret_pc; break; }
			if (sub_depth) { if (c[1] >= 0) { eval(c[1]); sub_rv = expr_id; sub_rf = expr_str; } else { sub_rv = 0; sub_rf = 0; } sub_done = 1; return; }
			pc += 2; break;
		case OP_LOG: { char b[240]; int f, v = c[1] >= 0 ? eval_v(c[1], &f) : 0; v_repr(v, c[1] >= 0 ? f : 1, b, sizeof b, 0);
			if (debug_flags & 4096) lr_printf("py", "%s (%u us, calls %u, gc %d/%u us)", b, now_us(), py_calls, hp_gcs, hp_gc_us); else if (lq_ok(&lq_py, lq_hash(b))) lr_printf("py", "%s", b);
			pc += 2; break; }
		case OP_CAMERA: cam_set(c[1]); pc += 2; break;
		case OP_INPUT: interact_pc = pc; interaction(); input_begin(c); set_state(ST_INPUT); return;
		case OP_JUMPV: {             /* JUMPV expr call: label named by a string expression */
			int r = eval(c[1]), t = expr_str == 1 ? label_by_name(str[r >= 0 && r < nstr ? r : nstr]) : -1;
			if (t < 0) { lr_printf("warn", "jump to an unknown label (%s)", expr_str == 1 ? str[r >= 0 && r < nstr ? r : nstr] : "?"); pc += 3; break; }
			if (c[2] && sp < 64) stack[sp++] = pc + 3;
			pc = t; break; }
		case OP_LEAVE: act_mode = 0; s_leave_call(); pc += 1; break;
		case OP_AUTOSAVE: save_game(SLOTS - 1); pc += 1; break;      /* renpy.save(): the last slot */
		case OP_ARET:                /* end of a screen action subroutine: back to the interaction it came from */
			if (act_mode) { act_mode = 0; pc = act_pc; state = act_state; return; }
			pc += 1; break;
		default: pc++; break;
		}
	}
}

/* ---- preload: while the player reads, load the images the next SHOW statements need (one per frame, only into
 * free budget). Follows the straight-line code and unconditional jumps; stops at menus and branches. */
/* scans straight-line code from p (following jumps, the true side of an `if`), queues the textures its SHOW
 * statements need; returns 0 when the loader queue is full */
static int preload_scan(int p) {
	int words = 0, jumps = 0;
	while (p >= 0 && p < ncode && words < 600) {
		int *c = &code[p]; int len;
		switch (c[0]) {
		case OP_SAY: len = 4 + c[3]; break;
		case OP_SHOW: {
			len = 5 + c[4];
			Tag *t = &tags[c[1]];
			for (int j = 0; j < t->n; j++) {
				Ent *e = &t->e[j]; int want = 0;
				if (t->layered) { want = e->attr < 0 || e->dflt; for (int k = 0; k < c[4]; k++) if (c[5 + k] == e->attr) want = 1; }
				else if (c[4] && !strcmp(str[e->attr], str[c[5]])) want = 1;
				else if (!c[4] && j == 0) want = 1;
				int ef = e->file;
				if (ef >= 0 && ef < nfile && files[ef].kind == 9) { int g = grp_of(ef); if (g >= 0 && grp_n[g] == 1) ef = grp_kids[g][0].f; }   /* a shifted layer (offset): its picture */
				if (!want || ef < 0 || ef >= nfile || files[ef].kind != 0 || find_tex(ef) || loader_busy(ef) >= 0) continue;
				if (lq_sema < 0) { load_tex(ef, 1); return 0; }      /* no loader: one synchronous load per frame */
				if (!loader_request(ef)) return 0;
			}
			break; }
		case OP_RETURN: return 1;
		case OP_SCENE: len = 2; break;
		case OP_HIDE: len = 3; break;
		case OP_WITH: len = 5; break;
		case OP_PLAY: case OP_QUEUE: len = 6 + c[5]; break;
		case OP_STOP: len = 3; break;
		case OP_PAUSE: len = 2; break;
		case OP_SET: len = 3; break;
		case OP_NVLCLEAR: len = 1; break;
		case OP_ZORDER: len = 2; break;
		case OP_CAMERA: len = 2; break;
		case OP_INPUT: len = 6; break;
		case OP_MOVIE: len = 4; break;
		case OP_JMPF: len = 3; break;                /* assume the condition holds: the common, straight path */
		case OP_JUMP: if (++jumps > 6) return 1; p = c[1]; continue;
		default: return 1;                         /* menu, call, screens: stop */
		}
		p += len; words += len;
	}
	return 1;
}
/* while the player reads (or chooses), the images the next scene needs are loaded in the background, so a
 * transition does not stall on its first frame */
static void preload_tick(void) {
	if (now_ms() - state_since < 120) return;
	if (state == ST_SAY || state == ST_PAUSE) { preload_scan(pc); return; }
	if (state == ST_MENU && list.n) {
		if (!preload_scan(list.val[list.sel])) return;    /* the focused choice first */
		for (int i = 0; i < list.n; i++) if (!preload_scan(list.val[i])) return;
	}
}

/* ------------------------------------------------------------------------------------------------ saves */
/* Format 4 (RVS4): everything by name, so a save survives a reconversion. The position is (label name, word offset
 * in the label, the label's LFP1 fingerprint, the opcode there): same fingerprint and opcode -> resume exactly;
 * label changed -> the player offers to continue from the start of that label with the saved variables; label gone
 * -> explained. Variables by name (strings by content), shown images by tag / attribute names, places by value,
 * ATL programs by content, music by file name. persistent.* stays in persistent.bin and is never loaded from a
 * save. RVS3 saves (players before 2026-12-04) still load when the script is byte-identical. */
#define SAVE_VERSION 5        /* 5: object table before the variables (pyobj.c); 4 still loads */
typedef struct { int tag, place, layer, nattr; int attr[8]; unsigned t0; } Shown3;   /* Shown as RVS3 saves hold it (MAXATTR was 8) */
#define SHOW3 16              /* pictures an RVS3 save holds (part of its layout) */
typedef struct { char magic[4]; unsigned script_bytes; int pc, sp, stack[64], nshown; Shown3 shown[SHOW3]; MusicReq music; int nvar; char where[48]; unsigned when; } SaveHdr3;
typedef struct { char magic[4]; unsigned version, when, script_bytes, fp; int off, op; char where[96]; } SaveHdr;
static char scr_rs_name[16][48]; static int scr_rs_layer[16], scr_rs_n;     /* SCR1 of the save being loaded */
enum { SV_EMPTY, SV_OK, SV_OLDER, SV_GONE, SV_OLDFMT, SV_BAD };
static char save_dir[300];       /* <game>/saves: saves and preferences */
static void save_path(int slot, char *out, int n) { snprintf(out, n, "%s/save%d.bin", save_dir, slot); }
static int label_at(int at) {
	int best = -1;
	for (int i = 0; i < nlabel; i++) if (label_pc[i] <= at && (best < 0 || label_pc[i] > label_pc[best])) best = i;
	return best;
}
static int label_idx(const char *nm) { for (int i = 0; i < nlabel; i++) if (!strcmp(str[label_name[i]], nm)) return i; return -1; }
static unsigned whash(const int *w, int n) { unsigned h = 2166136261u; for (int i = 0; i < n; i++) h = (h ^ (unsigned)w[i]) * 16777619u; return h; }
/* a saved position -> pc in this build (SV_OK exact, SV_OLDER the label's start, SV_GONE) */
static int pos_resolve(const char *nm, int off, unsigned fp, int op, unsigned sbytes, int *out) {
	int li = label_idx(nm);
	if (li < 0) return SV_GONE;
	int at = label_pc[li] + off;
	int same = label_fp ? (fp && label_fp[li] == fp) : (!fp && sbytes == script_bytes);     /* no LFP1: same script only */
	if (same && at >= 0 && at < ncode && code[at] == op) { *out = at; return SV_OK; }
	*out = label_pc[li]; return SV_OLDER;
}
typedef struct { unsigned char *b; int n, cap, err; } Buf;
/* Every Memory Stick file this player writes goes through here: one writer at a time with the log (lr_io_lock),
 * the length checked (lr_guarded_write: <= cap, never at a garbage offset), written to tmp, then renamed over
 * final (tmp == NULL: written in place). 1 = written. */
#define CARD_WRITE_CAP (8 << 20)
/* free clusters as the Memory Stick driver counts them (devctl 0x02425818, as the XMB's free space); -1 = error */
static int card_free_clusters(void) {
	struct { unsigned max_clusters, free_clusters, max_sectors, sector_size, sector_count; } di;
	void *pdi = &di; memset(&di, 0, sizeof di);
	/* the game's own storage: ms0:, or ef0: on a PSP Go's internal storage */
	char dev[8] = "ms0:"; const char *c = strchr(game_dir[0] ? game_dir : own_dir, ':');
	int dl = c ? (int)(c - (game_dir[0] ? game_dir : own_dir)) + 1 : 0;
	if (dl > 1 && dl < (int)sizeof dev) { memcpy(dev, game_dir[0] ? game_dir : own_dir, dl); dev[dl] = 0; }
	return sceIoDevctl(dev, 0x02425818, &pdi, sizeof pdi, NULL, 0) >= 0 ? (int)di.free_clusters : -1;
}
static int card_refused;     /* the last card_write_file was refused (sleep / critical memory / card lock busy), not
                              * failed: retry later */
static int card_busy;        /* ... refused because the card lock was busy (HOME menu / pspurp-link / another write) */
static unsigned card_busy_t; /* when: no new try for 1 s after it (the callers retry every frame) */
static int card_write_file(const char *tmp, const char *final, const void *b, int n, int cap, const char *who) {
	/* diagnostics (lost-free-space freezes): the write is announced with the free count BEFORE it starts (log +
	 * PSPLink tty), and the free count after it, so the last line before a freeze names the write */
	card_refused = 1; card_busy = 0;
	if (lr_suspended()) return 0;                  /* sleeping: written after the wake (callers retry / stay dirty) */
	if (card_busy_t && now_ms() - card_busy_t < 1000) { card_busy = 1; return 0; }
	if (mem_low()) { lr_tty_line("low memory: card write deferred: ", who); return 0; }
	card_refused = 0;
	int fr0 = card_free_clusters();
	lr_printf("cardwrite", "%s begin n=%d free=%d", who, n, fr0);
	lr_tty_line("cardwrite begin ", who);
	/* lr_io_lock also takes the shared PSPURP card lock: busy = not now (kept in RAM, retried), not an error */
	if (!lr_io_lock_who(5000000, who)) { card_refused = card_busy = 1; card_busy_t = now_ms() | 1; lr_tty_line("card lock busy: card write deferred: ", who); return 0; }
	card_busy_t = 0;
	const char *w = tmp ? tmp : final;
	SceUID f = sceIoOpen(w, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
	int ok = f >= 0 && lr_guarded_write(f, b, n, cap, 0, who) == n;
	if (f >= 0) sceIoClose(f);
	if (tmp) {
		if (ok) { sceIoRemove(final); sceIoRename(tmp, final); }   /* a power loss never leaves a half-written file */
		else if (f >= 0) sceIoRemove(tmp);
	}
	lr_io_unlock();
	int fr1 = card_free_clusters();
	lr_tty_line("cardwrite end ", who);
	lr_printf("cardwrite", "%s end ok=%d free=%d (%+d)", who, ok, fr1, fr0 >= 0 && fr1 >= 0 ? fr1 - fr0 : 0);
	if (!ok) lr_printf("error", "card write failed: %s (%d bytes, fd %08x)", who, n, (unsigned)f);
	return ok;
}
static void bput(Buf *o, const void *p, int n) {
	if (o->n + n > o->cap) { int c = o->cap ? o->cap * 2 : 8192; while (c < o->n + n) c *= 2; unsigned char *nb = realloc(o->b, c); if (!nb) { o->err = 1; return; } o->b = nb; o->cap = c; }
	memcpy(o->b + o->n, p, n); o->n += n;
}
static void bput_i(Buf *o, int v) { bput(o, &v, 4); }
static void bput_c(Buf *o, int v) { unsigned char c = (unsigned char)v; bput(o, &c, 1); }
static void bput_s(Buf *o, const char *s) { size_t l = strlen(s); unsigned short l16 = l > 65535 ? 65535 : (unsigned short)l; bput(o, &l16, 2); bput(o, s, l16); }
static void put_pos(Buf *o, int at) {
	int li = label_at(at);
	bput_s(o, li >= 0 ? str[label_name[li]] : ""); bput_i(o, li >= 0 ? at - label_pc[li] : at);
	bput_i(o, li >= 0 && label_fp ? (int)label_fp[li] : 0); bput_i(o, at >= 0 && at < ncode ? code[at] : -1);
}
static int dyn_index(int sid) { for (int k = 0; k < ndyn; k++) if (dyn_sid[k] == sid) return k; return -1; }
/* object graph of a save / persistent.bin (v5): every list, dict and instance reachable from the roots once, by table
 * index, so shared references and cycles survive; instances by class name + attributes by name */
static int *gx_idx, *gx_list, gx_n;
static void gx_add(int v, int f) { if (h_ok(v, f) && !gx_idx[v]) { gx_list[gx_n++] = v; gx_idx[v] = gx_n; } }
static int gx_begin(void) { gx_n = 0; gx_idx = calloc(nhp + 1, 4); gx_list = malloc((nhp + 1) * 4); return gx_idx && gx_list; }
static void gx_end(void) { free(gx_idx); free(gx_list); gx_idx = gx_list = NULL; }
/* one value: type byte (0 int, 1 string, 4 float bits, 5 typed text slot, 6 object = table index, 7 class by name) + payload */
static void put_val(Buf *o, int v, int t) {
	if (t == 1) {
		int k = dyn_index(v);
		if (k >= 0) { bput_c(o, 5); bput_i(o, k); }
		else { bput_c(o, 1); bput_s(o, str[v >= 0 && v < nstr ? v : nstr]); }
	} else if (IS_HEAP(t)) { bput_c(o, 6); bput_i(o, gx_idx && h_ok(v, t) ? gx_idx[v] - 1 : -1); }
	else if (t == VT_CLS) { bput_c(o, 7); bput_s(o, v >= 0 && v < ncls ? str[clss[v].name] : ""); }
	else { bput_c(o, t); bput_i(o, v); }
}
static void put_graph(Buf *o) {          /* after gx_add() of the roots */
	for (int i = 0; i < gx_n; i++) { HObj *l = H(gx_list[i]); for (int k = 0; k < l->cnt; k++) gx_add(l->v[k], l->f[k]); }
	bput_i(o, gx_n);
	for (int i = 0; i < gx_n; i++) {        /* kinds first (a reference's type is its object's kind) */
		HObj *l = H(gx_list[i]);
		bput_c(o, l->kind); bput_s(o, l->kind == 5 && l->cls >= 0 && l->cls < ncls ? str[clss[l->cls].name] : "");
	}
	for (int i = 0; i < gx_n; i++) {
		bput_i(o, H(gx_list[i])->cnt);
		for (int k = 0; k < H(gx_list[i])->cnt; k++) put_val(o, H(gx_list[i])->v[k], H(gx_list[i])->f[k]);
	}
}
static struct { unsigned char *b; int n, slot; char path[320], tmp[320]; } pend_save;   /* a save refused for low memory */
static char notice_txt[160]; static unsigned notice_until;
static void notice(const char *t) { snprintf(notice_txt, sizeof notice_txt, "%s", t); notice_until = now_ms() + 2500; }
static int save_game(int slot) {
	Buf o = { 0 };
	SaveHdr h; memset(&h, 0, sizeof h);
	memcpy(h.magic, "RVS4", 4); h.version = SAVE_VERSION; h.script_bytes = script_bytes;
	int at_pc = nvf ? vfr[0].call_pc : interact_pc;     /* inside a VM-level call: its statement (run again on load) */
	int li = label_at(at_pc);
	snprintf(h.where, sizeof h.where, "%s", li >= 0 ? str[label_name[li]] : "?");
	h.off = li >= 0 ? at_pc - label_pc[li] : at_pc; h.fp = li >= 0 && label_fp ? label_fp[li] : 0;
	h.op = at_pc >= 0 && at_pc < ncode ? code[at_pc] : -1;
	{ ScePspDateTime pt; sceRtcGetCurrentClockLocalTime(&pt); h.when = (unsigned)(pt.month * 1000000 + pt.day * 10000 + pt.hour * 100 + pt.minute); }
	bput(&o, &h, sizeof h);
	bput_i(&o, sp);
	for (int i = 0; i < sp; i++) {             /* call stack: return points, plus which `call` of which label it follows */
		int at = stack[i], li = label_at(at), callee = -1, k = 0;
		put_pos(&o, at);
		if (at >= 2 && at <= ncode && code[at - 2] == OP_CALL) {
			for (int j = 0; j < nlabel; j++) if (label_pc[j] == code[at - 1]) { callee = j; break; }
			if (li >= 0) for (int q = label_pc[li]; q < at - 2; q++) if (code[q] == OP_CALL && code[q + 1] == code[at - 1]) k++;
		}
		bput_s(&o, callee >= 0 ? str[label_name[callee]] : ""); bput_i(&o, k);
	}
	bput_i(&o, nprev);
	for (int i = 0; i < nprev; i++) {
		const Shown *s = &prev[i]; const Tag *t = &tags[s->tag];
		bput_s(&o, str[t->name]); bput_i(&o, s->layer + s->z * 65536);   /* zorder in the high half (0: as before) */
		if (s->place >= 0 && s->place < nplace) { bput_c(&o, 1); bput(&o, &places[s->place], sizeof(Place)); }
		else if (s->place < -1 && -2 - s->place < natl) {
			int prog = -2 - s->place, pl = natl - prog < 16 ? natl - prog : 16;
			bput_c(&o, 2); bput_i(&o, prog); bput_i(&o, (int)whash(atl_words, natl)); bput_i(&o, pl); bput_i(&o, (int)whash(&atl_words[prog], pl));
		} else bput_c(&o, 0);
		if (t->layered) {
			bput_i(&o, s->nattr);
			for (int k = 0; k < s->nattr; k++) bput_s(&o, s->attr[k] >= 0 && s->attr[k] < nstr ? str[s->attr[k]] : "");
		} else {
			int j = s->attr[0];
			bput_i(&o, -1); bput_c(&o, j >= 0 && j < t->n); bput_s(&o, j >= 0 && j < t->n && t->e[j].attr >= 0 ? str[t->e[j].attr] : "");
		}
	}
	const MusicReq *m = pend_music.valid ? &pend_music : &cur_music;
	bput_i(&o, m->valid); bput_i(&o, m->kind); bput_i(&o, m->n);
	for (int k = 0; k < m->n && k < 16; k++) bput_s(&o, aud_name(m->files[k]));
	bput_i(&o, m->fi); bput_i(&o, m->fo); bput_i(&o, m->loop);
	int nv = 0; for (int i = 0; i < nvar; i++) if (!(is_pers && is_pers[i])) nv++;
	if (!gx_begin()) o.err = 1;
	else { for (int i = 0; i < nvar; i++) if (!(is_pers && is_pers[i])) gx_add(vars[i], var_str[i]); put_graph(&o); }
	bput_i(&o, nv);
	for (int i = 0; i < nvar; i++) {
		if (is_pers && is_pers[i]) continue;              /* persistent.* lives in persistent.bin */
		bput_s(&o, str[var_name[i]]);
		put_val(&o, vars[i], var_str[i]);
	}
	gx_end();
	bput_i(&o, ndyn); for (int k = 0; k < ndyn; k++) bput_s(&o, str[dyn_sid[k]]);     /* typed text (renpy.input) */
	/* AUD1 (optional trailer): looping sound slots + the shown line's voice, by file name */
	bput(&o, "AUD1", 4); bput_i(&o, VN_CLIPS);
	for (int k = 0; k < VN_CLIPS; k++) {
		bput_s(&o, aud_name(clips_saved(k)));
	}
	bput_i(&o, line_voice_n);
	for (int k = 0; k < line_voice_n; k++) bput_s(&o, aud_name(line_voice[k]));
	/* SCR1 (optional trailer): the screens shown with `show screen` (Ren'Py saves them; a chat over the story) */
	{ const char *sn[16]; int sl[16], ns = scr_saved_list(sn, sl, 16);
	  bput(&o, "SCR1", 4); bput_i(&o, ns); for (int k = 0; k < ns; k++) { bput_s(&o, sn[k]); bput_i(&o, sl[k]); } }
	char p[320], pt[320]; save_path(slot, p, sizeof p); snprintf(pt, sizeof pt, "%s.tmp", p);
	int ok = !o.err && card_write_file(pt, p, o.b, o.n, CARD_WRITE_CAP, "save");
	if (!ok && !o.err && card_refused) {           /* low memory / sleep: kept in RAM, written when memory is back */
		free(pend_save.b); pend_save.b = o.b; pend_save.n = o.n; pend_save.slot = slot; o.b = NULL;
		snprintf(pend_save.path, sizeof pend_save.path, "%s", p); snprintf(pend_save.tmp, sizeof pend_save.tmp, "%s", pt);
		notice(card_busy ? "Not saved yet - card busy" : "Not saved - low memory");
		lr_printf("save", "slot=%d deferred (free_kb=%u)", slot, vm_free_kb());
	}
	free(o.b);
	lr_printf("save", "slot=%d v%d pc=%d at=%s+%d fp=%08x bytes=%d ok=%d", slot, SAVE_VERSION, interact_pc, h.where, h.off, h.fp, o.n, ok);
	return ok ? 0 : -1;
}
/* slot header -> status (and the header for the slot list) */
static int slot_status(int slot, SaveHdr *h) {
	char p[320]; save_path(slot, p, sizeof p);
	memset(h, 0, sizeof *h);
	SceUID f = sceIoOpen(p, PSP_O_RDONLY, 0);
	if (f < 0) return SV_EMPTY;
	union { SaveHdr h4; SaveHdr3 h3; } u; memset(&u, 0, sizeof u);
	int r = sceIoRead(f, &u, sizeof u); sceIoClose(f);
	if (r >= (int)sizeof(SaveHdr) && !memcmp(u.h4.magic, "RVS4", 4)) {
		*h = u.h4; h->where[sizeof h->where - 1] = 0;
		if (h->version != SAVE_VERSION) return SV_BAD;
		int at; return pos_resolve(h->where, h->off, h->fp, h->op, h->script_bytes, &at);
	}
	if (r == (int)sizeof(SaveHdr3) && !memcmp(u.h3.magic, "RVS3", 4)) {
		memcpy(h->magic, "RVS3", 4); h->when = u.h3.when; memcpy(h->where, u.h3.where, sizeof u.h3.where); h->where[47] = 0;
		return u.h3.script_bytes == script_bytes && u.h3.nvar == nvar ? SV_OK : SV_OLDFMT;
	}
	return SV_BAD;
}
/* RVS3 (same script only): the old index-based layout */
static int load_game3(const unsigned char *b, int len, SaveHdr3 *h) {
	if (len < (int)sizeof *h) return -1;
	memcpy(h, b, sizeof *h);
	const unsigned char *q = b + sizeof *h, *e = b + len;
	if (q + nvar * 5 > e) return -1;
	int *pv = malloc(nvar * 4 + 4); unsigned char *ps = malloc(nvar + 1);
	if (pv && ps) { memcpy(pv, vars, nvar * 4); memcpy(ps, var_str, nvar); }
	memcpy(vars, q, nvar * 4); q += nvar * 4; memcpy(var_str, q, nvar); q += nvar;
	for (int i = 0; i < nvar; i++) if (var_str[i] > 4) var_str[i] = 0;
	for (int i = 0; i < nvar; i++) if (var_str[i] == 2 || var_str[i] == 3) vars[i] = h_new(var_str[i], -1, 0);    /* pool ids: filled below */
	int vi = 0, cnt = 0;
	while (q + 8 <= e) {
		memcpy(&vi, q, 4); memcpy(&cnt, q + 4, 4); q += 8;
		if (vi < 0 || vi >= nvar || cnt < 0 || q + cnt * 5 > e) break;
		int id = h_new(var_str[vi] == 3 ? 3 : 2, -1, cnt);
		for (int k = 0; k < cnt; k++) { int x; memcpy(&x, q + 4 * k, 4); h_push(id, x, q[4 * cnt + k]); }
		q += cnt * 5; vars[vi] = id;
	}
	if (vi == -2 && cnt > 0 && cnt <= NDYN) for (int i = 0; i < cnt; i++) {
		int sid; unsigned short l;
		if (q + 6 > e) break;
		memcpy(&sid, q, 4); memcpy(&l, q + 4, 2); q += 6;
		if (l > 63 || q + l > e) break;
		for (int k = 0; k < ndyn; k++) if (dyn_sid[k] == sid) { memcpy(str[sid], q, l); str[sid][l] = 0; }
		q += l;
	}
	if (pv && ps && is_pers) for (int i = 0; i < nvar; i++) if (is_pers[i]) { vars[i] = pv[i]; var_str[i] = ps[i]; }   /* persistent stays */
	free(pv); free(ps);
	return 0;
}
typedef struct { const unsigned char *p, *e; int bad; } Rd;
static int rd_i(Rd *r) { int v = 0; if (r->p + 4 > r->e) { r->bad = 1; return 0; } memcpy(&v, r->p, 4); r->p += 4; return v; }
static int rd_c(Rd *r) { if (r->p + 1 > r->e) { r->bad = 1; return 0; } return *r->p++; }
static const char *rd_s(Rd *r) {          /* into one of two rotating buffers */
	static char buf[2][2048]; static int w; char *o = buf[w ^= 1];
	unsigned short l = 0; if (r->p + 2 > r->e) { r->bad = 1; o[0] = 0; return o; }
	memcpy(&l, r->p, 2); r->p += 2;
	if (r->p + l > r->e) { r->bad = 1; o[0] = 0; return o; }
	int n = l < 2047 ? l : 2047; memcpy(o, r->p, n); o[n] = 0; r->p += l;
	return o;
}
/* string content -> id (a temporary hash table over the string table) */
static int *sx_tab; static unsigned sx_mask;
static unsigned hstr(const char *s) { unsigned h = 2166136261u; while (*s) h = (h ^ (unsigned char)*s++) * 16777619u; return h; }
static void sx_build(void) {
	unsigned sz = 64; while (sz < (unsigned)nstr * 2) sz <<= 1;
	sx_tab = malloc(sz * 4); if (!sx_tab) return;
	memset(sx_tab, 0xff, sz * 4); sx_mask = sz - 1;
	for (int i = 0; i < nstr; i++) {
		if (dyn_index(i) >= 0) continue;
		unsigned h = hstr(str[i]) & sx_mask;
		while (sx_tab[h] >= 0 && strcmp(str[sx_tab[h]], str[i])) h = (h + 1) & sx_mask;
		if (sx_tab[h] < 0) sx_tab[h] = i;
	}
}
static int sx_find(const char *s) {
	if (!sx_tab) { for (int i = 0; i < nstr; i++) if (!strcmp(str[i], s) && dyn_index(i) < 0) return i; return -1; }
	unsigned h = hstr(s) & sx_mask;
	while (sx_tab[h] >= 0) { if (!strcmp(str[sx_tab[h]], s)) return sx_tab[h]; h = (h + 1) & sx_mask; }
	return -1;
}
/* a saved value -> (v, type) in this build; 0 when a string no longer exists */
static int rd_val(Rd *r, int *v, int *t) {
	int ty = rd_c(r);
	if (ty == 1) { const char *tx = rd_s(r); int sid = sx_find(tx); if (sid < 0) sid = rs_new(tx, -1); *v = sid; *t = 1; return 1; }   /* run-time strings come back as new ones */
	if (ty == 5) { int k = rd_i(r); if (k < 0 || k >= ndyn) return 0; *v = dyn_sid[k]; *t = 1; return 1; }
	if (ty == 6) { int k = rd_i(r); if (k < 0 || k >= gx_n || !gx_list) { *v = 0; *t = 0; return 1; } *v = gx_list[k]; *t = H(*v)->kind == 6 ? 0 : H(*v)->kind; return 1; }
	if (ty == 7) { const char *nm = rd_s(r); for (int c = 0; c < ncls; c++) if (!strcmp(str[clss[c].name], nm)) { *v = c; *t = VT_CLS; return 1; } return 0; }
	*v = rd_i(r); *t = ty; return 1;
}
static int gc_lock;
/* the object table (put_graph): objects are made first, then filled, so references in any order resolve */
static int rd_graph(Rd *r, int *miss) {
	int n = rd_i(r);
	if (r->bad || n < 0 || n > 200000) return -1;
	gx_n = 0; gx_list = malloc((n + 1) * 4); if (!gx_list) return -1;
	for (int i = 0; i < n; i++) gx_list[i] = h_new(2, -1, 0);
	gx_n = n;
	for (int i = 0; i < n && !r->bad; i++) {
		int h = gx_list[i], kind = rd_c(r), c = -1; const char *cn = rd_s(r);
		if (kind == 5) { for (int k = 0; k < ncls; k++) if (!strcmp(str[clss[k].name], cn)) { c = k; break; } if (c < 0 && cn[0]) (*miss)++; }
		if (h) { hp[h].kind = (unsigned char)(kind == 3 || kind == 5 ? kind : 2); hp[h].cls = (short)c; }
	}
	for (int i = 0; i < n && !r->bad; i++) {
		int h = gx_list[i], kind = H(h)->kind;
		int cnt = rd_i(r), pair = kind == 3 || kind == 5;
		for (int k = 0; k < cnt && !r->bad; k++) {
			int v, t, ok = rd_val(r, &v, &t);
			if (pair) { int v2, t2, ok2 = ++k < cnt ? rd_val(r, &v2, &t2) : 0; if (ok && ok2) { h_push(h, v, t); h_push(h, v2, t2); } else (*miss)++; }
			else if (ok) h_push(h, v, t); else (*miss)++;
		}
	}
	return 0;
}
static int place_of(const Place *pl) {
	for (int i = 0; i < nplace; i++) if (!memcmp(&places[i], pl, sizeof *pl)) return i;
	Place *np = realloc(places, (nplace + 1) * sizeof(Place) + 1);     /* a placement this build no longer has */
	if (!np) return -1;
	places = np; places[nplace] = *pl; return nplace++;
}
/* older = 1: the player agreed to continue from the start of the changed scene */
static int load_game(int slot, int older) {
	char p[320]; int len; save_path(slot, p, sizeof p);
	unsigned char *b = slurp(p, &len);
	if (!b) return SV_EMPTY;
	unsigned t0 = now_us();
	int st = SV_BAD, newpc = 0, nsp = 0, nstack[64], nsh = 0, miss = 0; MusicReq mus; memset(&mus, 0, sizeof mus);
	int mus_raw[3] = { 0, 0, 0 }, has_aud = 0, aud_loop[VN_CLIPS] = { -1, -1, -1 }, aud_vn = 0, aud_voice[16];
	char where[96] = "?";
	if (len >= (int)sizeof(SaveHdr3) && !memcmp(b, "RVS3", 4)) {
		SaveHdr3 h3; memcpy(&h3, b, sizeof h3);
		if (h3.script_bytes != script_bytes || h3.nvar != nvar) { free(b); return SV_OLDFMT; }
		if (load_game3(b, len, &h3) < 0) { free(b); return SV_BAD; }
		st = SV_OK; newpc = h3.pc; nsp = h3.sp < 0 || h3.sp > 64 ? 0 : h3.sp; memcpy(nstack, h3.stack, sizeof nstack);
		nsh = h3.nshown < 0 || h3.nshown > SHOW3 || !shown_grow(h3.nshown) ? 0 : h3.nshown; mus = h3.music;
		for (int i = 0; i < nsh; i++) {
			const Shown3 *o = &h3.shown[i]; Shown *s = &shown[i]; memset(s, 0, sizeof *s);
			s->tag = o->tag; s->place = o->place; s->layer = o->layer; s->t0 = o->t0;
			s->nattr = o->nattr < 0 ? 0 : o->nattr > 8 ? 8 : o->nattr; memcpy(s->attr, o->attr, sizeof o->attr);
		}
		memcpy(where, h3.where, 48); where[47] = 0;
	} else if (len >= (int)sizeof(SaveHdr) && !memcmp(b, "RVS4", 4)) {
		SaveHdr h; memcpy(&h, b, sizeof h); h.where[sizeof h.where - 1] = 0; snprintf(where, sizeof where, "%s", h.where);
		if (h.version != SAVE_VERSION && h.version != 4) { free(b); return SV_BAD; }
		st = pos_resolve(h.where, h.off, h.fp, h.op, h.script_bytes, &newpc);
		if (st == SV_GONE || (st == SV_OLDER && !older)) { free(b); return st; }
		Rd r = { b + sizeof h, b + len, 0 };
		int n = rd_i(&r);
		for (int i = 0; i < n && !r.bad; i++) {
			char nm[96]; snprintf(nm, sizeof nm, "%s", rd_s(&r)); int off = rd_i(&r); unsigned fp = rd_i(&r); int op = rd_i(&r), at;
			int fs = pos_resolve(nm, off, fp, op, h.script_bytes, &at);
			const char *cn = rd_s(&r); int k = rd_i(&r);
			if (fs == SV_GONE) { miss++; continue; }            /* a caller that no longer exists: its frame is dropped */
			if (fs == SV_OLDER) {                              /* changed caller: after the k-th `call <callee>` in it, else its start */
				int li = label_idx(nm), ci = cn[0] ? label_idx(cn) : -1, end = ncode, found = -1;
				for (int j = 0; j < nlabel; j++) if (label_pc[j] > label_pc[li] && label_pc[j] < end) end = label_pc[j];
				if (ci >= 0) for (int q = label_pc[li], c = 0; q + 1 < end; q++) if (code[q] == OP_CALL && code[q + 1] == label_pc[ci] && c++ == k) { found = q + 2; break; }
				if (found >= 0) at = found; else miss++;
			}
			if (nsp < 64) nstack[nsp++] = at;
		}
		sx_build();
		n = rd_i(&r);
		for (int i = 0; i < n && !r.bad; i++) {
			const char *tn = rd_s(&r); int tid = -1;
			for (int k = 0; k < ntag; k++) if (!strcmp(str[tags[k].name], tn)) { tid = k; break; }
			Shown s; memset(&s, 0, sizeof s); s.tag = tid; s.place = -1;
			{ int lw = rd_i(&r); s.layer = (short)(lw & 0xFFFF); s.z = (lw - s.layer) >> 16; }   /* layer + zorder << 16 */
			int pk = rd_c(&r);
			if (pk == 1) { Place pl; if (r.p + sizeof pl <= r.e) { memcpy(&pl, r.p, sizeof pl); r.p += sizeof pl; s.place = place_of(&pl); } else r.bad = 1; }
			else if (pk == 2) {
				int prog = rd_i(&r); unsigned all = rd_i(&r); int pl = rd_i(&r); unsigned ph = rd_i(&r), fnd = -1;
				if (all == whash(atl_words, natl) && prog >= 0 && prog < natl) fnd = prog;
				else if (pl > 0) for (int q = 0; q + pl <= natl; q++) if (whash(&atl_words[q], pl) == ph) { fnd = q; break; }
				if ((int)fnd >= 0) s.place = -2 - (int)fnd; else miss++;
			}
			int na = rd_i(&r);
			if (na == -1) {                                   /* a plain image: its variant by name */
				int has = rd_c(&r); const char *key = rd_s(&r);
				s.nattr = 1; s.attr[0] = -1;
				if (tid >= 0 && has) { s.attr[0] = 0; for (int j = 0; j < tags[tid].n; j++) if (tags[tid].e[j].attr >= 0 && !strcmp(str[tags[tid].e[j].attr], key)) { s.attr[0] = j; break; } }
			} else for (int k = 0; k < na && !r.bad; k++) {
				const char *an = rd_s(&r); int sid = an[0] ? sx_find(an) : -1;
				if (an[0] && sid < 0) { miss++; continue; }
				if (s.nattr < MAXATTR) s.attr[s.nattr++] = sid;
			}
			if (tid < 0) { miss++; continue; }
			if (s.layer) {                                    /* saved with other layer numbers (an earlier conversion): no `scene` would ever clear it */
				int known = 0, own = 0;
				for (int k = ntlay - 1; k >= 0; k--) { if (tlay[k][1] == s.layer) known = 1; if (tlay[k][0] == tid) own = tlay[k][1]; }
				if (!known && own) s.layer = own;
			}
			if (shown_grow(nsh + 1)) shown[nsh++] = s;
		}
		aud_old_open(h.script_bytes);
		mus.valid = rd_i(&r); mus.kind = rd_i(&r); n = rd_i(&r); mus.n = 0; mus_raw[0] = mus.valid; mus_raw[1] = mus.kind; mus_raw[2] = n;
		for (int k = 0; k < n && !r.bad; k++) {
			int fi = aud_by_path(rd_s(&r));
			if (fi >= 0 && mus.n < 16) mus.files[mus.n++] = fi; else miss++;
		}
		mus.fi = rd_i(&r); mus.fo = rd_i(&r); mus.loop = rd_i(&r); if (!mus.n) mus.valid = 0;
		/* variables: this build's defaults first, then the saved ones by name (persistent.* untouched) */
		for (int i = 0; i < nvar; i++) if (!(is_pers && is_pers[i])) { vars[i] = var_init[i]; var_str[i] = var_str_init[i]; if (var_str_init[i] == 2 || var_str_init[i] == 3) var_list_reset(i); }
		py_run_init();                      /* object defaults (variables the save does not have keep them) */
		gc_lock++;
		if (h.version >= 5 && rd_graph(&r, &miss) < 0) r.bad = 1;
		int *vby = calloc(nstr + 1, 4);
		if (vby) { for (int i = 0; i < nstr; i++) vby[i] = -1; for (int i = 0; i < nvar; i++) if (var_name[i] >= 0 && var_name[i] < nstr) vby[var_name[i]] = i; }
		n = rd_i(&r);
		for (int i = 0; i < n && !r.bad; i++) {
			int sid = sx_find(rd_s(&r)), vi = -1;
			if (sid >= 0) { if (vby) vi = vby[sid]; else for (int k = 0; k < nvar; k++) if (var_name[k] == sid) { vi = k; break; } }
			if (vi >= 0 && is_pers && is_pers[vi]) vi = -1;
			const unsigned char *at = r.p; int ty = rd_c(&r);
			if (ty == 2 || ty == 3) {                       /* v4: lists inline */
				int cnt = rd_i(&r), id = vi >= 0 ? h_new(ty, -1, cnt) : 0;
				for (int k = 0; k < cnt && !r.bad; k++) { int v, t; if (rd_val(&r, &v, &t)) { if (t == 2 || t == 3) { t = 0; v = 0; } if (id) h_push(id, v, t); } else miss++; }
				if (vi >= 0) { vars[vi] = id; var_str[vi] = ty; }
			} else {
				r.p = at; int v, t;
				if (rd_val(&r, &v, &t)) { if (vi >= 0) { vars[vi] = v; var_str[vi] = t; } }
				else if (vi >= 0) miss++;            /* a string this build no longer has: the default stays */
			}
		}
		free(vby); free(gx_list); gx_list = NULL; gx_n = 0; gc_lock--;
		n = rd_i(&r);
		for (int k = 0; k < n && !r.bad; k++) { const char *t = rd_s(&r); if (k < ndyn) { snprintf(str[dyn_sid[k]], 64, "%s", t); } }
		if (!r.bad && r.p + 4 <= r.e && !memcmp(r.p, "AUD1", 4)) {      /* saves before 2026-12-05 end here: audio as before */
			r.p += 4; has_aud = 1;
			int nc = rd_i(&r);
			for (int k = 0; k < nc && !r.bad; k++) { const char *pth = rd_s(&r); int fi = pth[0] ? aud_by_path(pth) : -1; if (k < VN_CLIPS) aud_loop[k] = fi; if (pth[0] && fi < 0) miss++; }
			int nvo = rd_i(&r);
			for (int k = 0; k < nvo && !r.bad; k++) { int fi = aud_by_path(rd_s(&r)); if (fi >= 0 && aud_vn < 16) aud_voice[aud_vn++] = fi; }
			if (!r.bad && r.p + 4 <= r.e && !memcmp(r.p, "SCR1", 4)) {
				r.p += 4; int ns = rd_i(&r);
				for (int k = 0; k < ns && !r.bad; k++) { const char *nm = rd_s(&r); int ly = rd_i(&r); if (k < 16 && !r.bad) { snprintf(scr_rs_name[k], sizeof scr_rs_name[k], "%s", nm); scr_rs_layer[k] = ly; scr_rs_n = k + 1; } }
			}
		}
		free(sx_tab); sx_tab = NULL; aud_old_close();
		if (r.bad) lr_printf("warn", "save %d: truncated", slot);
	} else { free(b); return SV_BAD; }
	free(b);
	vm_frames_clear(); in_focus = in_focus_f = 0; pc = newpc; sp = nsp; memcpy(stack, nstack, sizeof stack); nshown = nsh; atl_base_clear();
	for (int i = 0; i < nshown; i++) own_base(&shown[i]);
	for (int i = 0; i < nshown; i++) shown[i].t0 = now_ms();     /* animations restart */
	nprev = 0; pend_music.valid = 0; voice_n = 0; box_hidden = 0; cut_file = -1; nvl_n = 0; scr_reset(); say_char = say_text = -1; say_keep = 0;
	for (int k = 0; k < scr_rs_n; k++) scr_restore(scr_rs_name[k], scr_rs_layer[k]);
	if (scr_rs_n) lr_printf("load", "screens restored: %d", scr_rs_n);
	scr_rs_n = 0;
	vn_stream_request(VN_VOICE, VN_STOP, NULL, 0, 0, 0, 0);
	if (mus.valid && mus.kind != VN_STOP && mus.n) { mus.kind = VN_PLAY; mus.fi = 300; mus.fo = 300; music_do(&mus); }
	else music_request(VN_STOP, NULL, 0, 0, 300, 0);
	/* movies restart on load (Ren'Py: displayables are rebuilt), with their audio; the sounds of the game left
	 * stop, the saved looping ones start again; the voice of the line the save shows plays again */
	if (movie_active >= 0) { vn_movie_stop(); if (movie_clip) clips_stop(2); movie_clip = 0; movie_active = -1; }
	for (int k = 0; k < VN_CLIPS; k++) clips_stop(k);
	line_voice_n = 0;
	if (has_aud) {
		for (int k = 0; k < VN_CLIPS; k++) if (aud_loop[k] >= 0) clips_play(k, &aud_loop[k], 1, 1);
		if (aud_vn && pc >= 0 && pc < ncode && code[pc] == OP_SAY) { voice_n = aud_vn; memcpy(voice_files, aud_voice, aud_vn * 4); }
	}
	lr_printf("load", "audio: music=%d (saved valid=%d kind=%d n=%d) loops=%d,%d,%d voice=%d%s", mus.valid ? mus.n : 0, mus_raw[0], mus_raw[1], mus_raw[2], aud_loop[0], aud_loop[1], aud_loop[2], voice_n, has_aud ? "" : " (no audio record)");
	set_state(ST_RUN);
	run();
	lr_printf("load", "slot=%d status=%d pc=%d at=%s misses=%d restore_us=%u", slot, st, pc, where, miss, now_us() - t0);
	return SV_OK;
}

/* ------------------------------------------------------------------------------------------------ built-in screens */
static void prefs_load(void) {
	char p[320]; int l; snprintf(p, sizeof p, "%s/prefs.bin", save_dir);
	unsigned char *b = slurp(p, &l);
	if (b && l >= PREFS_V2_SIZE && l <= (int)sizeof(Prefs) && !memcmp(b, "RVP2", 4)) { prefs.cdef = prefs.mdef = prefs.mdz = 0; memcpy(&prefs, b, l); }
	free(b);
	if (prefs.mdef != 1) { prefs.mouse = 1; prefs.mdef = 1; }      /* (mouse mode on by default) */
	if (prefs.cdef != 1) { if (prefs.cps == 60) prefs.cps = -1; prefs.cdef = 1; }  /* the old fixed 60 cps default -> the game's own speed */
	prefs.mouse = prefs.mouse ? 1 : 0; if (prefs.mspeed < 1 || prefs.mspeed > 5) prefs.mspeed = 3;
	if (prefs.mdz < 0 || prefs.mdz > 3) prefs.mdz = 0;
	apply_volumes();
}
static int prefs_dirty; static unsigned prefs_after;   /* prefs_after: a deferred prefs write waits until then */
/* the mouse state for the PSPURP HOME menu's "Mouse cursor" item: <dev>/PSP/PSPURP/renpy-mouse.txt ("on" / "off"),
 * written at start (when it differs) and after every change; the menu toggles it with the Select+R chord */
static int mfile_dirty; static unsigned mfile_after;
static void mouse_file_sync(void) {
	const char *c = strchr(save_dir, ':'); mfile_dirty = 0;
	if (!c || c - save_dir > 8) return;                   /* (host build: no device) */
	char p[64]; snprintf(p, sizeof p, "%.*s/PSP/PSPURP/renpy-mouse.txt", (int)(c - save_dir + 1), save_dir);
	const char *want = prefs.mouse ? "on\n" : "off\n"; int l, n = (int)strlen(want);
	unsigned char *b = slurp(p, &l); int same = b && l == n && !memcmp(b, want, n); free(b);
	if (!same) mfile_dirty = !card_write_file(NULL, p, want, n, 16, "mouse-state") && card_refused;
}
static void mouse_changed(unsigned delay) {      /* prefs.mouse changed: the state file (and with a delay, prefs) follow */
	mfile_dirty = 1; mfile_after = now_ms() + delay;
	if (delay) { prefs_dirty = 1; prefs_after = mfile_after; }
}
static void prefs_save(void) {
	char p[320]; snprintf(p, sizeof p, "%s/prefs.bin", save_dir);
	prefs_dirty = !card_write_file(NULL, p, &prefs, sizeof prefs, sizeof prefs, "prefs") && card_refused;
}
/* writes held back by the critical memory floor (or a sleep), retried from the main loop once memory is back */
static void deferred_writes(void) {
	if (!pend_save.b && !prefs_dirty && !mfile_dirty) return;
	static unsigned tried; unsigned t = now_ms();
	if (t - tried < 1000 || mem_low() || lr_suspended()) return;
	tried = t;
	if (pend_save.b) {
		int ok = card_write_file(pend_save.tmp, pend_save.path, pend_save.b, pend_save.n, CARD_WRITE_CAP, "save (deferred)");
		if (ok || !card_refused) {
			lr_printf("save", "slot=%d deferred write ok=%d", pend_save.slot, ok);
			notice(ok ? "Saved" : "Save failed");
			free(pend_save.b); pend_save.b = NULL;
		}
	}
	if (prefs_dirty && (int)(t - prefs_after) >= 0) prefs_save();
	if (mfile_dirty && (int)(t - mfile_after) >= 0) mouse_file_sync();
}
static void list_add(const char *t, int v) { if (list.n < 16) { snprintf(list.buf[list.n], LISTBUF, "%s", t); list.text[list.n] = list.buf[list.n]; list.val[list.n] = v; list.n++; } }
static void list_reset(int top) { list.n = 0; list.sel = 0; list.top = top; list_gen++; }

static void open_title_now(void);
static void boot_run(int phase, int at) {
	boot_phase = phase; vm_frames_clear(); sp = 0; pc = at; nshown = nprev = 0; say_char = say_text = -1; say_keep = 0;
	lr_printf("note", "boot: %s", phase == 1 ? "splashscreen" : "before_main_menu");
	set_state(ST_RUN);
}
static void boot_next(void) {         /* a special label returned */
	if (boot_phase == 1 && boot_bmm_pc >= 0) { boot_run(2, boot_bmm_pc); return; }
	boot_phase = 0; scr_reset(); open_title_now();
}
static void title_list(void) { list_reset(110); list_add("Start", 1); list_add("Load", 2); list_add("Preferences", 3); list_add("Quit", 4); }
static void open_title(void) {
	if (boot_bmm_pc >= 0 && !boot_phase) { boot_run(2, boot_bmm_pc); return; }
	boot_phase = 0; open_title_now();
}
static void open_title_now(void) {
	title_list();
	nshown = 0; nprev = 0; pend_music.valid = 0; cut_file = -1; line_voice_n = 0;
	for (int k = 0; k < VN_CLIPS; k++) clips_stop(k);
	vn_stream_request(VN_VOICE, VN_STOP, NULL, 0, 0, 0, 0);
	if (mm_music >= 0) music_request(VN_PLAY, &mm_music, 1, 500, 500, 1); else music_request(VN_STOP, NULL, 0, 0, 500, 0);
	set_state(ST_TITLE);
	scr_title();
}
static void open_sys(void) {
	back_state = state;
	list_reset(40);
	list_add("Return", 0); list_add("Save", 1); list_add("Load", 2); list_add("History", 5); list_add("Preferences", 6);
	list_add("Main menu", 3); list_add("Quit", 4);
	set_state(ST_SYS);
}
static int slot_ask;          /* Load: the slot whose question is showing (older version / can't load) */
static void open_slots(int saving, int back) {
	slots_saving = saving; back_state = back; slot_ask = 0;
	list_reset(24);
	for (int i = 1; i <= SLOTS; i++) {
		SaveHdr h; char t[160];
		int st = slot_status(i, &h);
		if (st == SV_EMPTY) snprintf(t, sizeof t, "%d. empty", i);
		else if (st == SV_BAD) snprintf(t, sizeof t, "%d. unreadable save", i);
		else {
			unsigned w = h.when;   /* MMDDhhmm local time (sceRtc) */
			snprintf(t, sizeof t, "%d. %s  %02u-%02u %02u:%02u%s", i, h.where, w / 1000000, w / 10000 % 100, w / 100 % 100, w % 100,
			         st == SV_OK ? "" : st == SV_OLDFMT ? "  (old save)" : "  (older version)");
		}
		list_add(t, i);
	}
	list_add("Back", 0);
	set_state(ST_SLOTS);
}
/* a save that can't resume exactly: the question (or the reason) as rows, then the choices */
static void slot_question(int slot, int st) {
	list_reset(40); slot_ask = slot;
	if (st == SV_OLDER) {          /* the slot list already names the scene */
		list_add("This save is from an older", -1); list_add("version of the game. Continue", -1); list_add("from the start of this scene?", -1);
		list_add("Continue", 1); list_add("Back", 0); list.sel = 3;
	} else {
		if (st == SV_GONE) { list_add("This save is from an older", -1); list_add("version of the game, and its", -1); list_add("scene is no longer in the game.", -1); }
		else if (st == SV_OLDFMT) { list_add("This save was made by an older", -1); list_add("player for another build of", -1); list_add("the game; it can't be loaded.", -1); }
		else list_add("This save file can't be read.", -1);
		list_add("Back", 0); list.sel = list.n - 1;
	}
	set_state(ST_SLOTS);
}
static void prefs_fill(void) {
	int sel = list.sel; char t[96];
	list.n = 0;
	int ci = 0; for (int i = 0; i < NCPS; i++) if (cps_steps[i] == prefs.cps) ci = i;
	if (ci) snprintf(t, sizeof t, "Text speed:  < %s >", cps_names[ci]);
	else if (text_cps()) snprintf(t, sizeof t, "Text speed:  < Game default (%d) >", text_cps());
	else snprintf(t, sizeof t, "Text speed:  < Game default (Instant) >");
	list_add(t, 1);
	snprintf(t, sizeof t, "Auto-forward:  < %s >", afm_names[prefs.afm & 3]); list_add(t, 2);
	snprintf(t, sizeof t, "Music volume:  < %d%% >", prefs.music); list_add(t, 3);
	snprintf(t, sizeof t, "Sound volume:  < %d%% >", prefs.sfx); list_add(t, 4);
	snprintf(t, sizeof t, "Voice volume:  < %d%% >", prefs.voice); list_add(t, 5);
	if (nfvar) { static const char *const tsn[3] = { "Small", "Normal", "Large" }; snprintf(t, sizeof t, "Text size:  < %s >", tsn[prefs.textsize % 3]); list_add(t, 7); }
	snprintf(t, sizeof t, "Mouse cursor (stick):  < %s >", prefs.mouse ? "On" : "Off"); list_add(t, 8);
	if (prefs.mouse) {
		static const char *const dzn[4] = { "Auto", "Medium", "Large", "Largest" };      /* (a worn stick that still moves the cursor) */
		snprintf(t, sizeof t, "Cursor speed:  < %d >", prefs.mspeed); list_add(t, 9);
		snprintf(t, sizeof t, "Stick dead zone:  < %s >", dzn[prefs.mdz & 3]); list_add(t, 10);
	}
	list_add("Back", 0);
	list.sel = sel;
}
static void open_prefs(int back) { back_state = back; list_reset(40); prefs_fill(); set_state(ST_PREFS); }
static void prefs_change(int v, int d) {
	int *vol = v == 3 ? &prefs.music : v == 4 ? &prefs.sfx : v == 5 ? &prefs.voice : NULL;
	if (v == 1) { int ci = 0; for (int i = 0; i < NCPS; i++) if (cps_steps[i] == prefs.cps) ci = i; ci = (ci + NCPS - d) % NCPS; prefs.cps = cps_steps[ci]; }
	else if (v == 2) prefs.afm = (prefs.afm + 4 + d) % 4;
	else if (vol) { *vol += d * 10; if (*vol < 0) *vol = 0; if (*vol > 100) *vol = 100; }
	else if (v == 7) { prefs.textsize = (prefs.textsize + 3 + d) % 3; apply_text_size(); }
	else if (v == 8) { prefs.mouse = !prefs.mouse; m_active = prefs.mouse; m_warp = prefs.mouse; mouse_changed(0); }
	else if (v == 9) prefs.mspeed = 1 + (prefs.mspeed - 1 + 5 + d) % 5;
	else if (v == 10) prefs.mdz = (prefs.mdz + 4 + d) % 4;
	apply_volumes(); prefs_fill();
}
static void go_back(void) {
	if (back_state == ST_TITLE && state == ST_PREFS && scr_title_on) { title_list(); set_state(ST_TITLE); }  /* over the game's own main menu: it stays as it was */
	else if (back_state == ST_TITLE) open_title();
	else if (back_state == ST_SYS) { int b = state; (void)b; state = back_state; open_sys(); }
	else set_state(back_state);
}

/* ------------------------------------------------------------------------------------------------ transitions */
static void render_prev_to_snapshot(void) {
	sceGuStart(GU_DIRECT, gu_list);
	gu_set_fb((void *)SNAP_OFF);
	sceGuClearColor(0xFF000000); sceGuClear(GU_COLOR_BUFFER_BIT);
	draw_scene(prev, nprev);
	sceGuFinish(); sceGuSync(0, 0);
}
static void start_trans(int kind, int d1, int d2, int d3) {
	frame_no++;
	render_prev_to_snapshot();
	{ static int nlog; if (nlog++ < 60) lr_printf("transstart", "kind=%d ms=%d/%d/%d prev=%d new=%d pc=%d", kind & 0xFF, d1, d2, d3, nprev, nshown, pc); }
	tr_kind = kind & 0xFF; tr_color = ((unsigned)kind >> 8) | 0xFF000000; tr_d1 = d1; tr_d2 = d2; tr_d3 = d3; tr_start = now_ms();
	tr_frames = 0; tr_us_sum = 0; tr_us_max = 0; tr_last_us = 0;
	memset(&fs_tr, 0, sizeof fs_tr);
	set_state(ST_TRANS);
}
static void end_trans(void) {
	if (tr_frames > 1) {
		unsigned avg = tr_us_sum / (tr_frames - 1);
		if (tr_us_max > 25000) tr_slow_frames++;
		if ((tr_logged < 12 || tr_us_max > 25000) && lq_ok(&lq_trans, tr_kind)) {
			tr_logged++;
			lr_printf("trans", "kind=%s ms=%d frames=%u avg_frame_us=%u max_frame_us=%u", tr_kind == 1 ? "dissolve" : tr_kind == 4 ? "shake" : tr_kind == 5 ? "move" : "fade",
			          tr_kind == 1 || tr_kind == 4 || tr_kind == 5 ? tr_d1 : tr_d1 + tr_d2 + tr_d3, tr_frames, avg, tr_us_max);
			fstat_log(&fs_tr, "trans");
		}
	}
	interaction();
	set_state(ST_RUN);
}

/* ------------------------------------------------------------------------------------------------ render */
#include "particles.c"
#include "skin.c"
static int box_lines_unused;    /* say box height in lines (menus: just what the caption needs) */
/* say box geometry: top y and height for box_lines lines (the game's textbox grows when our text needs more room) */
static unsigned clip_lines;           /* say pages that did not fit the screen (should stay 0) */
static unsigned fc_cut;               /* screen texts cut to fit their box (our fonts are relatively bigger) */
static int clip_seen = -1;
static int box_h(void) {
	int lh = LH(FD) > LH(say_font_cur) ? LH(FD) : LH(say_font_cur);
	int need = box_lines * lh;
	if (!skin.layout) return need + 12;
	need += skin.dlg_y + 4;
	return need > skin.tb_h ? need : skin.tb_h;
}
static int box_top(void) { int h = box_h(); return skin.layout ? gy + (gh - h) * skin.tb_ya / 1000 : SCR_H - h; }
/* the dialogue column for character c: font, left x, width, text alignment (permil) and top y */
static SayCol say_col(int c, int by) {
	SayCol k; const SayRow *r = say_row(c);
	k.font = r && r->font >= 0 && r->font < MAXFONT && fonts[r->font].n ? fsz(r->font) : FD;
	k.x = skin.layout ? gx + skin.dlg_x : 16; k.w = say_wrap_w; k.y = skin.layout ? by + skin.dlg_y : by + 6;
	k.align = skin.layout ? skin.dlg_xa : 0;
	k.color = skin.layout ? skin.text_col | 0xFF000000 : 0xFFFFFFFF;
	if (r) {
		if (r->align >= 0) k.align = r->align;
		if (r->color) k.color = r->color | 0xFF000000;
		if (r->y != -99999) {          /* placed from the say WINDOW style's geometry, not the box drawn now (its height varies) */
			int wtop = skin.layout ? gy + (gh - skin.tb_h) * skin.tb_ya / 1000 : by;
			k.y = wtop + r->y; if (k.y < gy + 2) k.y = gy + 2;
		}
		if (r->x != -99999) { k.x = gx + r->x; if (r->w > 0) k.w = r->w; if (k.x + k.w > gx + gw - 4) k.x = gx + gw - 4 - k.w; if (k.x < 4) k.x = 4; }
	}
	return k;
}
static float col_x(const SayCol *k, const char *a, const char *b) {
	return k->align ? k->x + (k->w - text_w(&fonts[k->font], a, b)) * k->align / 1000.f : k->x;
}
static void draw_box_bg(int by, int bh) {
	if (skin.layout && skin.textbox < 0) return;          /* the game's say window has no background */
	if (skin.textbox >= 0) {
		FileRec *f = &files[skin.textbox]; float w = f->ow;
		float h = bh, y = by;
		if (skin.tb_ph > 0 && skin.tb_h > 0) {
			if (skin.tb_ph < skin.tb_h) h = (float)skin.tb_ph * bh / skin.tb_h;          /* lower than the window: grows with it (our text is bigger) */
			else if (skin.tb_ph > bh) h = skin.tb_ph;                                    /* higher: covers the text already */
			y += (bh - h) * skin.tb_pya / 1000;
		}
		draw_image_box(skin.textbox, gx + (skin.tb_px == -99999 ? (gw - w) / 2 : skin.tb_px), y, w, h, 0xFFFFFFFF);
	} else fill_rect(0, by, SCR_W, bh, 0xC8180E0E);
}
/* The window grew for our bigger text but its picture did not (draw_box_bg): text of n lines starts lower, up to where the game has
 * it, so a short line stands on the picture and not above it. -> how much lower than the grown window's top */
static int box_slack(int n, int font) {
	int bh = box_h();
	if (!skin.layout || skin.textbox < 0 || skin.tb_h <= 0 || skin.tb_ph < skin.tb_h || bh <= skin.tb_h) return 0;
	int free_ = bh - skin.dlg_y - 4 - n * LH(font), most = (bh - skin.tb_h) * skin.tb_ya / 1000;
	return free_ <= 0 ? 0 : free_ < most ? free_ : most;
}
static void draw_box_str(int c, const char *t) {
	int bh = box_h(), by = box_top();
	draw_box_bg(by, bh);
	SayCol k = say_col(-1, by);
	const char *a[MAXLINES], *b[MAXLINES]; int n = wrap(k.font, t, k.w, a, b);
	if (n > box_lines) n = box_lines;
	k.y += skin.layout && skin.dlg_ya > 0 ? (bh - n * LH(k.font)) * skin.dlg_ya / 1000 : box_slack(n, k.font);
	for (int i = 0; i < box_lines && i < n; i++) draw_line(k.font, col_x(&k, a[i], b[i]), k.y + i * LH(k.font), t, a[i], b[i], 0xFFFFC080, 1);
}
static void set_outline(int c, int who) {   /* outline for character c's dialogue (who=0) or name (who=1) */
	text_outline = 0; text_outline_col = 0xFF000000;
	const TxOutline *rows[2] = { ntxst > 0 ? &txst[0] : NULL, c >= 0 && c + 1 < ntxst ? &txst[c + 1] : NULL };
	for (int i = 0; i < 2; i++) {
		const TxOutline *r = rows[i]; if (!r) continue;
		int sz = who ? r->who : r->what; if (sz == 255) continue;
		text_outline = sz; text_outline_col = who ? r->who_col : r->what_col;
	}
}
/* side image: the "side <image> <attrs>" entry best matching the character's last say attributes, bottom left */
static void draw_side(int c) {
	if (c < 0 || c >= nside || side[c][0] < 0 || side[c][0] >= ntag || side[c][1] < 0) return;
	Tag *t = &tags[side[c][0]]; char key[96];
	snprintf(key, sizeof key, "%s%s%s", str[side[c][1]], side_attr[c][0] ? " " : "", side_attr[c]);
	int best = -1, bscore = -1;
	for (int j = 0; j < t->n; j++) {
		const char *a = str[t->e[j].attr];
		if (!strcmp(a, key)) { best = j; break; }
		if (strncmp(a, str[side[c][1]], strlen(str[side[c][1]]))) continue;
		int sc = 0; char w[64]; const char *q = side_attr[c];
		while (*q) { int l = 0; while (*q && *q != ' ' && l < 63) w[l++] = *q++; w[l] = 0; while (*q == ' ') q++; if (strstr(a, w)) sc++; }
		if (sc > bscore) { bscore = sc; best = j; }
	}
	if (best < 0) return;
	int f = ent_file(t->e[best].file); if (f < 0) return; FileRec *fr = &files[f];
	if (fr->kind != 0) return;
	Tex *tx = get_tex(f); if (!tx) return;
	draw_tex(tx, gx + fr->ox, gy + gh - fr->oh + fr->oy, 1.f, 0xFFFFFFFF);
}
/* NVL mode: the page of nvl-character lines on a dark full-screen window; the newest one types */
static void draw_nvl(void) {
	fill_rect(0, 0, SCR_W, SCR_H, 0xB8000000);
	int lh = LH(FD), y = 8, first = 0, wmax = SCR_W - 48;
	int hts[24];
	for (int i = 0; i < nvl_n; i++) {
		static char tm[2048]; const char *a[MAXLINES], *b[MAXLINES]; int n = nlines;
		if (i != nvl_n - 1) { expand(str[nvl_t[i]], tm, sizeof tm); n = wrap(FD, tm, wmax, a, b); }
		hts[i] = n * lh + 4;
	}
	int tot = 0; for (int i = nvl_n - 1; i >= 0; i--) { if (tot + hts[i] > SCR_H - 16) { first = i + 1; break; } tot += hts[i]; }
	for (int i = first; i < nvl_n; i++) {
		int c = nvl_c[i]; set_outline(c, 0);
		const char *nm = c >= 0 && c < nchar && chars[c].name >= 0 ? xs(chars[c].name) : "";
		int nx = 16; if (*nm) { draw_text(FN, 16, y, nm, NULL, chars[c].color | 0xFF000000, 1); nx = 16; y += LH(FN); }
		if (i == nvl_n - 1) {
			const char *lim = state == ST_SAY ? say_lim() : say_buf + strlen(say_buf);
			for (int l = 0; l < nlines; l++) {
				if (ls[l] >= lim && !(ls[l] == lim && le[l] == lim)) break;
				draw_line(FD, nx + 8, y + l * lh, say_buf, ls[l], le[l] < lim ? le[l] : lim, 0xFFFFFFFF, 1);
			}
			y += nlines * lh + 4;
		} else {
			static char t[2048]; const char *a[MAXLINES], *b[MAXLINES]; expand(str[nvl_t[i]], t, sizeof t);
			int n = wrap(FD, t, wmax, a, b);
			for (int l = 0; l < n; l++) draw_line(FD, nx + 8, y + l * lh, t, a[l], b[l], 0xFFE0E0E0, 1);
			y += n * lh + 4;
		}
	}
	text_outline = 0;
}
static int afm_mode(void) {         /* the PSP setting, else medium speed while the game turned auto-forward on */
	if (prefs.afm) return prefs.afm;
	if (afm_var == -2) afm_var = var_by_name("preferences.afm_enable");
	return afm_var >= 0 && afm_var < nvar && vars[afm_var] && !var_str[afm_var] ? 2 : 0;
}
static void draw_box(int c, int text) {
	if (say_scr(c) >= 0 && text == say_text && scr_find(cscr[c][0]) >= 0) return;     /* its own say screen shows it */
	if (c >= 0 && c < nchar && chars[c].nvl && nvl_scr >= 0 && text == say_text && scr_find(nvl_scr) >= 0) return;
	if (c >= 0 && c < nchar && chars[c].nvl && text == say_text && nvl_n) { draw_nvl(); return; }
	int bh = box_h(), by = box_top();
	SayCol k = say_col(c, by); unsigned tc = k.color;
	draw_box_bg(by, bh);
	int first = by + skin.dlg_y;                              /* where the text starts: the name stays above */
	if (text >= 0 && ((skin.layout && skin.dlg_ya > 0) || box_slack(0, k.font) > 0)) {
		int npg;
		if (text == say_text && state != ST_MENU && (state == ST_SAY || back_state == ST_SAY)) { npg = nlines - say_page * say_ps; if (npg > say_ps) npg = say_ps; }
		else { const char *a[MAXLINES], *b[MAXLINES]; npg = wrap(k.font, text == menu_caption ? menu_cap_text() : xs(text), k.w, a, b); if (npg > box_lines) npg = box_lines; }
		const SayRow *r = say_row(c); int own = r && r->y != -99999;
		if (skin.dlg_ya > 0) { if (!own) first = k.y = by + (bh - npg * LH(k.font)) * skin.dlg_ya / 1000; }
		else { int low = box_slack(npg, k.font); by += low; bh -= low; first += low; if (!own) k.y += low; }
	}
	draw_side(c);
	if (c >= 0 && c < nchar && chars[c].name >= 0) {
		const char *nm = xs(chars[c].name);
		if (*nm && (chars[c].color >> 24)) {          /* a fully transparent name colour hides the name (who_color #rrggbb00) */
			set_outline(c, 1);
			const SayRow *r = say_row(c); int fn = r && r->who_font >= 0 && r->who_font < MAXFONT && fonts[r->who_font].n ? r->who_font : FN;
			if (skin.layout) {
				const int *bd = skin.nb; float tw = text_w(&fonts[fn], nm, NULL);
				float w = skin.nb_w > tw + bd[0] + bd[2] ? skin.nb_w : tw + bd[0] + bd[2], h = LH(fn) + bd[1] + bd[3];
				float x = gx + skin.name_x - w * skin.name_xa / 1000.f, y = by + skin.name_y;
				if (x + w <= 0 || x >= SCR_W) goto no_name;               /* the game puts its name box off screen: hidden */
				if (y + h > first && skin.name_y >= 0) y = first - h;                       /* keep it off the first line */
				if (skin.namebox >= 0) draw_frame(skin.namebox, x, y, w, h, bd, 0xFFFFFFFF);
				if (x < 2) x = 2; if (x + w > SCR_W - 2) x = SCR_W - 2 - w;
				draw_text(fn, x + bd[0], y + bd[1], nm, NULL, chars[c].color | 0xFF000000, 1);
				no_name:;
			} else {
				int nw = text_w(&fonts[FN], nm, NULL) + 16;
				fill_rect(8, by - LH(FN) - 2, nw, LH(FN) + 2, 0xC8180E0E);
				draw_text(FN, 16, by - LH(FN) + 1, nm, NULL, chars[c].color | 0xFF000000, 1);
			}
		}
	}
	set_outline(c, 0);
	if (text == say_text && state != ST_MENU && (state == ST_SAY || back_state == ST_SAY)) {
		const char *lim = state == ST_SAY ? say_lim() : say_buf + strlen(say_buf);
		{	/* on-screen guard: a page that would run past the bottom slides up */
			int npg = nlines - say_page * say_ps; if (npg > say_ps) npg = say_ps;
			if (npg > 0 && k.y + npg * LH(k.font) > SCR_H - 2) { k.y = SCR_H - 2 - npg * LH(k.font); if (k.y < 2) k.y = 2; }
		}
		for (int i = 0; i < say_ps && say_page * say_ps + i < nlines; i++) {
			int l = say_page * say_ps + i;
			if (ls[l] >= lim && !(ls[l] == lim && le[l] == lim)) break;
			draw_line(k.font, col_x(&k, ls[l], le[l]), k.y + i * LH(k.font), say_buf, ls[l], le[l] < lim ? le[l] : lim, tc, 1);
			if (k.y + (i + 1) * LH(k.font) > SCR_H + 2 && clip_seen != say_text * 64 + say_page) { clip_seen = say_text * 64 + say_page; clip_lines++; }
		}
		if ((lim >= page_end() || say_hold) && ((now_ms() / 400) & 1)) fill_rect(SCR_W - 16, by + bh - 10, 6, 6, tc);
		if (afm_mode()) draw_text(FU, SCR_W - 50, by + 2, "Auto", NULL, 0xA0FFFFFF, 0);
	} else if (text >= 0) {
		const char *a[MAXLINES], *b[MAXLINES]; const char *t = text == menu_caption ? menu_cap_text() : xs(text); int n = wrap(k.font, t, k.w, a, b);
		const SayRow *r = say_row(c); int free_ = r && r->y != -99999, nmax = free_ ? n : box_lines;      /* free text shows whole */
		if (free_ && n > 0 && k.y + n * LH(k.font) > SCR_H - 2) { k.y = SCR_H - 2 - n * LH(k.font); if (k.y < 2) k.y = 2; }
		for (int i = 0; i < nmax && i < n; i++) draw_line(k.font, col_x(&k, a[i], b[i]), k.y + i * LH(k.font), t, a[i], b[i], tc, 1);
	}
	text_outline = 0;
}
static int list_trunc;   /* the selected item did not fit its button */
static void draw_text_fit(int fi, float x, float y, const char *t, int maxw, unsigned color) {
	const char *e = t, *q = t; float w = 0; int ell = text_w(&fonts[fi], "...", NULL);
	if (text_w(&fonts[fi], t, NULL) <= maxw) { draw_text(fi, x, y, t, NULL, color, 1); return; }
	while (*q) { const char *c0 = q; const Glyph *g = glyph(&fonts[fi], utf8(&q)); w += glyph_adv(&fonts[fi], g, NULL); if (w + ell > maxw) { e = c0; break; } e = q; }
	draw_text(fi, x, y, t, e, color, 1);
	draw_text(fi, x + text_w(&fonts[fi], t, e), y, "...", NULL, color, 1);
}
/* lists: title / system menu / slots / preferences. With the game's GUI: text buttons in its menu font and
 * idle/hover colours at gui.navigation_xpos (the template's navigation column); else boxed buttons. */
static int keep_first, list_scrolls;   /* mouse: the rows stay put while hovered (centring on the hovered row would move it away); the list has more rows than fit */
static void draw_list(void) {
	int themed = skin.layout || skin.ch_idle >= 0;
	int ih = LH(FU) + (themed ? 4 : 6), gap = themed ? 2 : 3, n = list.n;
	int top = list.top >= 0 ? list.top : 4;
	int rows = (SCR_H - 4 - top) / (ih + gap); if (rows < 1) rows = 1;
	int first = 0;
	if (n > rows) {
		if (m_on() && mh_gen == list_gen) { first = keep_first; if (list.sel < first) first = list.sel; if (list.sel >= first + rows) first = list.sel - rows + 1; }
		else first = list.sel - rows / 2;
		if (first < 0) first = 0; if (first > n - rows) first = n - rows;
	}
	keep_first = first; list_scrolls = n > rows;
	int shown_n = n < rows ? n : rows, y = top;
	list_trunc = 0;
	if (themed && list.top >= 100) {                   /* title: centred vertically like the template's navigation */
		int th = shown_n * (ih + gap); y = gy + (gh - th) / 2; if (y < 4) y = 4;
	}
	for (int i = first; i < first + shown_n; i++) {
		const char *t = list.text[i];
		int w = text_w(&fonts[FU], t, NULL), bw = 300, x = (SCR_W - bw) / 2;
		if (themed) {
			int nx = gx + skin.nav_x; if (nx + w > SCR_W - 8) nx = SCR_W - 8 - w; if (nx < 8) nx = 8;
			if (list.top < 100) nx = 24;                   /* game menus: a left column under the heading */
			int sel = i == list.sel; unsigned c = sel ? focus_text_col(skin.hover_col, skin.idle_col) | 0xFF000000 : skin.idle_col | 0xFF000000;
			if (sel) { fill_rect(nx - 6, y - 1, w + 12, ih, focus_plate(c, 0x60000000)); focus_ring(nx - 6, y - 1, w + 12, ih); }
			mhit_add(nx - 6, y - 1, (w > SCR_W - nx - 8 ? SCR_W - nx - 8 : w) + 12, ih + gap, i);
			draw_text_fit(FU, nx, y + 1, t, SCR_W - nx - 8, c);
		} else {
			if (i == list.sel) fill_rect(x - 2, y - 2, bw + 4, ih + 4, 0xFFFFFFFF);    /* focus ring */
			mhit_add(x, y - gap / 2, bw, ih + gap, i);
			fill_rect(x, y, bw, ih, i == list.sel ? 0xF0B07838 : 0xD0201010);
			int tw = w > bw - 20 ? bw - 20 : w;
			draw_text_fit(FU, (SCR_W - tw) / 2, y + 3, t, bw - 20, i == list.sel ? 0xFFFFFFFF : 0xFFD0D0D0);
		}
		y += ih + gap;
	}
	if (n > rows) {                       /* scroll bar */
		int th = shown_n * (ih + gap) - gap, bh = th * rows / n; if (bh < 8) bh = 8;
		fill_rect(SCR_W - 30, top, 4, th, 0x60FFFFFF);
		fill_rect(SCR_W - 30, top + (th - bh) * first / (n - rows), 4, bh, 0xFFFFFFFF);
	}
}

/* area of the text recorded this frame that a panel at x..x+w, top..bottom would cover; *must = caption text area */
static long choice_cover(int x, int w, int top, int bottom, int *must) {
	long a = 0; int m = 0;
	for (int i = 0; i < ntxr; i++) {
		int x0 = txr[i].x0 > x - 3 ? txr[i].x0 : x - 3, x1 = txr[i].x1 < x + w + 3 ? txr[i].x1 : x + w + 3;
		int y0 = txr[i].y0 > top ? txr[i].y0 : top, y1 = txr[i].y1 < bottom ? txr[i].y1 : bottom;
		if (x1 <= x0 || y1 <= y0) continue;
		a += (long)(x1 - x0) * (y1 - y0); if (txr[i].p == 2) m += (x1 - x0) * (y1 - y0);
	}
	if (must) *must = m;
	return a;
}
/* script choice menus: rows (wrapped to 2 lines), scrolling with a bar when they do not fit; the say box below
 * only when the menu has a caption line. With the game's GUI: its choice_idle/hover Frames, width and colours. */
static void draw_choices(int caption) {
	int themed = skin.ch_idle >= 0;
	int lh = LH(FC), gap = themed ? (skin.ch_sp > 2 ? skin.ch_sp : 2) : 3, n = list.n;
	int pad_t = themed ? skin.chb[1] : 3, pad_b = themed ? skin.chb[3] : 3;
	int bottom = caption ? box_top() - (skin.layout && skin.name_y < 0 ? -skin.name_y : LH(FN)) - 4 : SCR_H - 6, top = 6;
	int rw = themed ? skin.ch_w : SCR_W - 28 - 8;
	if (themed && rw < 300) rw = 300;
	if (rw > SCR_W - 20) rw = SCR_W - 20;
	int rx = (SCR_W - rw) / 2 - (themed ? 0 : 4), padl = themed ? skin.chb[0] : 10, padr = themed ? skin.chb[2] : 10;
	if (themed && skin.choice_x >= 0) {            /* the game's choice screen places its column: keep its side of the screen */
		int w = skin.choice_w; if (w < 220) w = 220; if (w > SCR_W - 16) w = SCR_W - 16;
		int cx = gx + skin.choice_x + skin.choice_w / 2;         /* the column's centre in the game */
		rw = w; rx = cx - rw / 2; if (rx + rw > SCR_W - 10) rx = SCR_W - 10 - rw; if (rx < 6) rx = 6;
		if (padl < 6) padl = 6; if (padr < 6) padr = 6;
	}
	int at_bottom = 0;
	{	/* keep clear of the text on screen: the game's place when the readable panel covers no text there; else
		 * the largest text-free area at least 45% of the screen wide (bands between text rows at full width, or the
		 * columns beside it); else the spot covering the least text (the caption weighs most). Rows scroll. */
		int need = 2 * lh + pad_t + pad_b, minw = SCR_W * 45 / 100;
		if (choice_cover(rx, rw, top, bottom, NULL)) {
			bottom = SCR_H - 6;                       /* moving anyway: the whole screen below the text counts (the box's text is in txr) */
			int L = 6, R = SCR_W - 10, ba = 0, bx = 0, bw = 0, bt = 0, bb = 0;
			int ys[TXR_MAX], ye[TXR_MAX], k = 0, xmin = SCR_W, xmax = 0;
			for (int i = 0; i < ntxr; i++) if (txr[i].y1 > top && txr[i].y0 < bottom && txr[i].x1 > L && txr[i].x0 < R) {
				ys[k] = txr[i].y0 - 4; ye[k] = txr[i].y1 + 4; k++;
				if (txr[i].x0 < xmin) xmin = txr[i].x0; if (txr[i].x1 > xmax) xmax = txr[i].x1;
			}
			for (int i = 1; i < k; i++) for (int j = i; j > 0 && ys[j] < ys[j - 1]; j--) {     /* by top edge */
				int t = ys[j]; ys[j] = ys[j - 1]; ys[j - 1] = t; t = ye[j]; ye[j] = ye[j - 1]; ye[j - 1] = t; }
			#define CAND(x_, w_, t_, b_) do { int a_ = (w_) * ((b_) - (t_)); \
				if ((w_) >= minw && (b_) - (t_) >= need && a_ > ba) { ba = a_; bx = x_; bw = w_; bt = t_; bb = b_; } } while (0)
			int y = top;                              /* full-width bands between the text rows */
			for (int i = 0; i <= k; i++) {
				int e = i < k ? ys[i] : bottom; if (e > bottom) e = bottom;
				CAND(L, R - L, y, e);
				if (i < k && ye[i] > y) y = ye[i];
			}
			CAND(L, xmin - 4 - L, top, bottom);       /* full-height columns beside the text */
			CAND(xmax + 4, R - xmax - 4, top, bottom);
			#undef CAND
			if (ba) { at_bottom = bt > top; rx = bx; rw = bw; top = bt; bottom = bb; }
			else {                                    /* covering something is unavoidable: the spot covering the least */
				long best = -1; int x0 = rx + (rw - minw) / 2, px = x0, bd = 0;
				for (int x = L; x + minw <= R; x += 2) {
					int must; long c = choice_cover(x, minw, top, bottom, &must) + (long)must * 1000000L;
					int d = x > x0 ? x - x0 : x0 - x;
					if (best < 0 || c < best || (c == best && d < bd)) { best = c; px = x; bd = d; }
				}
				rw = minw; rx = px;
			}
		}
		if (rx < 6) rx = 6; if (rx + rw > SCR_W - 10) rx = SCR_W - 10 - rw;
	}
	int maxw = rw - padl - padr;
	if (pad_t < 2) pad_t = 2; if (pad_b < 3) pad_b = 3;
	/* every row laid out once, in full, with the same metrics focused or not (focus = highlight only) */
	static const char *a[16][MAXLINES], *b[16][MAXLINES]; static int nl[16];
	int hgt[16], avail = bottom - top;
	for (int i = 0; i < n; i++) {
		nl[i] = wrap(FC, list.text[i], maxw, a[i], b[i]); if (nl[i] < 1) nl[i] = 1;
		int maxl = (avail - pad_t - pad_b) / lh; if (maxl < 1) maxl = 1;
		int full = nl[i];
		if (nl[i] > maxl) nl[i] = maxl;                     /* a row never taller than the panel */
		{   /* check: the drawn lines reach the end of the option's text (counted in lastrun as choice_cut) */
			const char *e = b[i][nl[i] - 1]; while (*e == ' ' || *e == '\n' || *e == MK) { if (*e == MK) e = mk_step(e, NULL); else e++; }
			if ((*e || full != nl[i]) && choice_cut_seen != list.val[i]) { choice_cut_seen = list.val[i]; choice_cut++; lr_printf("warn", "choice text not fully shown (%d of %d lines): %.40s", nl[i], full, list.text[i]); }
		}
		hgt[i] = nl[i] * lh + pad_t + pad_b;
	}
	int all = 0; for (int i = 0; i < n; i++) all += hgt[i] + gap;
	all -= gap;
	/* scroll window: moves only when the focus would leave it; the focused row is always wholly inside */
	if (choice_first > list.sel) choice_first = list.sel;
	if (choice_first < 0 || choice_first >= n) choice_first = 0;
	for (;;) {
		int h = 0; for (int i = choice_first; i <= list.sel; i++) h += hgt[i] + (i > choice_first ? gap : 0);
		if (h <= avail || choice_first >= list.sel) break;
		choice_first++;
	}
	int first = choice_first, last = first, used = 0;
	while (last < n && used + hgt[last] <= avail) used += hgt[last++] + gap;
	if (last <= list.sel) last = list.sel + 1;
	int scrolling = first > 0 || last < n;
	int panel_h = scrolling ? avail : all;                  /* stable: the whole menu, or the whole space */
	if (!scrolling) top += at_bottom ? avail - all : (avail - all) / 2;   /* everything fits: centre (moved below text: at the bottom) */
	if (!themed) fill_rect(rx - 6, top - 4, rw + 12 + 8, panel_h + 8, 0xF00C0808);          /* opaque panel */
	if (themed && skin.choice_bd >= 0) draw_image_box(skin.choice_bd, gx, gy, gw, gh, 0xFFFFFFFF);   /* the game's backdrop */
	if (themed && !(skin.chb[0] | skin.chb[1] | skin.chb[2] | skin.chb[3]))       /* borderless text buttons: a subtle panel for contrast */
		fill_rect(rx - 4, top - 3, rw + 8, panel_h + 6, 0x80000000);
	int y = top;
	list_trunc = 0;
	for (int i = first; i < last; i++) {
		int sel = i == list.sel;
		mhit_add(rx, y, rw, hgt[i] + gap, i);
		unsigned tc = themed ? (sel ? focus_text_col(skin.ch_hover_col, skin.ch_idle_col) : skin.ch_idle_col) | 0xFF000000 : sel ? 0xFFFFFFFF : 0xFFD8D0D0;
		if (themed) {
			if (sel && skin.ch_hover < 0 && skin.ch_idle < 0 && focus_plate(tc, 0) >> 24)   /* no button pictures: text on our panel */
				fill_rect(rx, y, rw, hgt[i], focus_plate(tc, 0));
			draw_frame(sel && skin.ch_hover >= 0 ? skin.ch_hover : skin.ch_idle, rx, y, rw, hgt[i], skin.chb, 0xFFFFFFFF);
			if (sel) focus_ring(rx, y, rw, hgt[i]);
		} else {
			fill_rect(rx, y, rw, hgt[i], sel ? 0xFFB07838 : 0xFF2A1C1C);
			if (sel) fill_rect(rx, y, 3, hgt[i], 0xFFFFFFFF);
		}
		for (int k = 0; k < nl[i]; k++) {
			float tx = rx + padl;
			if (themed && skin.ch_xa) tx += (maxw - text_w(&fonts[FC], a[i][k], b[i][k])) * skin.ch_xa / 1000.f;
			draw_line(FC, tx, y + pad_t + k * lh, list.text[i], a[i][k], b[i][k], tc, !themed);
		}
		y += hgt[i] + gap;
	}
	if (scrolling) {                     /* scroll bar + arrows */
		int bx = SCR_W - 8, th = panel_h, shown_n = last - first, bh = th * shown_n / n; if (bh < 10) bh = 10;
		fill_rect(bx, top, 4, th, 0x60FFFFFF);
		fill_rect(bx, top + (n > shown_n ? (th - bh) * first / (n - shown_n) : 0), 4, bh, 0xFFFFFFFF);
		if (first > 0) draw_text(FU, bx - 2, top - 6, "^", NULL, 0xFFFFFFFF, 1);
		if (last < n) draw_text(FU, bx - 1, top + th - 10, "v", NULL, 0xFFFFFFFF, 1);
	}
}
static void draw_history(void) {
	fill_rect(0, 0, SCR_W, SCR_H, 0xE0100808);
	draw_text(1, 12, 4, "History  (Up/Down scroll, Circle / Square back)", NULL, 0xFFFFFFFF, 1);
	int y = SCR_H - 8, lh = fonts[0].size + 4;
	for (int k = hist_scroll; k < nhist && y > 26; k++) {
		int e = (hist_head - 1 - k + HIST * 2) % HIST;
		static char t[2048]; const char *a[MAXLINES], *b[MAXLINES];
		expand(str[hist[e].text], t, sizeof t);
		int n = wrap(0, t, SCR_W - 40, a, b);
		const char *nm = hist[e].c >= 0 && hist[e].c < nchar && chars[hist[e].c].name >= 0 ? xs(chars[hist[e].c].name) : "";
		int h = n * lh + (*nm ? lh : 0) + 6;
		y -= h;
		if (y < 26) break;
		int yy = y;
		if (*nm) { draw_text(1, 16, yy, nm, NULL, chars[hist[e].c].color | 0xFF000000, 1); yy += lh; }
		for (int i = 0; i < n; i++) draw_line(0, 24, yy + i * lh, t, a[i], b[i], 0xFFE0E0E0, 1);
	}
}

/* the mouse cursor: a classic arrow, drawn 1:1 at whole pixels (B outline, W fill) */
static void draw_cursor(void) {
	static const char *const art[17] = {
		"B", "BB", "BWB", "BWWB", "BWWWB", "BWWWWB", "BWWWWWB", "BWWWWWWB", "BWWWWWWWB", "BWWWWWWWWB",
		"BWWWWWBBBBB", "BWWBWWB", "BWB BWWB", "BB  BWWB", "B    BWWB", "     BWWB", "      BB" };
	static unsigned px[16 * 17] __attribute__((aligned(16))); static int made;
	if (!made) {
		for (int y = 0; y < 17; y++) for (int x = 0; x < 16; x++) {
			char c = x < (int)strlen(art[y]) ? art[y][x] : ' ';
			px[y * 16 + x] = c == 'B' ? 0xFF000000 : c == 'W' ? 0xFFFFFFFF : 0;
		}
		sceKernelDcacheWritebackRange(px, sizeof px); made = 1;
	}
	blit(px, GU_PSM_8888, 16, 17, 16, (int)m_x, (int)m_y, 16, 17, 0xFFFFFFFF, 0);
}
static void render(void) {
	frame_no++; ntxr = 0; txr_prio = 0; nmh = 0;
	void *buf = pspurp_flip_next_draw(&flip);
	sceGuStart(GU_DIRECT, gu_list);
	gu_set_fb(pspurp_flip_vram_off(buf));
	sceGuClearColor(0xFF000000); sceGuClear(GU_COLOR_BUFFER_BIT);
	int over = state == ST_SYS || state == ST_SLOTS || state == ST_PREFS || state == ST_HISTORY;
	int title = state == ST_TITLE || (over && back_state == ST_TITLE);
	if (title) {
		if (mm_bg >= 0 && (files[mm_bg].kind == 5 || files[mm_bg].kind == 6)) {
			draw_movie_file(mm_bg, gx, gy, (float)gw / files[mm_bg].ow, 0xFFFFFFFF, 0);
		}
		else if (mm_bg >= 0) { Tex *t = get_tex(mm_bg); if (t) draw_tex(t, gx, gy, (float)gw / files[mm_bg].ow, 0xFFFFFFFF); }
		const char *nm = str[game_name];
		if (skin.ov_main >= 0) draw_image_box(skin.ov_main, gx, gy, gw, gh, 0xFFFFFFFF);
		if (mm_bg < 0) draw_text(FN, (SCR_W - text_w(&fonts[FN], nm, NULL)) / 2, 40, nm, NULL, 0xFFFFFFFF, 1);
		if (state == ST_TITLE) { if (scr_title_on) scr_draw(); else draw_list(); }
	} else {
		int cut = cut_file >= 0 && (state == ST_MOVIE || (over && back_state == ST_MOVIE));
		if (cut) {                           /* cutscene: letterboxed, aspect kept */
			FileRec *fr = &files[cut_file]; float z = (float)SCR_W / fr->ow; if (fr->oh * z > SCR_H) z = (float)SCR_H / fr->oh;
			movie_want = cut_file;
			draw_movie_file(cut_file, (SCR_W - fr->ow * z) / 2, (SCR_H - fr->oh * z) / 2, z, 0xFFFFFFFF, 0);
		} else {
			if (state == ST_TRANS && tr_kind == 5) { unsigned e = now_ms() - tr_start; move_t = tr_d1 > 0 ? (float)e / tr_d1 : 1; if (move_t > 1) move_t = 1; move_warp = tr_d2; }
			if (state == ST_TRANS && tr_kind == 4) {    /* shake: 100 ms period, the amplitude dies out over the duration */
				unsigned e = now_ms() - tr_start; float k = tr_d1 > 0 ? 1.f - (float)e / tr_d1 : 0; if (k < 0) k = 0;
				float w = sinf((float)e * 6.2832f / 100.f) * (0.5f + 0.5f * k);
				shake_x = tr_d2 * w; shake_y = tr_d3 * w;
			}
			{ unsigned t0 = now_us(); draw_scene(shown, nshown); fc.scene += now_us() - t0; } shake_x = shake_y = 0;
			if (say_keep && say_text >= 0 && (state == ST_SCREEN || state == ST_PAUSE)) draw_box(say_char, say_text);   /* under the called screen */
			txr_prio = 1; scr_draw(); txr_prio = 0;
		}
		move_t = 1;
		if (state == ST_TRANS && tr_kind != 4 && tr_kind != 5) {
			unsigned e = now_ms() - tr_start;
			if (tr_kind == 1) {
				int a = tr_d1 > 0 ? 255 - (int)(e * 255 / tr_d1) : 0; if (a < 0) a = 0;
				blit_rgb = 1; blit((void *)(0x04000000 + SNAP_OFF), GU_PSM_8888, SCR_W, SCR_H, BUF_W, 0, 0, SCR_W, SCR_H, (unsigned)a << 24 | 0xFFFFFF, 0); blit_rgb = 0;   /* VRAM alpha = stencil: use the vertex alpha */
			} else {
				if (e < (unsigned)tr_d1) {
					blit_rgb = 1; blit((void *)(0x04000000 + SNAP_OFF), GU_PSM_8888, SCR_W, SCR_H, BUF_W, 0, 0, SCR_W, SCR_H, 0xFFFFFFFF, 0); blit_rgb = 0;   /* VRAM alpha = stencil: use the vertex alpha */
					fill_rect(0, 0, SCR_W, SCR_H, (tr_color & 0xFFFFFF) | (unsigned)(e * 255 / (tr_d1 ? tr_d1 : 1)) << 24);
				} else if (e < (unsigned)(tr_d1 + tr_d2)) fill_rect(0, 0, SCR_W, SCR_H, tr_color);
				else { int a = tr_d3 > 0 ? 255 - (int)((e - tr_d1 - tr_d2) * 255 / tr_d3) : 0; if (a < 0) a = 0; fill_rect(0, 0, SCR_W, SCR_H, (tr_color & 0xFFFFFF) | (unsigned)a << 24); }
			}
		}
		int st = over ? back_state : state;
		if (over && back_state == ST_SYS) st = ST_SAY;
		if (st == ST_SAY && !(box_hidden && state == ST_SAY)) draw_box(say_char, say_text);
		if (st == ST_MENU) {
			int cap = menu_caption >= 0 && *menu_cap_text();
			if (state == ST_MENU) {              /* caption box only as tall as its text: more room for the choices */
				const char *a2[MAXLINES], *b2[MAXLINES];
				SayCol kc = say_col(menu_caption_char, 0);
				int nlc = cap ? wrap(kc.font, menu_cap_text(), kc.w, a2, b2) : 1;     /* the caption alone, in its speaker's column: stable per menu */
				box_lines = nlc < 1 ? 1 : nlc > BOX_LINES ? BOX_LINES : nlc;
				{ const SayRow *r = say_row(menu_caption_char); if (r && r->y != -99999) box_lines = 1; }   /* free text: not in the box */
			}
			txr_prio = 2;                        /* the caption first: the choice panel keeps clear of its text */
			if (cap) draw_box(menu_caption_char, menu_caption);
			txr_prio = 0;
			if (state == ST_MENU) draw_choices(cap);
			box_lines = BOX_LINES;
		}
		if (state == ST_INPUT) draw_input();
		if (state == ST_END) { const char *t = "The End"; draw_text(FN, (SCR_W - text_w(&fonts[FN], t, NULL)) / 2, 120, t, NULL, 0xFFFFFFFF, 1); }
	}
	if (state == ST_SYS || state == ST_SLOTS || state == ST_PREFS) {
		if (skin.gm_bg >= 0) {                /* the game's game_menu background + overlay */
			draw_image_box(skin.gm_bg, gx, gy, gw, gh, 0xFFFFFFFF);
			if (skin.ov_game >= 0) draw_image_box(skin.ov_game, gx, gy, gw, gh, 0xFFFFFFFF);
		} else fill_rect(0, 0, SCR_W, SCR_H, 0x90000000);
		const char *h = state == ST_SYS ? "Menu" : state == ST_PREFS ? "Preferences  (Left/Right change)" : slots_saving ? "Save" : "Load";
		draw_text(FN, 16, 6, h, NULL, skin.gm_bg >= 0 ? skin.accent | 0xFF000000 : 0xFFFFFFFF, 1);
		draw_list();
	}
	if (state == ST_HISTORY) draw_history();
	if (notice_until && (int)(notice_until - now_ms()) > 0) {   /* "Not saved - low memory" / "Saved" */
		int w = text_w(&fonts[FU], notice_txt, NULL), h = LH(FU);
		if (w > SCR_W - 36) w = SCR_W - 36;       /* (a long one, e.g. a link: cut with "...") */
		fill_rect(SCR_W - w - 18, 4, w + 12, h + 6, 0xC0000000);
		draw_text_fit(FU, SCR_W - w - 12, 7, notice_txt, w, 0xFFFFFFFF);
	} else notice_until = 0;
	if (m_on() && state != ST_MOVIE) draw_cursor();
	{ unsigned t0 = now_us(); sceGuFinish(); sceGuSync(0, 0); fc.sync += now_us() - t0; }
	pspurp_flip_present(&flip, buf);
	movie_sync();
	if (state == ST_TRANS) {
		unsigned t = now_us();
		if (tr_last_us) { unsigned d = t - tr_last_us; tr_us_sum += d; if (d > tr_us_max) tr_us_max = d; }
		tr_last_us = t; tr_frames++;
	}
}

/* ------------------------------------------------------------------------------------------------ input */
static unsigned pad_now, pad_prev, rep_t; static int pad_ly = 128;
static unsigned m_eat;        /* mouse: buttons pressed() ignores this frame (a click on nothing, a click a button took) */
static int pressed(unsigned b) { return (pad_now & b & ~m_eat) && !(pad_prev & b); }
/* mouse mode: the stick moves the cursor. A worn stick rests off centre and jitters, so its rest position is measured
 * and subtracted, and the dead zone follows its noise, at least the "Stick dead zone" setting (stick_rest.h).
 * The input is low-passed (50 ms) against jitter; a cubic response gives 1-2 px moves at a
 * small tilt and the full speed at full tilt (faster after a moment there); over a button (list row, screen focus
 * box) the cursor slows (sticky targets). L / R move the focus like without the cursor
 * (and hide it). Pushing on past the top / bottom edge scrolls (pad_ly). */
static int m_target(void);                  /* screen.c: the cursor is over a button */
#include "stick_rest.h"
static StickRest m_rest;                    /* the stick's rest position (from 128) and noise */
static int m_wheel;                         /* mouse wheel notch this frame (d-pad Up -1 / Down +1, repeats) */
/* mouse mode: does the d-pad move a focus now (the keyboard, a built-in list, screens that take focus input; set by
 * screen.c's scr_input)? Then a d-pad / L press hides the cursor (as Ren'Py hides the mouse on keyboard use) and the
 * cursor follows the focus (m_focus_pos) until the stick moves again; else Up / Down are the mouse wheel */
static int s_dpad_nav;
static int m_focus_pos(float *x, float *y);
static int m_nav_ok(void) {
	if (state == ST_INPUT) return 1;
	if ((state == ST_MENU || state == ST_TITLE || state == ST_SYS || state == ST_SLOTS || state == ST_PREFS) && list.n) return 1;
	return s_dpad_nav;
}

static void mouse_update(const SceCtrlData *pad) {
	static unsigned t_last, rep_t0, rep_last; static float hold, sx, sy; static int blocked;
	if (!prefs.mouse) { m_active = 0; m_rest.on = 0; sx = sy = 0; return; }
	/* real frame time, capped at 0.1 s (a slow screen, e.g. a long chat log at <10 fps, must not slow the cursor;
	 * the cap only guards against a jump after a pause/suspend) */
	unsigned t = now_ms(); float dt = !t_last ? 1 / 60.f : t - t_last < 100 ? (t - t_last) / 1000.f : 0.1f; t_last = t;
	m_wheel = 0;
	float ex, ey, dz = stick_rest(&m_rest, (int)pad->Lx - 128, (int)pad->Ly - 128, dt, blocked, prefs.mdz, &ex, &ey);
	float f = dt / (dt + 0.05f); sx += (ex - sx) * f; sy += (ey - sy) * f;   /* jitter low-pass */
	float mag = sqrtf(sx * sx + sy * sy);
	if (!m_active) m_focus_pos(&m_x, &m_y);               /* hidden: on the focus, the stick goes on from there */
	pad_ly = 128;
	if (mag > dz) {
		float k = (mag - dz) / (110.f - dz); if (k > 1) k = 1;   /* (110: a worn stick may not reach 127) */
		hold = k > 0.9f ? hold + dt : 0;
		float boost = hold > 0.35f ? 1 + (hold - 0.35f) * 2 : 1; if (boost > 2) boost = 2;
		float v = 6 + (54 + 50 * prefs.mspeed) * k * k * k * boost;   /* px/s: 6 at the edge of the dead zone, 210 full tilt (speed 3) */
		if (m_active && m_target()) v *= 0.45f;
		float ox = m_x, oy = m_y;
		m_x += sx / mag * v * dt; m_y += sy / mag * v * dt;
		if (m_x < 0) m_x = 0; if (m_x > SCR_W - 1) m_x = SCR_W - 1;
		if (m_y < 0) m_y = 0; if (m_y > SCR_H - 1) m_y = SCR_H - 1;
		blocked = m_active && ox == m_x && oy == m_y;
		if (m_active && oy == m_y && ((m_y <= 0 && sy < -dz) || (m_y >= SCR_H - 1 && sy > dz))) {
			pad_ly = 128 + (int)ey; if (pad_ly < 0) pad_ly = 0; if (pad_ly > 255) pad_ly = 255;   /* (from the rest position: drift doesn't scroll) */
		}
		m_active = 1;
	} else { hold = 0; blocked = 0; }
	unsigned dp = pad_now & 0xF0; static unsigned dp_prev; unsigned dp_new = dp & ~dp_prev; dp_prev = dp;   /* (pad_prev loses the d-pad bits below) */
	{
		int nav = m_nav_ok();
		unsigned lrb = PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER, lnew = pad_now & ~pad_prev & lrb;
		int lst = (state == ST_MENU || state == ST_TITLE || state == ST_SYS || state == ST_SLOTS || state == ST_PREFS) && list.n;
		unsigned dmove = state == ST_INPUT || lst ? 0xF0 : PSP_CTRL_LEFT | PSP_CTRL_RIGHT;   /* (the keyboard, built-in lists: no wheel, Up / Down move the selection) */
		if (nav && ((pad_now & ~pad_prev & dmove) || (lnew && !(pad_now & PSP_CTRL_SELECT) && (pad_now & lrb) != lrb)))
			m_active = 0;                                  /* a focus move (Left / Right / L / R): the cursor hides, the focus is the d-pad's */
		unsigned ud = dp & (PSP_CTRL_UP | PSP_CTRL_DOWN);
		if (ud && (m_active || !nav) && state != ST_INPUT && !lst) {   /* cursor shown (or nothing to navigate): Up / Down = the mouse wheel */
			int dir = ud & PSP_CTRL_UP ? -1 : 1;
			if (dp_new & ud) { m_wheel = dir; rep_t0 = rep_last = t; }
			else if (t - rep_t0 > 350 && t - rep_last >= 120) { m_wheel = dir; rep_last = t; }
			pad_ly = dir < 0 ? 0 : 255;                    /* (held: scrolls like the stick pushed past the edge) */
			pad_now &= ~ud; pad_prev |= ud;
		}
	}
}
/* mouse mode in the built-in lists: the hovered row is the selection; Cross on no row does nothing; the stick held
 * past the top / bottom edge steps the rows (a long slot list) */
static void mouse_list(void) {
	if (!m_on() || !list.n) return;
	if (m_warp) {
		m_warp = 0;
		for (int k = 0; k < nmh && mh_gen == list_gen; k++) if (mh[k].i == list.sel) { m_x = mh[k].x + mh[k].w * 0.75f; m_y = mh[k].y + mh[k].h / 2; }
	}
	int h = mhit_list();
	if (h >= 0 && h < list.n) list.sel = h;
	else if (pressed(PSP_CTRL_CROSS)) m_eat |= PSP_CTRL_CROSS;
	static unsigned last; unsigned t = now_ms();
	if (pad_ly != 128 && t - last >= 120) {
		last = t;
		if (pad_ly < 128 && list.sel > 0) { list.sel--; keep_first--; }     /* (the rows scroll under the cursor) */
		else if (pad_ly > 128 && list.sel < list.n - 1) { list.sel++; keep_first++; }
	}
}
static void list_nav(void) {
	if (!list.n) return;
	if (pressed(PSP_CTRL_UP)) list.sel = (list.sel + list.n - 1) % list.n;
	if (pressed(PSP_CTRL_DOWN)) list.sel = (list.sel + 1) % list.n;
	if (prefs.mouse && !(pad_now & PSP_CTRL_SELECT) && (pad_now & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) != (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) {
		if (pressed(PSP_CTRL_LTRIGGER) && list.sel > 0) list.sel--;          /* mouse mode: L / R move the selection like the focus */
		if (pressed(PSP_CTRL_RTRIGGER) && list.sel < list.n - 1) list.sel++;
	}
}

#include "screen.c"
static int scr_shown_name(int nm) {      /* renpy.get_screen("name"): a screen of that name is shown */
	if (nm < 0 || nm >= nstr) return 0;
	for (int i = 0; i < nsshown; i++) if (!strcmp(str[sdefs[sshown[i].scr].name], str[nm])) return 1;
	return 0;
}
#ifdef VN_HOST
int vnhost_screen_shown(const char *nm) {     /* host scripts: waitscreen / waitnoscreen */
	for (int i = 0; i < nscr; i++) if (sdefs[i].root >= 0 && !strcmp(str[sdefs[i].name], nm)) return scr_find(i) >= 0;
	return 0;
}
#endif

#ifdef VN_SUSPEND_TEST
/* debug build: L + R + Select = a fake sleep (audio files closed, 1.5 s parked, then the resume path) */
static void fake_suspend(void) {
	lr_line("note", "SUSPEND_TEST: fake sleep");
	vn_suspending = 1;
	sceKernelDelayThread(1500000);
	vn_suspending = 0; vn_resume_gen++;
	lr_printf("note", "SUSPEND_TEST: resumed (reopens=%u)", vn_audio_stats.reopens);
}
/* L + R + Triangle: a sleep the decoders did not see (files die under them, opens fail ~1 s after the wake) */
void vn_audio_fault(int open_fails);
static void fake_suspend_hard(void) {
	lr_line("note", "SUSPEND_TEST: hard fake sleep");
	vn_audio_fault(10);
	sceKernelDelayThread(1500000);
	vn_resume_gen++;
	lr_printf("note", "SUSPEND_TEST: hard resumed (reopens=%u)", vn_audio_stats.reopens);
}
#endif

static void end_cutscene(void) {
	cut_file = -1;
	if (cut_stopm && cut_music.valid && cut_music.kind != VN_STOP) { MusicReq r = cut_music; r.kind = VN_PLAY; r.fi = 300; music_do(&r); }
	set_state(ST_RUN); run();
}

/* ---- persistent data: persistent.* variables live in <game>/saves/persistent.bin (by name, so they survive a
 * reconversion), are not reset by Start and not overwritten by loading a save */
static void pers_save(void) {         /* RPS2: object table, then (name, value) per persistent variable */
	char p[320], pt[320]; snprintf(p, sizeof p, "%s/persistent.bin", save_dir); snprintf(pt, sizeof pt, "%s/persistent.tmp", save_dir);
	pers_dirty = 0;
	Buf o = { 0 };
	bput(&o, "RPS2", 4);
	if (!gx_begin()) { free(o.b); return; }
	for (int i = 0; i < nvar; i++) if (is_pers[i]) gx_add(vars[i], var_str[i]);
	put_graph(&o);
	for (int i = 0; i < nvar; i++) if (is_pers[i]) { bput_s(&o, str[var_name[i]]); put_val(&o, vars[i], var_str[i]); }
	gx_end();
	if (!o.err) { if (!card_write_file(pt, p, o.b, o.n, CARD_WRITE_CAP, "persistent") && (card_refused || lr_suspended() || mem_low_flag)) pers_dirty = 1; }
	else lr_printf("error", "persistent.bin not written (%d bytes, out of memory)", o.n);
	free(o.b);
}
static void pers_load(void) {
	is_pers = calloc(nvar + 1, 1);
	for (int i = 0; i < nvar; i++) is_pers[i] = !strncmp(str[var_name[i]], "persistent.", 11) || !strcmp(str[var_name[i]], "preferences.text_cps");
	char p[320]; int len; snprintf(p, sizeof p, "%s/persistent.bin", save_dir);
	unsigned char *b = slurp(p, &len), *q = b;
	if (b && len >= 4 && !memcmp(b, "RPS2", 4)) {
		Rd r = { b + 4, b + len, 0 }; int miss = 0, n = 0;
		gc_lock++;
		if (rd_graph(&r, &miss) == 0) while (r.p < r.e && !r.bad) {
			char nm[256]; snprintf(nm, sizeof nm, "%s", rd_s(&r)); int v, t;
			if (!rd_val(&r, &v, &t)) { miss++; continue; }
			for (int i = 0; i < nvar; i++) if (is_pers[i] && !strcmp(str[var_name[i]], nm)) {
				vars[i] = v; var_str[i] = (unsigned char)t;
				if (t == 0 || t == 1 || t == 4 || t == 8) { var_init[i] = v; var_str_init[i] = (unsigned char)t; }
				n++;
			}
		}
		free(gx_list); gx_list = NULL; gx_n = 0; gc_lock--;
		free(b); lr_printf("persistent", "%d values (%d missing)", n, miss); return;
	}
	if (!b || len < 4 || memcmp(b, "RPS1", 4)) { free(b); return; }
	q += 4; int n = 0;
	unsigned char *end = b + len;
	while (q < end) {
		unsigned char l = *q++; char nm[256];
		if (q + l + 1 > end) break;
		memcpy(nm, q, l); nm[l] = 0; q += l;
		unsigned char t = *q++; int iv = 0, sid = -1;
		if (t ? q + 2 > end : q + 4 > end) break;
		if (t) { unsigned short vl; memcpy(&vl, q, 2); q += 2; if (q + vl > end) break; for (int k = 0; k < nstr; k++) if (strlen(str[k]) == vl && !memcmp(str[k], q, vl)) { sid = k; break; } q += vl; }
		else { memcpy(&iv, q, 4); q += 4; }
		for (int i = 0; i < nvar; i++) if (is_pers[i] && !strcmp(str[var_name[i]], nm)) {
			if (t && sid >= 0) { vars[i] = var_init[i] = sid; var_str[i] = var_str_init[i] = 1; }
			else if (!t) { vars[i] = var_init[i] = iv; var_str[i] = var_str_init[i] = 0; }
			n++;
		}
	}
	free(b);
	lr_printf("persistent", "%d values", n);
}

/* watchdog thread: every 3 s a breadcrumb (label + offset, state, top screen, movie) when it changed, and one line when
 * the main thread stops drawing, so a freeze leaves a trace in lastrun.log; debug.txt flag 1024: the full line every 5 s */
static volatile int wd_where;
static int label_at(int at);
static int watchdog_main(SceSize a, void *b) {
	(void)a; (void)b; unsigned last = 0, stuck = 0; char prev_crumb[200] = "";
	for (;;) {
		sceKernelDelayThread(debug_flags & 1024 ? 5000000 : 3000000);
		if (debug_flags & 1024) lr_printf("watchdog", "frame=%u state=%d pc=%d where=%d lq=%d,%d,%d,%d", frame_no, state, pc, wd_where, lq_state[0], lq_state[1], lq_state[2], lq_state[3]);
		char c[200]; int at = pc, li = label_at(at), ss = nsshown > 0 && nsshown <= MAXSS ? sshown[nsshown - 1].scr : -1, cf = cut_file;
		snprintf(c, sizeof c, "%s+%d state=%d screen=%s movie=%s", li >= 0 ? str[label_name[li]] : "-", li >= 0 ? at - label_pc[li] : at, state,
		         ss >= 0 && ss < nscr ? str[sdefs[ss].name] : "-", cf >= 0 && cf < nfile ? str[files[cf].path] : "-");
		if (strcmp(c, prev_crumb)) { lr_line("crumb", c); snprintf(prev_crumb, sizeof prev_crumb, "%s", c); }
		{	/* user memory: a line whenever it moved >= 16 KB (with what was going on), every ~minute otherwise; the
			 * module + thread lists at a module count change and after the first voice line / movie (what takes the
			 * 900 KB some sessions lose during init, and the ~770 KB that goes later) */
			static unsigned n_mem, last_kb, low_seen; static int mods = -1, seen_voice, seen_movie;
			unsigned fk = vm_free_kb(); int dk = last_kb ? (int)fk - (int)last_kb : 0, mc = vm_module_count();
			if (!last_kb || dk >= 16 || dk <= -16 || (n_mem % 20) == 0 || low_seen != mem_low_count) {
				char t[200]; snprintf(t, sizeof t, "free_kb=%u (%+d) max_kb=%u soft=%d crit=%d lows=%u state=%d movie=%d voice=%d music=%d modules=%d", fk, dk,
				                      (unsigned)sceKernelMaxFreeMemSize() / 1024, mem_soft_flag, mem_low_flag, mem_low_count, state, movie_active >= 0,
				                      vn_stream_playing(VN_VOICE), vn_stream_playing(VN_MUSIC), mc);
				lr_tty_line("mem ", t); lr_line("mem", t);       /* the card line is gated below MEM_CRIT */
				low_seen = mem_low_count; last_kb = fk;
			}
			if (mods >= 0 && mc != mods) vm_list("module count changed");
			if (!seen_voice && vn_voice_opens() > 0) { seen_voice = 1; vm_list("after the first voice line"); }
			if (!seen_movie && vn_movie_stats.opens > 0) { seen_movie = 1; vm_list("after the first movie"); }
			mods = mc; n_mem++;
		}
		{	/* the card's free clusters (driver count, devctl: read only) whenever it changes, so a run shows when the
			 * free space vanishes relative to a freeze (lost-free-space bug); also on the PSPLink tty */
			static int last_free = -2; int fr = mem_low_flag ? last_free : card_free_clusters();
			if (fr != last_free) {
				int big = last_free >= 0 && fr >= 0 && last_free - fr > 64;     /* > 2 MB at once */
				char t[112]; snprintf(t, sizeof t, "%sfree=%d (%+d) frame=%u", big ? "cardfree DROP " : "", fr, last_free >= 0 && fr >= 0 ? fr - last_free : 0, frame_no);
				lr_line(big ? "warn" : "cardfree", t);
				lr_tty_line("cardfree ", t);
				last_free = fr;
			}
		}
		if (frame_no == last) { if (!stuck++) lr_printf("watchdog", "main thread not drawing (where=%d %s)", wd_where, c); }
		else stuck = 0;
		last = frame_no;
	}
	return 0;
}

static void begin_game(void) {
	for (int i = 0; i < nvar; i++) if (!is_pers || !is_pers[i]) { if (var_str_init[i] == 2 || var_str_init[i] == 3) var_list_reset(i); else { vars[i] = var_init[i]; var_str[i] = var_str_init[i]; } }
	vm_frames_clear(); in_focus = in_focus_f = 0; boot_phase = 0;
	py_run_init();
	scr_reset();
	sp = 0; nshown = nprev = 0; atl_base_clear(); pc = start_pc; nhist = 0; box_hidden = 0; voice_n = 0; line_voice_n = 0; nvl_n = 0; cam_prog = -1; cam_base.valid = 0; say_char = say_text = -1; say_keep = 0;
	{	/* testing: <game>/jump.txt names a label the new game starts at (the rig reaches deep scenes directly) */
		char p[320]; int l; snprintf(p, sizeof p, "%s/jump.txt", game_dir); unsigned char *a = slurp(p, &l);
		if (a) {     /* "<label> [var=value ...]": a string value is one of the game's strings, else a number */
			char *tok = strtok((char *)a, " \r\n");
			for (int i = 0; tok && i < nlabel; i++) if (!strcmp(str[label_name[i]], tok)) { pc = label_pc[i]; lr_printf("note", "jump.txt: %s", tok); break; }
			while ((tok = strtok(NULL, " \r\n"))) {
				char *eq = strchr(tok, '='); if (!eq) continue; *eq++ = 0;
				for (int v = 0; v < nvar; v++) if (!strcmp(str[var_name[v]], tok)) {
					int sid = -1; for (int k = 0; k < nstr; k++) if (!strcmp(str[k], eq)) { sid = k; break; }
					if (sid >= 0 && !(eq[0] >= '0' && eq[0] <= '9')) { vars[v] = sid; var_str[v] = 1; } else { vars[v] = atoi(eq); var_str[v] = 0; }
					lr_printf("note", "jump.txt: %s=%s", tok, eq); break;
				}
			}
			free(a);
		}
	}
	music_request(VN_STOP, NULL, 0, 0, 500, 0);
	lr_milestone("start");
	if (debug_flags & 512) vn_audio_dump(game_dir, 30);          /* debug: 30 s of raw PCM dumps from the start */
	set_state(ST_RUN); run();
}

static volatile unsigned suspends, resumes;     /* power callback counts */
static void wake_log(const char *l) { lr_line("wake", l); }
static void update(void) {
	SceCtrlData pad; sceCtrlPeekBufferPositive(&pad, 1);
	pspurp_remote_apply(&pad);
	pad_prev = pad_now; pad_now = pad.Buttons; pad_ly = pad.Ly;
	m_eat = 0;
	static int r_chord; static unsigned raw_prev; unsigned r_edge = pad_now & ~raw_prev & PSP_CTRL_RTRIGGER; raw_prev = pad_now;   /* (pad_prev may lack the stripped R) */
	if (!(pad_now & PSP_CTRL_RTRIGGER)) r_chord = 0;
	if ((pad_now & PSP_CTRL_SELECT) && !(pad_now & PSP_CTRL_LTRIGGER)) {   /* Select+R: mouse mode on / off (the PSPURP menu's item) */
		if (r_edge) {
			prefs.mouse = !prefs.mouse; m_active = prefs.mouse; m_warp = prefs.mouse; mouse_changed(3000);
			if (state == ST_PREFS) prefs_fill();
			notice(prefs.mouse ? "Mouse cursor on" : "Mouse cursor off");
			lr_printf("note", "mouse: %s (Select+R)", prefs.mouse ? "on" : "off");
		}
		if (pad_now & PSP_CTRL_RTRIGGER) r_chord = 1;
	}
	if (r_chord) { pad_now &= ~PSP_CTRL_RTRIGGER; pad_prev &= ~PSP_CTRL_RTRIGGER; }   /* (the chord's R: no focus step until let go) */
	mouse_update(&pad); s_scrolled = 0;
	unsigned quit = PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER | PSP_CTRL_START;
	if ((pad_now & quit) == quit) { exit_requested = 1; return; }
#ifdef VN_SUSPEND_TEST
	unsigned fs = PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER | PSP_CTRL_SELECT;
	if ((pad_now & fs) == fs && (pad_prev & fs) != fs) { fake_suspend(); return; }
	unsigned fh = PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER | PSP_CTRL_TRIANGLE;
	if ((pad_now & fh) == fh && (pad_prev & fh) != fh) { fake_suspend_hard(); return; }
#endif
	int in_game = state == ST_SAY || state == ST_PAUSE || state == ST_TRANS || state == ST_RUN || state == ST_MENU || state == ST_MOVIE;
	int was_skipping = skipping;
	/* Triangle held: skip (not with L / R: L+R+Triangle is a chord; not on the keyboard, where it types a space) */
	skipping = ((pad_now & PSP_CTRL_TRIANGLE) && !(pad_now & (PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER)) && in_game && state != ST_INPUT) || (autoplay_skip && in_game);
	if (was_skipping && !skipping) music_pending_tick();
	music_pending_tick();
	if ((debug_flags & 16384) && is_pers && pressed(PSP_CTRL_CROSS) && in_game) pers_dirty = 1;   /* debug: rewrite persistent.bin on every Cross */
	{	/* the PSP's auto display-off / auto-sleep must not hit a voice line or a movie mid-play (HW 2026-12-04: an
		 * auto-sleep inside STP preceded a lost-free-space freeze); music alone still lets it sleep */
		static unsigned tick_t; unsigned t = now_ms();
		if (t - tick_t >= 1000 && (vn_stream_playing(VN_VOICE) || state == ST_MOVIE || cut_file >= 0)) { tick_t = t; scePowerTick(0); }
		static unsigned seen_s, seen_r;
		if (suspends != seen_s || resumes != seen_r) { seen_s = suspends; seen_r = resumes; lr_printf("power", "suspends=%u resumes=%u", seen_s, seen_r); }
		/* wake trace: what the audio threads queued, then their state 1 / 3 / 6 s after a wake */
		static unsigned seen_sl, wake_at, wake_rep;
		if (!lr_suspended()) vn_audio_trace_flush(wake_log);
		if (vn_audio_sleeps() != seen_sl || resumes != wake_rep) { seen_sl = vn_audio_sleeps(); wake_rep = resumes; wake_at = t; }
		if (wake_at) {
			unsigned d = t - wake_at;
			static unsigned done; if (d < 500) done = 0;
			if ((d >= 1000 && done == 0) || (d >= 3000 && done == 1) || (d >= 6000 && done == 2)) { done++; lr_printf("wake", "+%u ms %s", d, vn_audio_state()); if (done == 3) wake_at = 0; }
		}
	}
	if (pers_dirty && !mem_low() && !(card_busy_t && now_ms() - card_busy_t < 1000) && (state == ST_SAY || state == ST_MENU || state == ST_TITLE || state == ST_END)) pers_save();
	mem_low();                                             /* the floors are polled every 250 ms (frees at MEM_SOFT) */
	deferred_writes();
	clips_tick();
#ifdef VN_HOST
	if (vnh_jump[0]) { int t = label_by_name(vnh_jump); fprintf(stderr, "vnhost: jump %s -> %d\n", vnh_jump, t); vnh_jump[0] = 0; if (t >= 0) { s_goto(t); return; } }
#endif
	if (novlf && (state == ST_SAY || state == ST_PAUSE || state == ST_MENU || state == ST_SCREEN)) {   /* overlay functions: once per interaction */
		static unsigned ovl_since = 1;
		if (state_since != ovl_since) { ovl_since = state_since; int s0 = state, p0 = pc; for (int i = 0; i < novlf && state == s0 && pc == p0; i++) scr_run_actions(ovlf[i]); }
	}
	if (state == ST_TITLE) {          /* testing: <game>/load.txt = slot loaded 1.5 s after the title shows (also over the game's own menu screen) */
		static int load_txt_done;
		if (now_ms() - state_since >= 1500 && !load_txt_done) {
			load_txt_done = 1;
			char p[320]; int l; snprintf(p, sizeof p, "%s/load.txt", game_dir); unsigned char *a = slurp(p, &l);
			if (a) { int sl = atoi((char *)a); free(a); lr_printf("note", "load.txt: slot %d -> %d", sl, load_game(sl, 1)); return; }
		}
	}
	if (scr_input()) return;                               /* screen.c: timers, keys, focus */
	int adv = pressed(PSP_CTRL_CROSS) || skipping;
	unsigned el = now_ms() - state_since;
	if (autoplay_ms && el >= (unsigned)autoplay_ms) adv = 1;
	if (state == ST_MENU || state == ST_TITLE || state == ST_SYS || state == ST_SLOTS || state == ST_PREFS) mouse_list();
	switch (state) {
	case ST_RUN: run(); break;
	case ST_SAY:
		if (pressed(PSP_CTRL_START)) { open_sys(); break; }
		if (pressed(PSP_CTRL_SQUARE) || (m_wheel < 0 && !s_scrolled)) { back_state = ST_SAY; hist_scroll = 0; set_state(ST_HISTORY); break; }   /* (wheel up: Ren'Py rolls back; here the history) */
		if (box_hidden) { if (pad_now & ~pad_prev & 0xF3F9) box_hidden = 0; break; }
		if (pressed(PSP_CTRL_CIRCLE)) { if (prefs.mouse) open_sys(); else box_hidden = 1; break; }   /* mouse: the right click (game menu) */
		if (prefs.mouse && pressed(PSP_CTRL_LTRIGGER)) { box_hidden = 1; break; }                  /* (then L hides the box) */
		{
			const char *lim = say_lim(), *pe = page_end();
			int shown_all = lim >= pe, more_pages = (say_page + 1) * say_ps < nlines;
			if (say_hold && say_hold != say_hold_seen) { say_hold_seen = say_hold; say_hold_since = now_ms(); }
			if (say_hold && !shown_all && say_hold_ms > 0 && now_ms() - say_hold_since >= (unsigned)say_hold_ms) {   /* {w=t} */
				say_seg = mk_step(say_hold, NULL); say_start = now_ms(); step_note(); break;
			}
			if (!adv && shown_all && !more_pages && say_has('n')) adv = 1;                    /* {nw} */
			if (!adv && afm_mode() && (shown_all || say_hold) && !vn_stream_playing(VN_VOICE)) {
				static const int base[4] = { 0, 3000, 1800, 900 };
				int nch = 0; for (const char *q = say_seg; q < lim && *q;) { if (*q == MK) { q = mk_step(q, NULL); continue; } utf8(&q); nch++; }
				int am = afm_mode(); unsigned wait = base[am & 3] + (unsigned)nch * (am == 1 ? 40 : am == 2 ? 25 : 12);
				if (now_ms() - say_start >= (text_cps() ? (unsigned)nch * 1000 / text_cps() : 0) + wait) adv = 1;
			}
			if (adv && el > 100) {
				if (!shown_all && !skipping) {
					if (say_hold) { say_seg = mk_step(say_hold, NULL); say_start = now_ms(); step_note(); }   /* past {w} */
					else say_start = now_ms() - (1u << 24);                                   /* finish typing (up to a {w}) */
					break;
				}
				if (more_pages) { say_page++; say_seg = ls[say_page * say_ps]; say_hold_seen = NULL; state_since = say_start = now_ms(); }
				else { set_state(ST_RUN); run(); }
			}
		}
		break;
	case ST_PAUSE:
		if (pressed(PSP_CTRL_START)) { open_sys(); break; }
		if ((pause_click ? adv : (adv || now_ms() >= pause_until)) && el > 50) { set_state(ST_RUN); run(); }
		break;
	case ST_TRANS:
		if (pressed(PSP_CTRL_CROSS) || skipping || now_ms() - tr_start >= (unsigned)(tr_kind == 1 || tr_kind == 4 || tr_kind == 5 ? tr_d1 : tr_d1 + tr_d2 + tr_d3)) { end_trans(); run(); }   /* autoplay never cuts a transition */
		break;
	case ST_MENU:
		if (pressed(PSP_CTRL_START)) { open_sys(); break; }
		if (m_wheel < 0 && !s_scrolled && !list_scrolls && mh_gen == list_gen) { back_state = ST_MENU; hist_scroll = 0; set_state(ST_HISTORY); break; }
		list_nav();
		if ((pressed(PSP_CTRL_CROSS) || (autoplay_ms && el >= (unsigned)autoplay_ms)) && list.n) {
			lr_printf("choice", "%d: %s", list.sel, list.text[list.sel]);
			pc = list.val[list.sel]; set_state(ST_RUN); run();
		}
		break;
	case ST_TITLE:
		list_nav();
		if (pressed(PSP_CTRL_CROSS) || (autoplay_ms && el >= 1500)) {
			int v = list.val[list.sel];
			static int load_txt_done;              /* testing: <game>/load.txt = slot the autoplay run loads instead of Start */
			if (autoplay_ms && !load_txt_done++) {
				char p[320]; int l; snprintf(p, sizeof p, "%s/load.txt", game_dir); unsigned char *a = slurp(p, &l);
				if (a) { int sl = atoi((char *)a); free(a); lr_printf("note", "load.txt: slot %d -> %d", sl, load_game(sl, 1)); if (state != ST_TITLE) break; }
			}
			if (v == 1 || autoplay_ms) begin_game();
			else if (v == 2) open_slots(0, ST_TITLE);
			else if (v == 3) open_prefs(ST_TITLE);
			else exit_requested = 1;
		}
		break;
	case ST_SYS:
		list_nav();
		if (pressed(PSP_CTRL_CIRCLE) || pressed(PSP_CTRL_START)) { set_state(back_state); break; }
		if (pressed(PSP_CTRL_CROSS)) {
			int v = list.val[list.sel], back = back_state;
			if (v == 0) set_state(back);
			else if (v == 1) open_slots(1, back);
			else if (v == 2) open_slots(0, back);
			else if (v == 5) { hist_scroll = 0; set_state(ST_HISTORY); }
			else if (v == 6) open_prefs(back);
			else if (v == 3) open_title();
			else exit_requested = 1;
		}
		break;
	case ST_SLOTS:
		list_nav();
		if (slot_ask) {
			int s = slot_ask, v = list.val[list.sel];
			if (pressed(PSP_CTRL_CIRCLE) || (pressed(PSP_CTRL_CROSS) && v == 0)) { open_slots(0, back_state); list.sel = s - 1; }
			else if (pressed(PSP_CTRL_CROSS) && v == 1) { slot_ask = 0; load_game(s, 1); }
			break;
		}
		if (pressed(PSP_CTRL_CIRCLE)) { go_back(); break; }
		if (pressed(PSP_CTRL_CROSS)) {
			int v = list.val[list.sel], back = back_state;
			if (v == 0) go_back();
			else if (slots_saving) { save_game(v); int keep = list.sel; open_slots(1, back); list.sel = keep; }
			else { int st = load_game(v, 0); if (st != SV_OK && st != SV_EMPTY) { lr_printf("load", "slot=%d status=%d", v, st); slot_question(v, st); } }
		}
		break;
	case ST_PREFS:
		list_nav();
		if (pressed(PSP_CTRL_LEFT)) prefs_change(list.val[list.sel], -1);
		if (pressed(PSP_CTRL_RIGHT) || (pressed(PSP_CTRL_CROSS) && list.val[list.sel])) prefs_change(list.val[list.sel], 1);
		if (pressed(PSP_CTRL_CIRCLE) || (pressed(PSP_CTRL_CROSS) && !list.val[list.sel])) { prefs_save(); go_back(); }
		break;
	case ST_HISTORY:
		if (pressed(PSP_CTRL_UP) && hist_scroll + 1 < nhist) hist_scroll++;
		if (pressed(PSP_CTRL_DOWN) && hist_scroll > 0) hist_scroll--;
		if (m_wheel < 0 && hist_scroll + 1 < nhist) hist_scroll++;             /* mouse wheel: down past the newest line returns */
		if (m_wheel > 0) { if (hist_scroll > 0) hist_scroll--; else { set_state(back_state); break; } }
		if (pressed(PSP_CTRL_CIRCLE) || pressed(PSP_CTRL_SQUARE) || pressed(PSP_CTRL_START)) set_state(back_state);
		break;
	case ST_MOVIE:
		if (pressed(PSP_CTRL_START)) { open_sys(); break; }
		if ((adv && el > 300) || (el > 1500 && movie_active == cut_file && vn_movie_state() != VN_MOVIE_PLAYING)) end_cutscene();
		break;
	case ST_INPUT:
		if (autoplay_ms && el > 1500) { if (in_scr && !in_len) input_type('a'); input_done(); if (state == ST_RUN) run(); break; }
		if (m_on()) {          /* mouse: the hovered key is the selection; Cross on no key does nothing */
			int k = kb_hit();
			if (k >= 0) { in_row = kbhit[k].r; in_col = kbhit[k].c; }
			else if (pressed(PSP_CTRL_CROSS)) m_eat |= PSP_CTRL_CROSS;
		}
		if (pressed(PSP_CTRL_UP)) in_row = (in_row + KB_ROWS) % (KB_ROWS + 1);
		if (pressed(PSP_CTRL_DOWN)) in_row = (in_row + 1) % (KB_ROWS + 1);
		if (pressed(PSP_CTRL_LEFT)) in_col = in_row == KB_ROWS ? (in_col < 4 ? 8 : in_col < 8 ? 0 : 4) : (in_col + 12) % 13;
		if (pressed(PSP_CTRL_RIGHT)) in_col = in_row == KB_ROWS ? (in_col < 4 ? 4 : in_col < 8 ? 8 : 0) : (in_col + 1) % 13;
		if (pressed(PSP_CTRL_CROSS)) { input_key(); if (state == ST_RUN) run(); }
		else if (pressed(PSP_CTRL_CIRCLE) && in_scr && !in_len) { input_cancel(); if (state == ST_RUN) run(); }
		else if (pressed(PSP_CTRL_CIRCLE) || pressed(PSP_CTRL_SQUARE)) input_del();
		else if (pressed(PSP_CTRL_TRIANGLE)) input_type(' ');
		else if (pressed(PSP_CTRL_START)) { input_done(); if (state == ST_RUN) run(); }
		break;
	case ST_END:
		if (autoplay_ms && el > 2000) { exit_requested = 1; break; }
		if (pressed(PSP_CTRL_CROSS) && el > 500) open_title();
		break;
	}
	(void)rep_t;
}

/* ------------------------------------------------------------------------------------------------ boot / exit */
static int exit_callback(int a, int b, void *c) { exit_requested = 1; return 0; }

static int power_callback(int unknown, int flags, void *arg) {
	vn_audio_tracef("power callback flags=%08x suspending=%d", flags, vn_suspending);    /* wake trace (logged by the main thread) */
	if (flags & (PSP_POWER_CB_SUSPENDING | PSP_POWER_CB_STANDBY)) {
		if (!vn_suspending) suspends++;
		vn_suspending = 1;                       /* audio decoders + movie close their files */
		lr_suspend(1);                           /* no card write starts, the one in flight finishes, then sync */
	} else if (flags & PSP_POWER_CB_RESUME_COMPLETE) {
		lr_suspend(0);
		vn_suspending = 0; vn_resume_gen++;
		resumes++;
	}
	return 0;
}
static int callback_thread(SceSize args, void *argp) {
	int cbid = sceKernelCreateCallback("vn exit", exit_callback, NULL);
	sceKernelRegisterExitCallback(cbid);
	int pcb = sceKernelCreateCallback("vn power", power_callback, NULL);
	if (scePowerRegisterCallback(-1, pcb) < 0)
		for (int slot = 0; slot < 16; slot++) if (scePowerRegisterCallback(slot, pcb) >= 0) break;
	sceKernelSleepThreadCB();
	return 0;
}

static void log_stats(const char *when) {
	lq_flush();
	mem_sample();
	lr_printf("stats", "%s heap_peak_kb=%u tex_kb=%u tex_peak_kb=%u budget_kb=%u textures=%d loads=%u preloads=%u avg_load_us=%u max_load_us=%u evictions=%u over_budget=%u misses=%u slow_trans=%u audio=[%s blocks=%u underruns=%u voice_underruns=%u max_dec_us=%u max_read_us=%u reopens=%u track_changes=%u wake_gaps=%u gap_ms=%u mix_us=%u max_mix_us=%u]",
	          when, heap_peak / 1024, tex_bytes / 1024, tex_peak / 1024, tex_budget / 1024, ntex, tex_loads, preloads, tex_loads ? tex_load_us_total / tex_loads : 0,
	          tex_load_us_max, tex_evictions, tex_over_budget, misses, tr_slow_frames,
	          vn_audio_status(), vn_audio_stats.blocks, vn_audio_stats.underruns, vn_audio_stats.voice_underruns, vn_audio_stats.max_decode_us,
	          vn_audio_stats.max_read_us, vn_audio_stats.reopens, vn_audio_stats.changes, vn_audio_stats.wake_gaps, vn_audio_stats.gap_blocks * 1024 / 44,
	          vn_audio_stats.blocks ? vn_audio_stats.mix_us / vn_audio_stats.blocks : 0, vn_audio_stats.max_mix_us);
	struct mallinfo mi = mallinfo();
	lr_printf("heap", "%s in_use_kb=%u", when, (unsigned)mi.uordblks / 1024);
	fstat_log(&fs_per, when);
	lr_printf("audiodbg", "%s | %s", vn_audio_debug(0), vn_audio_debug(1));
	lr_printf("text", "%s clipped_pages=%u choice_cut=%u screen_text_cut=%u", when, clip_lines, choice_cut, fc_cut);
	lr_printf("io", "%s reads=%u kb=%u avg_read_us=%u background_loads=%u max_background_us=%u", when, io_reads, io_bytes / 1024, io_reads ? io_us / io_reads : 0, lq_loads, lq_us_max);
	if (nmovie) lr_printf("movie", "%s opens=%u frames=%u loops=%u late=%u max_decode_us=%u max_read_us=%u", when, vn_movie_stats.opens, vn_movie_stats.frames,
	                      vn_movie_stats.loops, vn_movie_stats.late, vn_movie_stats.max_decode_us, vn_movie_stats.max_read_us);
}

static void leave(const char *reason) {
	lr_printf("quit", "requested (%s)", reason);          /* breadcrumbs: a freeze on the way out shows the last step */
	log_stats("exit");
	vm_list("exit");
	if (pers_dirty) pers_save();
	lr_exit(reason);
	vn_movie_close();
	lr_line("quit", "movie closed");
	vn_audio_shutdown();                                  /* bounded: 0.6 s per thread, then terminated */
	lr_line("quit", "audio stopped");
	if (pend_save.b || prefs_dirty) {                     /* held back by the memory floor: last chance, if memory allows */
		vn_movie_unload(); mem_checked_ms = 0;
		if (!mem_low()) {
			if (pend_save.b) card_write_file(pend_save.tmp, pend_save.path, pend_save.b, pend_save.n, CARD_WRITE_CAP, "save (deferred, exit)");
			if (prefs_dirty) prefs_save();
		}
		lr_printf("quit", "deferred writes at exit: free_kb=%u %s", vm_free_kb(), mem_low_flag ? "dropped (memory critical)" : "written");
	}
	if (return_path[0]) {
		static char err[256], tag[48];
		snprintf(tag, sizeof tag, "pspurp-return=%s", reason);
		const char *av[2] = { return_path, tag };
		lr_leave(return_path);
		lr_printf("quit", "loadexec %s", return_path);
		psp_exec_eboot(return_path, 2, av, own_dir, err, sizeof err);
		lr_printf("note", "chain-load failed: %s", err);
	}
	lr_leave(NULL);
	sceKernelExitGame();
	for (;;) sceKernelSleepThread();
}

static void fatal(const char *msg) {
	lr_line("error", msg);
	pspDebugScreenInit();
	pspDebugScreenPrintf("\n Ren'Py player error:\n\n %s\n", msg);
	for (int i = 0; i < 600 && !exit_requested; i++) sceDisplayWaitVblankStart();
	leave("error");
}
void __wrap_exit(int code) { (void)code; leave("quit"); }
void __wrap_abort(void) { fatal("abort() called"); }

static void gu_init(void) {
	sceGuInit();
	sceGuStart(GU_DIRECT, gu_list);
	sceGuDrawBuffer(GU_PSM_8888, (void *)0, BUF_W);
	sceGuDispBuffer(SCR_W, SCR_H, (void *)FB_BYTES, BUF_W);
	sceGuOffset(2048 - SCR_W / 2, 2048 - SCR_H / 2);
	sceGuViewport(2048, 2048, SCR_W, SCR_H);
	sceGuScissor(0, 0, SCR_W, SCR_H);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
	sceGuEnable(GU_TEXTURE_2D);
	sceGuShadeModel(GU_FLAT);
	sceGuClearColor(0xFF000000);
	sceGuClear(GU_COLOR_BUFFER_BIT);
	sceGuFinish(); sceGuSync(0, 0);
	sceDisplayWaitVblankStart();
	sceGuDisplay(GU_TRUE);
	void *bufs[2] = { (void *)0x04000000, (void *)(0x04000000 + FB_BYTES) };
	pspurp_flip_init(&flip, 2, bufs, BUF_W, PSP_DISPLAY_PIXEL_FORMAT_8888);
}

int main(int argc, char *argv[]) {
	scePowerSetClockFrequency(333, 333, 166);
	sceCtrlSetSamplingMode(1);          /* PSP_CTRL_MODE_ANALOG: the stick scrolls screen viewports */
	srand(sceKernelGetSystemTimeLow());
	pspSdkDisableFPUExceptions();
	lr_measure_heap_kb();
	SceUID th = sceKernelCreateThread("vn callbacks", callback_thread, 0x11, 0x1000, PSP_THREAD_ATTR_USER, NULL);
	if (th >= 0) sceKernelStartThread(th, 0, NULL);
	if (argc > 0 && argv[0]) { snprintf(own_dir, sizeof own_dir, "%s", argv[0]); char *s = strrchr(own_dir, '/'); if (s) *s = 0; }
	snprintf(game_dir, sizeof game_dir, "%s", own_dir);
	/* argv[1] = game folder (PSPURP launcher); anything else (an XMB start has none, a dev reboot passes
	 * "pspurp-return=...") means: the game is next to the EBOOT */
	if (argc > 1 && argv[1] && argv[1][0] && !strchr(argv[1], '=')) {
		if (strchr(argv[1], ':') || argv[1][0] == '/') snprintf(game_dir, sizeof game_dir, "%s", argv[1]);
		else snprintf(game_dir, sizeof game_dir, "%s/%s", own_dir, argv[1]);
		if (argc > 2 && argv[2] && argv[2][0] && strcmp(argv[2], "none")) snprintf(return_path, sizeof return_path, "%s", argv[2]);
	}
	{	/* a folder without game data: fall back to the EBOOT's own folder */
		char t[320]; SceIoStat st;
		snprintf(t, sizeof t, "%s/data.pak", game_dir);
		int ok = sceIoGetstat(t, &st) >= 0;
		if (!ok) { snprintf(t, sizeof t, "%s/script.bin", game_dir); ok = sceIoGetstat(t, &st) >= 0; }
		if (!ok) snprintf(game_dir, sizeof game_dir, "%s", own_dir);
	}
	char lp[320]; snprintf(lp, sizeof lp, "%s/lastrun.log", game_dir);
	const char *gname = strrchr(game_dir, '/');
	lr_start(lp, "renpy", VN_VERSION, gname ? gname + 1 : game_dir, game_dir, return_path);
	unsigned fr = (unsigned)sceKernelTotalFreeMemSize() / 1024;
	lr_printf("mem", "free_kb=%u max_kb=%u heap_kb=%u", fr, (unsigned)sceKernelMaxFreeMemSize() / 1024, lr_heap_kb_value());
	vm_list("at start");
	vm_note("start");
	unsigned heap_kb = lr_heap_kb_value();
	tex_budget = heap_kb > 40000 ? 24u << 20 : 6u << 20;
#ifdef VN_HOST
	tex_budget = 1u << 30;                                         /* host (original scale): no texture budget */
#endif          /* 64 MB model: 24 MB of textures (STP peaks at 24 MB heap with 16), 32 MB: 6 MB */
	{
		char p[320]; int l; snprintf(p, sizeof p, "%s/autoplay.txt", game_dir); unsigned char *a = slurp(p, &l);
		if (a) { autoplay_ms = atoi((char *)a); const char *sp2 = strchr((char *)a, ' '); autoplay_skip = sp2 ? atoi(sp2 + 1) : 0; free(a); }
	}
	snprintf(save_dir, sizeof save_dir, "%s/saves", game_dir);
	sceIoMkdir(save_dir, 0777);
	unsigned t0 = now_us();
	pak_open();
	lr_printf("data", "%s (%d members)", pak_file[0] ? pak_file : "loose files", npak);
	load_script();
	{	/* texture budget from the heap actually left after the script: 12 MB stays free for audio, movies, screens and
		 * peaks (STP: 8 MB outside textures at its peak); never above the model default, never below 6 MB */
		struct mallinfo mi = mallinfo(); unsigned left = heap_kb * 1024u > (unsigned)mi.uordblks ? heap_kb * 1024u - mi.uordblks : 0;
		unsigned cap = left > (12u << 20) ? left - (12u << 20) : 0;
#ifndef VN_HOST
		if (cap < tex_budget) tex_budget = cap < (6u << 20) ? 6u << 20 : cap;
#endif
	}
	py_setup(lr_heap_kb_value());
	pers_load();
	py_run_init();
	unsigned t1 = now_us();
	load_font();
	skin_init();
	scr_load();
	unsigned t2 = now_us();
	mem_sample();
	lr_printf("load", "script_us=%u script_bytes=%u strings=%d code_words=%d font_us=%u atlas=%dx%d heap_kb=%u budget_kb=%u", t1 - t0, script_bytes, nstr, ncode, t2 - t1,
	          atlas_w, atlas_h, heap_peak / 1024, tex_budget / 1024);
	vm_note("script+fonts+screens");
	gu_init();
	loader_start();
	vm_note("gu+loader");
	{ char p[320]; int l; snprintf(p, sizeof p, "%s/debug.txt", game_dir); unsigned char *a = slurp(p, &l); if (a) { debug_flags = atoi((char *)a); free(a); } }
	if (debug_flags) lr_printf("note", "debug flags %d", debug_flags);
	if (debug_flags & 1) lr_line("note", "debug: audio off");
	else if (vn_audio_init() < 0) lr_printf("warn", "audio: %s", vn_audio_status());
	vm_note("audio");
	prefs_load(); mfile_dirty = 1;
	apply_text_size();
	if (autoplay_ms || (debug_flags & 0x80000)) prefs.cps = 0;    /* step-sync parity rig: instant text like Ren'Py's default */
	pspurp_remote_set_game("renpy", "renpy");
	pspurp_remote_start(0);
	vm_note("remote");
	lr_milestone("booted");
	if (boot_splash_pc >= 0) boot_run(1, boot_splash_pc); else open_title();
	unsigned last_stats = now_ms();
	{ SceUID w = sceKernelCreateThread("vn watchdog", watchdog_main, 0x18, 0x2000, PSP_THREAD_ATTR_USER, NULL); if (w >= 0) sceKernelStartThread(w, 0, NULL); }
	lr_printf("mem", "after_init free_kb=%u max_kb=%u (the HOME menu overlay needs a 272 KB block)", (unsigned)sceKernelTotalFreeMemSize() / 1024, (unsigned)sceKernelMaxFreeMemSize() / 1024);
	vm_list("after init");
	{	/* debug (low-memory repro): <game>/memfree.txt = KB of user memory to leave free; the rest is held in 64 KB
		 * partition blocks for the whole run (the freezing sessions started with 2283 KB free, the clean ones 3180) */
		char p[320]; int l; snprintf(p, sizeof p, "%s/memfree.txt", game_dir); unsigned char *a = slurp(p, &l);
		if (a) {     /* "<KB> [seconds]": with seconds, the held memory is given back after that long (recovery test) */
			unsigned want = (unsigned)atoi((char *)a) * 1024u, held = 0; const char *sp2 = strchr((char *)a, ' ');
			unsigned secs = sp2 ? (unsigned)atoi(sp2 + 1) : 0; free(a);
			while (sceKernelTotalFreeMemSize() > want + 65536 && held < (64u << 20) && memhold_n < MEMHOLD_MAX) {
				SceUID b = sceKernelAllocPartitionMemory(2, "vn memhold", PSP_SMEM_Low, 65536, NULL);
				if (b < 0) break;
				memhold[memhold_n++] = b; held += 65536;
			}
			if (secs) memhold_until = now_ms() + secs * 1000 + 1;
			lr_printf("mem", "memfree.txt: held %u KB%s, now free_kb=%u max_kb=%u", held / 1024, secs ? " for a while" : "", (unsigned)sceKernelTotalFreeMemSize() / 1024, (unsigned)sceKernelMaxFreeMemSize() / 1024);
		}
	}
	mem_reserve = sceKernelAllocPartitionMemory(2, "vn reserve", PSP_SMEM_Low, MEM_RESERVE_KB * 1024, NULL);
	lr_printf("mem", "reserve %d KB %s, floors soft %d KB crit %d KB, free_kb=%u", MEM_RESERVE_KB, mem_reserve >= 0 ? "held" : "FAILED", MEM_SOFT_KB, MEM_CRIT_KB, vm_free_kb());
	lr_set_gate(mem_ok_gate);
	mem_low();
	while (!exit_requested) {
		unsigned f0 = now_us();
		memset(&fc, 0, sizeof fc);
		wd_where = 0; update(); fc.upd = now_us() - f0;
		wd_where = 1; loader_collect();
		wd_where = 2; preload_tick();
		wd_where = 3;
		wd_where = 4; render(); wd_where = 5;
		unsigned f1 = now_us();
		if (debug_flags & 8) sceDisplayWaitVblankStart(); else pspurp_flip_pace(&flip);
		{	/* frame cost windows: periodic, this transition, and the shown-screen set (logged when it changes) */
			unsigned f2 = now_us(); fc.idle = f2 - f1;
			static unsigned last_f2; unsigned period = last_f2 ? f2 - last_f2 : f2 - f0; last_f2 = f2;
			fstat_add(&fs_per, period); if (state == ST_TRANS) fstat_add(&fs_tr, period);
			static unsigned win_sig; static char win_name[48]; static int win_logs;
			unsigned sig = 0; for (int i = 0; i < nsshown; i++) sig = sig * 31 + (unsigned)sshown[i].scr * 2 + 1;
			if (sig != win_sig) {
				if (fs_win.n >= 30 && win_logs < 400) { char w[64]; snprintf(w, sizeof w, "screen:%s", win_name); fstat_log(&fs_win, w); win_logs++; }
				memset(&fs_win, 0, sizeof fs_win); win_sig = sig;
				snprintf(win_name, sizeof win_name, "%s", nsshown ? str[sdefs[sshown[nsshown - 1].scr].name] : "-");
			}
			fstat_add(&fs_win, period);
		}
		if (now_ms() - last_stats > 30000) { last_stats = now_ms(); log_stats("periodic"); }
		if (memhold_until && (int)(now_ms() - memhold_until) >= 0) {      /* debug: memfree.txt's hold is over */
			memhold_until = 0; while (memhold_n) sceKernelFreePartitionMemory(memhold[--memhold_n]);
			lr_tty_line("memfree.txt: held memory given back", NULL);
		}
	}
	leave("quit");
	return 0;
}
