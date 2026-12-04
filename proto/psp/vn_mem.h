#ifndef VN_MEM_H
#define VN_MEM_H
/* read-only user-memory accounting (see vn_mem.c) */
unsigned vm_free_kb(void);              /* sceKernelTotalFreeMemSize in KB */
void vm_note(const char *tag);          /* "memstep=<tag> free_kb max_kb d_kb" (change since the previous note) */
int vm_module_count(void);
void vm_list(const char *tag);          /* "modules=" + "threads=" lines (stack used/size, addresses) */
#endif
