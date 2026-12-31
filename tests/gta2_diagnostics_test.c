/* Recorder safety test with synthetic guest memory, not a gameplay fixture. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include "win32hle.h"
#include "gta2_diagnostics.h"

int main(void) {
    mach_vm_address_t address = RECOMP_MEM_BASE;
    size_t size = 16u << 20;
    if (mach_vm_allocate(mach_task_self(), &address, size, VM_FLAGS_FIXED) != KERN_SUCCESS) return 1;
    char path[] = "/tmp/gta2-diagnostics-XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0) return 1;
    close(fd);
    setenv("GTA2_STATE_LOG", path, 1);
    MEM32(0x5EB4FC) = 0x800000;
    MEM32(0x800000) = 1;
    MEM32(0x800038) = 0x810000;
    MEM32(0x8102C4) = 0x820000;
    MEM32(0x8102D4) = 500000;
    MEM32(0x8201AC) = 0x28000;
    MEM32(0x8201B0) = 0x34000;
    MEM32(0x8201B4) = 0x8000;
    uint8_t *before = malloc(size);
    if (!before) return 1;
    memcpy(before, (const void *)(uintptr_t)address, size);
    if (gta2_diagnostics_start(NULL)) return 1;
    gta2_diagnostics_pump(0);
    gta2_diagnostics_pump(500); /* no second sample yet */
    if (memcmp(before, (const void *)(uintptr_t)address, size)) return 1;
    MEM32(0x5EB4FC) = 0xFFFFFFF0u; /* deliberately inaccessible */
    gta2_diagnostics_pump(1000);  /* must not fault */
    FILE *file = fopen(path, "r");
    char text[8192] = {0};
    if (!file) return 1;
    fread(text, 1, sizeof text - 1, file);
    fclose(file);
    int samples = 0;
    for (char *p = text; (p = strstr(p, "\"kind\":\"state\"")); p++) samples++;
    int valid = samples == 2 && strstr(text, "\"cash\":500000")
        && strstr(text, "\"ped_position_q14\":[163840,212992,32768]")
        && strstr(text, "\"game\":4294967280") && strstr(text, "\"game_state\":null");
    free(before);
    unlink(path);
    mach_vm_deallocate(mach_task_self(), address, size);
    printf("read-only diagnostics: %s\n", valid ? "PASS" : "FAIL");
    return !valid;
}
