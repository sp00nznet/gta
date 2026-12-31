/* GTA2 on Android (docs/android.md): a checked read of this process's
 * memory, in place of the Mac's mach_vm_read_overwrite. A loading or freed
 * guest object reads as nothing instead of faulting. */
#ifndef ANDROID_VM_READ_H
#define ANDROID_VM_READ_H
#include <stddef.h>

/* Copies n bytes from src into dst: 1 when all n were copied, else 0 (a page
 * of src not readable). process_vm_readv on our own pid, which gives EFAULT
 * rather than a signal. */
int android_vm_read(const void *src, void *dst, size_t n);

#endif
