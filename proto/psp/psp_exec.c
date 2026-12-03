// Chain-load another EBOOT the way RetroArch does (PSPURP launch protocol, DESIGN.md section 2):
// kernel_functions.prx loaded into the kernel partition -> exitspawn_kernel(eboot, argsize, argp)
// = sceKernelLoadExecVSHMs2 with key "game". argp is the NUL-separated argv.
// Same code as FAKE-08 (platform/psp/source/psp_exec.c), plain C, plus argv passing.
#include "psp_exec.h"
#include <pspkernel.h>
#include <pspmodulemgr.h>
#include <psploadexec.h>
#include <sys/stat.h>
#include <stdio.h>
#include <string.h>

void exitspawn_kernel(const char* fileName, SceSize args, void* argp);

// import stub for kernel_functions.prx (what psp-build-exports -s would generate)
__asm__(
	"	.set push\n"
	"	.pushsection .rodata.sceResident, \"a\"\n"
	"	.word 0\n"
	"__stub_modulestr_kernel_functions:\n"
	"	.asciz \"kernel_functions\"\n"
	"	.align 2\n"
	"	.popsection\n"
	"	.pushsection .lib.stub, \"a\", @progbits\n"
	"	.word __stub_modulestr_kernel_functions\n"
	"	.word 0x40090000\n"
	"	.word 0x00010005\n"
	"	.word __stub_idtable_kernel_functions\n"
	"	.word __stub_text_kernel_functions\n"
	"	.popsection\n"
	"	.pushsection .rodata.sceNid, \"a\"\n"
	"__stub_idtable_kernel_functions:\n"
	"	.word 0xC2E1F88E\n"
	"	.popsection\n"
	"	.pushsection .sceStub.text, \"ax\", @progbits\n"
	"__stub_text_kernel_functions:\n"
	"	.set noreorder\n"
	"	.globl exitspawn_kernel\n"
	"	.type exitspawn_kernel, @function\n"
	"	.ent exitspawn_kernel, 0\n"
	"exitspawn_kernel:\n"
	"	jr $ra\n"
	"	nop\n"
	"	.end exitspawn_kernel\n"
	"	.size exitspawn_kernel, .-exitspawn_kernel\n"
	"	.popsection\n"
	"	.set pop\n");

// libc stat (sceIoGetstat underneath, same library as fopen)
static int exists(const char* p) {
	struct stat st;
	return stat(p, &st) == 0;
}

static int load_prx(const char* prx) {
	SceKernelLMOption opt;
	memset(&opt, 0, sizeof opt);
	opt.size = sizeof opt;
	opt.mpidtext = opt.mpiddata = 1; // kernel partition
	opt.access = 1;
	int id = sceKernelLoadModule(prx, 0, &opt);
	if (id >= 0) {
		int st = 0;
		id = sceKernelStartModule(id, (int)strlen(prx) + 1, (void*)prx, &st, NULL);
	}
	return id;
}

static void dir_of(char* out, int n, const char* path) {
	snprintf(out, n, "%s", path);
	char* s = strrchr(out, '/');
	if (s) *s = 0;
}

int psp_exec_eboot(const char* eboot, int argc, const char* const* argv, const char* own_dir, char* err, int errlen) {
	static char prx[320], dir[256], args[1024];
	if (!exists(eboot)) {
		snprintf(err, errlen, "missing %s", eboot);
		return -1;
	}
	// argp: argv[0] (default: the EBOOT itself) then argv[1..], each NUL-terminated
	int len = 0;
	const char* a0 = argc > 0 && argv && argv[0] ? argv[0] : eboot;
	for (int i = 0; i < (argc > 0 ? argc : 1); i++) {
		const char* s = i == 0 ? a0 : argv[i];
		int l = (int)strlen(s) + 1;
		if (len + l > (int)sizeof args) { snprintf(err, errlen, "arguments too long"); return -3; }
		memcpy(args + len, s, l);
		len += l;
	}
	// kernel_functions.prx: own folder, the folder of the EBOOT being started (the launcher when
	// returning), RetroArch
	const char* dirs[3];
	int nd = 0;
	if (own_dir && *own_dir) dirs[nd++] = own_dir;
	dir_of(dir, sizeof dir, eboot);
	dirs[nd++] = dir;
	dirs[nd++] = "ms0:/PSP/GAME/RetroArch";
	for (int i = 0; i < nd; i++) {
		snprintf(prx, sizeof prx, "%s/kernel_functions.prx", dirs[i]);
		if (exists(prx) && load_prx(prx) >= 0) {
			exitspawn_kernel(eboot, len, args);
			break; // only returns on failure
		}
	}
	// fallback (works on some CFWs from user mode)
	struct SceKernelLoadExecParam p;
	memset(&p, 0, sizeof p);
	p.size = sizeof p;
	p.args = len;
	p.argp = args;
	int r = sceKernelLoadExec(eboot, &p);
	snprintf(err, errlen, "could not start %s (%08X)", eboot, r);
	return -2;
}
