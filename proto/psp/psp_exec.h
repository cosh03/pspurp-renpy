#ifndef PSP_EXEC_H
#define PSP_EXEC_H
// Starts another EBOOT via kernel_functions.prx (looked for in own_dir, then the folder of
// `eboot`, then ms0:/PSP/GAME/RetroArch); falls back to user-mode sceKernelLoadExec.
// argv[0] (NULL/argc 0 = eboot) .. argv[argc-1] become the target's argv. Only returns on failure.
int psp_exec_eboot(const char* eboot, int argc, const char* const* argv, const char* own_dir, char* err, int errlen);
#endif
