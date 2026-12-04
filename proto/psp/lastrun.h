/* lastrun.log: the standard per-run log of every PSPURP player (format v1, pspurp-launcher/docs/lastrun.md).
 * One small file in the game's own folder, truncated at start; every line is appended with sceIoOpen/Write/Close
 * (no heap, no handle kept open) so it survives a hard power-off and an out-of-memory heap. No float printf
 * (newlib's dtoa allocates): pass tenths/ints. Same file in lovewrap-psp, fake08-psp, bitsy-psp, tic80-psp and
 * EasyRPG Player. */
#ifndef LASTRUN_H
#define LASTRUN_H
#include <psptypes.h>
#include <pspkerneltypes.h>
#ifdef __cplusplus
extern "C" {
#endif
/* path = folder + "/lastrun.log". Writes lastrun=1, player, version, build, game, game_dir, return, start, mem. */
void lr_start(const char *path, const char *player, const char *version, const char *game, const char *game_dir,
              const char *ret);
/* one key=value record; value may hold newlines (written as 2-space continuation lines). Text capped at 2 KB. */
void lr_line(const char *key, const char *value);
/* printf-style record (no %f) */
void lr_printf(const char *key, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void lr_milestone(const char *name);                 /* milestone=<name> t=<s> */
void lr_stats(const char *pairs);                    /* stats=t=<s> <pairs>; skipped once the file passes 6 KB */
void lr_exit(const char *reason);                    /* exit=<reason> t=<s>; only the first call writes */
void lr_leave(const char *target);                   /* leave=launcher <path> | leave=xmb (target NULL) */
/* HOME exit callback: writes exit=home + leave=xmb, then sceKernelExitGame (to the XMB). Callable from any thread. */
void lr_home_exit_game(void) __attribute__((noreturn));
/* one lock for every Memory Stick write/rename/remove/sync of the process (the log writers use it too); 1 = got it.
 * Never call lr_line/lr_printf while holding it. */
int lr_io_lock(unsigned timeout_us);
void lr_io_unlock(void);
/* the same with a holder name (shown when another thread's log line times out on the lock) */
int lr_io_lock_who(unsigned timeout_us, const char *who);
/* one line to stdout (PSPLink tty), never the card */
void lr_tty_line(const char *a, const char *b);
/* sceIoWrite that refuses len <= 0, len > cap, or a file position outside 0..pos_cap (-1, logged as
 * "error=write refused ..." with the next line). Hold lr_io_lock around open/write/close/rename. */
int lr_guarded_write(SceUID fd, const void *buf, int len, int cap, int pos_cap, const char *who);
int lr_write_refusals(void);
/* power callback: 1 on suspending/standby (stop every card write, keep the lock across the sleep), 0 on resume
 * complete (give it back after a short settle). lr_suspended: 1 between them. */
void lr_suspend(int on);
int lr_suspended(void);
/* ok() == 0: lines are not written to the card (stdout only); the player's memory floor */
void lr_set_gate(int (*ok)(void));
int lr_exited(void);                                 /* 1 once lr_exit was written */
int lr_has_error(void);                              /* 1 once an error= record was written */
/* libc heap size in KB (measured once, before other threads start), and the stored value */
unsigned lr_measure_heap_kb(void);
unsigned lr_heap_kb_value(void);
/* seconds since lr_start, in tenths */
unsigned lr_tenths(void);
#ifdef __cplusplus
}
#endif
#endif
