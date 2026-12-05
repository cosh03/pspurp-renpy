/* lastrun.log writer, see lastrun.h. Same file in lovewrap-psp, fake08-psp, bitsy-psp, tic80-psp and EasyRPG Player
 * (lastrun.cpp). Every line is appended with its own sceIoOpen/Write/Close: no FILE (no heap), no handle kept open.
 * A handle held open across other handles' appends must never be closed: closing it wrote its stale size back
 * to the directory entry on hardware and cut the file (Disposable's log kept only the last 2 lines). */
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <time.h>
#include <stdlib.h>
#include <unistd.h>
#include <malloc.h>
#include "lastrun.h"
#include "pspurp_cardlock.h"

static char lr_path[300];
static long lr_size;
static int lr_on, lr_done, lr_err;
static unsigned long long lr_t0;
static char lr_buf[2600];
/* One writer at a time: the PSP's FAT driver is not safe for two handles on one file. HW test 2026-12-04
 * (pspurp-link/../fattest): 3 threads doing open(APPEND)/write/close on one file lost 23% of the lines and leaked
 * clusters even with clean closes; with a rename/truncate in between it leaked 200+ clusters per run, left
 * 1166 ghost directory entries, cross-linked the directory and freed a cluster of another file (launcher.log).
 * The main thread, the watchdog, the loader and the exit callback all log here, so every record is formatted
 * and written under this semaphore (a line that can't get it within 1 s is dropped, never written unlocked).
 * The file is also capped (LR_MAX): a log never grows without bound. */
#define LR_MAX (256 * 1024)
static SceUID lr_sema = -1;
/* Who holds the lock and since when: a writer stuck inside the card driver keeps it, and every other thread's line
 * is then dropped. Each timeout is printed at once to stdout (fd 1: the PSPLink shell / tty, never the card) and
 * counted; the next line that gets the lock writes "warn=log lock busy ..." with the holder. */
static volatile const char *lr_holder = "-";
static volatile unsigned long long lr_holder_t;
static volatile unsigned lr_dropped, lr_dropped_logged, lr_drop_ms;
static char lr_drop_holder[24];
static void lr_tty(const char *a, const char *b, const char *c) {
	char t[200]; int n = snprintf(t, sizeof t, "[renpy] %s%s%s\n", a, b ? b : "", c ? c : "");
	if (n > 0) sceIoWrite(1, t, n < (int)sizeof t ? n : (int)sizeof t - 1);
}
/* The PSPURP card lock (pspurp_cardlock.c; library PspurpCard of the HOME menu plugin, shared with the menu, the
 * launcher and pspurp-link; a local lock without the plugin): taken after lr_sema by every holder of this lock except
 * the power callback (lr_suspend: it may wait through the sleep and must be released by the same thread), and given
 * back before lr_sema by the same thread. lr_pcl: the current lr_sema holder holds it too. */
static volatile int lr_pcl;
static int lr_lock2(unsigned us, const char *who, int shared) {
	if (lr_sema < 0) return 1;
	SceUInt to = us;
	if (sceKernelWaitSema(lr_sema, 1, &to) >= 0) {
		if (shared) {
			if (!pcl_lock((int)(us / 1000))) {   /* not now: the caller's "not now" path (dropped / kept in RAM) */
				sceKernelSignalSema(lr_sema, 1);
				lr_tty("card lock busy (HOME menu / link); not now: ", who, NULL);
				return 0;
			}
			lr_pcl = 1;
		}
		lr_holder = who; lr_holder_t = sceKernelGetSystemTimeWide(); return 1;
	}
	const char *h = (const char *)lr_holder;
	unsigned ms = (unsigned)((sceKernelGetSystemTimeWide() - lr_holder_t) / 1000ULL);
	lr_dropped++; lr_drop_ms = ms;
	snprintf(lr_drop_holder, sizeof lr_drop_holder, "%s", h ? h : "?");
	char m[64]; snprintf(m, sizeof m, " for %u ms; dropped: ", ms);
	lr_tty("log lock busy, held by ", lr_drop_holder, m);
	lr_tty("  (", who, ")");
	return 0;
}
static int lr_lock_us_who(unsigned us, const char *who) { return lr_lock2(us, who, 1); }
static int lr_lock_us(unsigned us) { return lr_lock_us_who(us, "log"); }
static volatile int lr_susp;
static int lr_lock(void) { return lr_susp ? 0 : lr_lock_us(1000000); }
static void lr_unlock(void) {
	lr_holder = "-";
	if (lr_sema < 0) return;
	if (lr_pcl) { lr_pcl = 0; pcl_unlock(); }
	sceKernelSignalSema(lr_sema, 1);
}
/* The player's other Memory Stick writes (saves, persistent.bin, prefs.bin) take the same lock: no card write,
 * rename, remove or sync of this process ever runs beside another (2026-12-04: the 5th card that lost ALL its
 * free space as one unreferenced cluster chain froze right after a choice, where persistent.bin is rewritten on
 * the main thread while the loader/watchdog append + sync lastrun.log). */
/* Sleep (power switch or the PSP's auto-sleep) inside a game: HW 2026-12-04 the card lost all its free space as one
 * unreferenced chain after an in-game suspend + wake (the player kept writing across it). From the power callback:
 * lr_suspend(1) takes the card-write lock (waits up to 3 s for a write in flight), syncs and KEEPS the lock while
 * the PSP sleeps, so no log line, save or persistent.bin write can start; lr_suspend(0) on resume complete gives it
 * back after a settle delay. Lines that wait meanwhile are dropped (stdout notes it). */
static volatile int lr_susp_locked;
static char lr_dev[16];                 /* (defined with lr_sync below) */
void lr_suspend(int on) {
	if (on) {
		if (lr_susp) return;
		lr_susp = 1;
		lr_susp_locked = lr_lock2(3000000, "suspend", 0);   /* never the shared card lock here (power callback) */
		if (lr_susp_locked && lr_dev[0]) sceIoSync(lr_dev, 0);
		lr_tty(lr_susp_locked ? "suspend: card writes stopped" : "suspend: card lock busy 3 s, sleeping anyway", NULL, NULL);
	} else {
		if (!lr_susp) return;
		sceKernelDelayThread(500000);        /* the Memory Stick settles after the wake */
		lr_susp = 0;
		if (lr_susp_locked) { lr_susp_locked = 0; lr_unlock(); }
		lr_tty("resume: card writes allowed", NULL, NULL);
	}
}
int lr_suspended(void) { return lr_susp; }
int lr_io_lock(unsigned timeout_us) { return lr_lock_us(timeout_us); }
int lr_io_lock_who(unsigned timeout_us, const char *who) { return lr_lock_us_who(timeout_us, who); }
void lr_tty_line(const char *a, const char *b) { lr_tty(a, b, NULL); }
void lr_io_unlock(void) { lr_unlock(); }

/* Guarded write: the PSP FAT driver allocates a write's whole extent (from the file position to position+len)
 * before any data lands, and a chain it can't finish stays allocated and unreferenced: one write with a garbage
 * length or at a garbage offset eats every free cluster of the card. Refuses len <= 0, len > cap and a file
 * position outside 0..pos_cap; a refusal is remembered (lr_write_refusals) and logged by the caller's next line.
 * Caller holds lr_io_lock. Returns the sceIoWrite result, or -1 when refused. */
static volatile int lr_refused;
static char lr_refused_why[96];
int lr_write_refusals(void) { return lr_refused; }
int lr_guarded_write(SceUID fd, const void *buf, int len, int cap, int pos_cap, const char *who) {
	int pos = fd >= 0 ? sceIoLseek32(fd, 0, PSP_SEEK_CUR) : -1;
	if (fd < 0 || !buf || len <= 0 || len > cap || pos < 0 || pos > pos_cap) {
		lr_refused++;
		snprintf(lr_refused_why, sizeof lr_refused_why, "%s len=%d pos=%d cap=%d", who ? who : "?", len, pos, cap);
		return -1;
	}
	return sceIoWrite(fd, buf, len);
}

unsigned lr_tenths(void) {
	if (!lr_on) return 0;
	return (unsigned)((sceKernelGetSystemTimeWide() - lr_t0) / 100000ULL);
}

/* The memory stick's FAT keeps a file's new size in a cache until something flushes it: a run that ends with the
 * power switch (a stuck game started from the XMB, no launcher to return to) left a 0-byte lastrun.log. The
 * device is synced after the header, at most every 2 s while lines are written, and at exit — always under lr_sema
 * (lr_lock), like every write: a sync never runs beside another thread's open/append/close. */
static char lr_dev[16];
static unsigned long long lr_synced;
static void lr_sync(int force) {
	if (!lr_dev[0]) return;
	unsigned long long t = sceKernelGetSystemTimeWide();
	if (!force && t - lr_synced < 2000000ULL) return;
	lr_synced = t;
	sceIoSync(lr_dev, 0);
}
static int (*lr_gate)(void);
void lr_set_gate(int (*ok)(void)) { lr_gate = ok; }
static unsigned lr_gated;
static void lr_write(const char *s, int n) {   /* caller holds the lock (the sync below runs under it too) */
	if (!lr_on || n <= 0 || n > (int)sizeof lr_buf || lr_size + n > LR_MAX) return;
	if (lr_gate && !lr_gate()) {     /* the player's memory floor: no card write; the line goes to stdout only */
		if (!(lr_gated++ & 15)) lr_tty("low memory: log line(s) not written: ", s, NULL);
		return;
	}
	/* No O_APPEND: the end is read and checked first, so a size the driver got wrong can never make this write
	 * extend the file to a garbage offset (that allocates every cluster in between at once) */
	SceUID fd = sceIoOpen(lr_path, PSP_O_WRONLY | PSP_O_CREAT, 0777);
	if (fd >= 0) {
		int end = sceIoLseek32(fd, 0, PSP_SEEK_END);
		if (end < 0 || end > LR_MAX + 4096) {   /* lastrun.log never passes LR_MAX: logging stops for this run */
			lr_refused++;
			snprintf(lr_refused_why, sizeof lr_refused_why, "lastrun end=%d size=%ld", end, lr_size);
			sceIoClose(fd);
			lr_on = 0;
			return;
		}
		lr_guarded_write(fd, s, n, (int)sizeof lr_buf, LR_MAX + 4096, "lastrun");
		sceIoClose(fd);
	}
	lr_size += n;
	lr_sync(0);
}

static void lr_line_locked(const char *key, const char *value);
static int lr_refused_logged;
static void lr_refusal_note(void) {    /* caller holds the lock */
	if (lr_refused == lr_refused_logged || !lr_on) return;
	lr_refused_logged = lr_refused;
	char t[160];
	snprintf(t, sizeof t, "write refused (%d so far): %s", lr_refused, lr_refused_why);
	lr_line_locked("error", t);
}
static void lr_line_locked(const char *key, const char *value) {
	if (!lr_on) return;
	if (lr_refused != lr_refused_logged && strcmp(key, "error")) lr_refusal_note();
	if (lr_dropped != lr_dropped_logged && strcmp(key, "warn")) {
		char t[120]; unsigned d = lr_dropped - lr_dropped_logged; lr_dropped_logged = lr_dropped;
		snprintf(t, sizeof t, "log lock busy: %u line(s) dropped, held by %s for %u ms", d, lr_drop_holder, lr_drop_ms);
		lr_line_locked("warn", t);
	}
	if (!strcmp(key, "error")) lr_err = 1;
	int n = snprintf(lr_buf, sizeof lr_buf, "%s=", key);
	const char *v = value ? value : "";
	int budget = 2048;
	for (; *v && n < (int)sizeof lr_buf - 8 && budget > 0; v++, budget--) {
		if (*v == '\r') continue;
		if (*v == '\n') {
			if (!v[1]) break;
			lr_buf[n++] = '\n'; lr_buf[n++] = ' '; lr_buf[n++] = ' ';
		} else lr_buf[n++] = *v;
	}
	if (*v && budget <= 0) { memcpy(lr_buf + n, " ...", 4); n += 4; }
	lr_buf[n++] = '\n';
	lr_write(lr_buf, n);
}

void lr_line(const char *key, const char *value) {
	if (!lr_on || !lr_lock()) return;
	lr_line_locked(key, value);
	lr_unlock();
}

void lr_printf(const char *key, const char *fmt, ...) {
	static char tmp[1024];
	if (!lr_on || !lr_lock()) return;
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(tmp, sizeof tmp, fmt, ap);
	va_end(ap);
	lr_line_locked(key, tmp);
	lr_unlock();
}

void lr_start(const char *path, const char *player, const char *version, const char *game, const char *game_dir,
              const char *ret) {
	/* sceIo needs a full path (libc keeps its own cwd): a relative path is made absolute here */
	if (!strchr(path, ':')) {
		char cwd[240];
		if (!getcwd(cwd, sizeof cwd)) cwd[0] = 0;
		size_t c = strlen(cwd);
		snprintf(lr_path, sizeof lr_path, "%s%s%s", cwd, c && cwd[c - 1] != '/' ? "/" : "", path);
	} else snprintf(lr_path, sizeof lr_path, "%s", path);
	{ const char *c = strchr(lr_path, ':'); int l = c ? (int)(c - lr_path) + 1 : 0; if (l > 0 && l < (int)sizeof lr_dev) { memcpy(lr_dev, lr_path, l); lr_dev[l] = 0; } }
	lr_t0 = sceKernelGetSystemTimeWide();
	{	/* the previous run's log is kept as lastrun.prev.log (a freeze + relaunch no longer loses it) */
		char prev[sizeof lr_path + 8]; size_t l = strlen(lr_path);
		if (l > 4 && !strcmp(lr_path + l - 4, ".log")) snprintf(prev, sizeof prev, "%.*s.prev.log", (int)(l - 4), lr_path);
		else snprintf(prev, sizeof prev, "%s.prev", lr_path);
		SceIoStat st;
		if (sceIoGetstat(lr_path, &st) >= 0) { sceIoRemove(prev); sceIoRename(lr_path, prev); }
	}
	SceUID fd = sceIoOpen(lr_path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
	if (fd < 0) return;
	sceIoClose(fd);
	if (lr_sema < 0) lr_sema = sceKernelCreateSema("lastrun", 0, 1, 1, NULL);
	lr_on = 1; lr_size = 0; lr_done = 0;
	lr_line("lastrun", "1");
	lr_line("player", player);
	lr_line("version", version);
	lr_line("build", __DATE__ " " __TIME__);
	lr_line("game", game);
	lr_line("game_dir", game_dir);
	lr_line("return", ret && *ret ? ret : "none");
	lr_line("note", pcl_linked() ? "card lock: shared with the HOME menu" : "card lock: local (no menu plugin)");
	time_t t = time(NULL);
	struct tm tm;
	gmtime_r(&t, &tm);
	lr_printf("start", "%04d-%02d-%02d %02d:%02d:%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
	          tm.tm_min, tm.tm_sec);
	if (lr_lock()) { lr_sync(1); lr_unlock(); }   /* every sync under the writers' lock */
}

void lr_milestone(const char *name) {
	unsigned t = lr_tenths();
	lr_printf("milestone", "%s t=%u.%u", name, t / 10, t % 10);
}

void lr_stats(const char *pairs) {
	if (lr_size > 6 * 1024) return;
	unsigned t = lr_tenths();
	lr_printf("stats", "t=%u.%u %s", t / 10, t % 10, pairs);
}

int lr_exited(void) { return lr_done; }
int lr_has_error(void) { return lr_err; }

void lr_exit(const char *reason) {
	if (!lr_on || lr_done) return;
	lr_done = 1;
	unsigned t = lr_tenths();
	lr_printf("exit", "%s t=%u.%u", reason, t / 10, t % 10);
	if (lr_lock()) { lr_sync(1); lr_unlock(); }
}

/* HOME -> "Quit game? Yes", from the exit callback (its own thread): exit=home + leave=xmb in one write from a
 * stack buffer, then sceKernelExitGame like every PSP game. Never chain-loads the launcher (the system stays in
 * its exiting state after a HOME quit; a chain-loaded launcher would hang on "Please wait" at the next HOME). */
void lr_home_exit_game(void) {
	if (lr_on && !lr_done) {
		lr_done = 1;
		char b[64];
		unsigned t = lr_tenths();
		int n = snprintf(b, sizeof b, "exit=home t=%u.%u\nleave=xmb\n", t / 10, t % 10);
		if (lr_lock()) { lr_write(b, n); lr_sync(1); lr_unlock(); }
	}
	sceKernelExitGame();
	for (;;) sceKernelSleepThread();
}

void lr_leave(const char *target) {
	if (target && *target) lr_printf("leave", "launcher %s", target);
	else lr_line("leave", "xmb");
}

/* The libc heap is one partition block (PSP_HEAP_SIZE_KB(-n): all but n KB of the user memory at the first malloc;
 * about 23 MB on a PSP-1000, about 51 MB on a 2000/3000/Street with MEMSIZE=1). Its unused room is measured by
 * moving the break up and straight back (no memory is touched); call before any other thread runs. */
static unsigned lr_heap_kb;
unsigned lr_measure_heap_kb(void) {
	free(malloc(16));                         /* make sure the heap block exists */
	unsigned lo = 0, hi = 128u << 20;
	while (hi - lo > 4096) {
		unsigned mid = ((lo + hi) / 2) & ~15u;
		void *r = sbrk((ptrdiff_t)mid);
		if (r == (void *)-1) hi = mid;
		else { sbrk(-(ptrdiff_t)mid); lo = mid; }
	}
	struct mallinfo mi = mallinfo();
	lr_heap_kb = (unsigned)((lo + (unsigned)mi.arena) / 1024);
	return lr_heap_kb;
}
unsigned lr_heap_kb_value(void) { return lr_heap_kb; }
