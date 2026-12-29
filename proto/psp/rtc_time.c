/* libc's clock (time(), gettimeofday(), Lua os.time / os.date) from the RTC.
 * newlib's time() goes through _gettimeofday -> sceKernelLibcGettimeofday, which on a real PSP (Slim 6.61, 2026-12-17)
 * returns only the seconds of the current UTC day: every player's lastrun.log said "start=1970-01-01 11:56:46" and the
 * launcher's device.json had unix_time 43024 next to an RTC time of 2026-12-17T13:57:04 (local). PPSSPP returns the
 * full time, so only hardware showed it. sceRtcGetCurrentTick (UTC microseconds since 0001-01-01) is right on both;
 * same fix as pspurp-love native/core/rtc_time.c and pspurp-launcher src/rtc_time.c; this definition replaces libcglue's _gettimeofday (one function per archive member, so no clash). */
#include <psprtc.h>
#include <sys/time.h>
#include <stdint.h>


#define RTC_UNIX_EPOCH 62135596800000000ULL   /* 1970-01-01 00:00:00 UTC in RTC ticks (microseconds) */

static int64_t rtc_unix_usec(void) {
	u64 tick = 0;
	if (sceRtcGetCurrentTick(&tick) < 0 || tick < RTC_UNIX_EPOCH) return -1;
	return (int64_t)(tick - RTC_UNIX_EPOCH);
}

__attribute__((used)) int _gettimeofday(struct timeval *tp, void *tzp) {
	int64_t us = rtc_unix_usec();
	if (us < 0) us = 0;
	if (tp) {
		tp->tv_sec = (time_t)(us / 1000000);
		tp->tv_usec = (suseconds_t)(us % 1000000);
	}
	if (tzp) {   /* struct timezone: minutes west, DST flag; TZ comes from libcglue's timezone setup */
		int *tz = (int *)tzp;
		tz[0] = 0;
		tz[1] = 0;
	}
	return 0;
}
