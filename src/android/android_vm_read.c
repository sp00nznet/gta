/* GTA2 on Android (docs/android.md): checked reads, as gta2_diagnostics.c,
 * gta2_replay.c and gta2_hd.c make them on the Mac with
 * mach_vm_read_overwrite. The kernel copies from our own address space and
 * answers EFAULT for an unmapped or PROT_NONE page instead of a SIGSEGV.
 * Any other error (the call refused, say by a seccomp or SELinux rule) is
 * said once on stderr, naming the errno; the read still counts as failed. */
#define _GNU_SOURCE
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <unistd.h>
#include "android_vm_read.h"

int android_vm_read(const void *src, void *dst, size_t n) {
    if (!n) return 1;
    struct iovec local = { dst, n }, remote = { (void *)(uintptr_t)src, n };
    ssize_t got = process_vm_readv(getpid(), &local, 1, &remote, 1, 0);
    if (got < 0 && errno != EFAULT) {               /* not an unreadable page: the call itself refused (said once) */
        static int told;
        if (!told) {
            told = 1;
            fprintf(stderr, "[android] process_vm_readv failed: errno %d (%s); checked reads read nothing\n", errno,
                    strerror(errno));
        }
    }
    return got >= 0 && (size_t)got == n;
}
