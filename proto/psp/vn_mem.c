/* User-memory accounting for the PSPURP Ren'Py player (the lost-free-space freezes: the Memory Stick driver misbehaves
 * when the user partition is nearly full). Read-only queries: free/largest block, the loaded modules (name, size,
 * load address: 0x088.. and up = the user partition) and the process's threads (stack size, address, high-water).
 * Nothing here allocates partition memory or loads anything. */
#include <pspkernel.h>
#include <pspmodulemgr.h>
#include <pspthreadman.h>
#include <stdio.h>
#include <string.h>
#include "lastrun.h"
#include "vn_mem.h"

unsigned vm_free_kb(void) { return (unsigned)sceKernelTotalFreeMemSize() / 1024; }

static unsigned note_kb;
void vm_note(const char *tag) {
	unsigned f = vm_free_kb();
	lr_printf("memstep", "%s free_kb=%u max_kb=%u d_kb=%+d", tag, f, (unsigned)sceKernelMaxFreeMemSize() / 1024, note_kb ? (int)f - (int)note_kb : 0);
	note_kb = f;
}

/* the id-list calls get a 256-entry buffer and a size of 256: safe whether the firmware reads it as entries or bytes
 * (the SDK headers disagree); only the first 64 ids are used */
static SceUID ids[256];
int vm_module_count(void) {             /* watchdog thread: its own buffer */
	static SceUID cids[256]; int n = 0;
	return sceKernelGetModuleIdList(cids, 256, &n) < 0 ? -1 : n;
}

void vm_list(const char *tag) {
	static char line[2200];
	int n = 0, l, hidden = 0;
	if (sceKernelGetModuleIdList(ids, 256, &n) < 0) n = 0;
	l = snprintf(line, sizeof line, "%s n=%d", tag, n);
	for (int i = 0; i < n && i < 64 && l < (int)sizeof line - 64; i++) {
		SceKernelModuleInfo mi; memset(&mi, 0, sizeof mi); mi.size = sizeof mi;
		if (sceKernelQueryModuleInfo(ids[i], &mi) < 0) { hidden++; continue; }       /* kernel modules: not visible from user mode */
		mi.name[sizeof mi.name - 1] = 0;
		l += snprintf(line + l, sizeof line - l, " %s:%uK@%07x", mi.name, (mi.text_size + mi.data_size + mi.bss_size + 1023) / 1024, mi.text_addr & 0x0FFFFFFF);
	}
	if (hidden && l < (int)sizeof line - 32) l += snprintf(line + l, sizeof line - l, " kernel=%d", hidden);
	lr_printf("modules", "%s", line);
	static SceUID th[256]; int tn = 0; unsigned total = 0;
	if (sceKernelGetThreadmanIdList(SCE_KERNEL_TMID_Thread, th, 256, &tn) < 0) tn = 0;
	l = snprintf(line, sizeof line, "%s n=%d", tag, tn);
	for (int i = 0; i < tn && i < 64 && l < (int)sizeof line - 64; i++) {
		SceKernelThreadInfo ti; memset(&ti, 0, sizeof ti); ti.size = sizeof ti;
		if (sceKernelReferThreadStatus(th[i], &ti) < 0) continue;
		ti.name[sizeof ti.name - 1] = 0;
		int fr = sceKernelGetThreadStackFreeSize(th[i]);
		unsigned a = (unsigned)ti.stack & 0x0FFFFFFF;
		if (a >= 0x08800000) total += ti.stackSize;
		l += snprintf(line + l, sizeof line - l, " %s:%u/%uK@%07x", ti.name, fr >= 0 && fr <= ti.stackSize ? (unsigned)(ti.stackSize - fr + 1023) / 1024 : 0,
		              (unsigned)ti.stackSize / 1024, a);
	}
	l += snprintf(line + l, sizeof line - l, " user_stacks_kb=%u free_kb=%u max_kb=%u", total / 1024, vm_free_kb(), (unsigned)sceKernelMaxFreeMemSize() / 1024);
	lr_printf("threads", "%s", line);
}
