/* Read-only state sampling for the audited 2004 freeware PE. Mach checked
 * reads make unavailable/loading objects null in the trace instead of
 * dereferencing a stale guest pointer. No guest function is called. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#ifdef __ANDROID__
#include "android_vm_read.h"    /* GTA2 on Android (docs/android.md): process_vm_readv in place of mach */
#else
#include <mach/mach.h>
#include <mach/mach_vm.h>
#endif
#include "win32hle.h"
#include "gta2_diagnostics.h"

static FILE *g_log;
static uint32_t g_next;
static uint16_t (*g_read_host_keys)(void);

static int read_at(uint32_t base, unsigned offset, void *dst, size_t size) {
    uint64_t va = (uint64_t)base + offset;
    if (!base || va + size > UINT64_C(0x100000000)) return 0;
#ifdef __ANDROID__
    return android_vm_read(hle_ptr((uint32_t)va), dst, size);
#else
    mach_vm_size_t copied = 0;
    return mach_vm_read_overwrite(mach_task_self(), (mach_vm_address_t)(uintptr_t)hle_ptr((uint32_t)va),
                                  size, (mach_vm_address_t)(uintptr_t)dst, &copied) == KERN_SUCCESS
        && copied == size;
#endif
}
static uint32_t pointer_at(uint32_t base, unsigned offset) {
    uint32_t value = 0;
    return read_at(base, offset, &value, sizeof value) ? value : 0;
}
static void number(const char *name, uint32_t base, unsigned offset, int is_signed) {
    uint32_t value = 0;
    fprintf(g_log, ",\"%s\":", name);
    if (!read_at(base, offset, &value, sizeof value)) fputs("null", g_log);
    else if (is_signed) fprintf(g_log, "%d", (int32_t)value);
    else fprintf(g_log, "%u", value);
}
static void position(const char *name, uint32_t object, unsigned offset) {
    int32_t xyz[3];
    fprintf(g_log, ",\"%s\":", name);
    if (!read_at(object, offset, xyz, sizeof xyz)) fputs("null", g_log);
    else fprintf(g_log, "[%d,%d,%d]", xyz[0], xyz[1], xyz[2]);
}
static void close_log(void) { if (g_log) fclose(g_log); g_log = NULL; }

int gta2_diagnostics_start(uint16_t (*read_host_keys)(void)) {
    const char *path = getenv("GTA2_STATE_LOG");
    if (!path) return 0;
    g_log = fopen(path, "w");
    if (!g_log) { fprintf(stderr, "[diagnostics] cannot open state log: %s\n", path); return -1; }
    atexit(close_log);
    g_read_host_keys = read_host_keys;
    fputs("{\"kind\":\"metadata\",\"schema\":1,\"pe_timestamp\":\"408EC2AC\","
          "\"scope\":\"read-only one-second state samples, not deterministic replay\"}\n", g_log);
    return 0;
}
void gta2_diagnostics_pump(uint32_t now) {
    if (!g_log || (int32_t)(now - g_next) < 0) return;
    g_next = now + 1000;
    uint32_t game = pointer_at(0x005EB4FCu, 0);
    uint32_t frontend = pointer_at(0x005EB160u, 0);
    uint32_t player = pointer_at(game, 0x38), ped = pointer_at(player, 0x2C4);
    uint32_t vehicle = pointer_at(ped, 0x16C), sprite = pointer_at(vehicle, 0x50);
    uint32_t physics = pointer_at(ped, 0x168);
    fprintf(g_log, "{\"kind\":\"state\",\"time_ms\":%u,\"game\":%u,\"player\":%u,\"ped\":%u,\"vehicle\":%u",
            now, game, player, ped, vehicle);
    number("frontend", 0x00595018u, 0, 0);
    number("input_mode", 0x005ECAC8u, 0x38, 0);
    number("input_bits", 0x005ECAC8u, 4, 0);
    number("frontend_mode", frontend, 0x110, 0);
    uint16_t page;
    fputs(",\"frontend_page\":", g_log);
    int has_page = read_at(frontend, 0x11E, &page, sizeof page);
    if (has_page) fprintf(g_log, "%u", page); else fputs("null", g_log);
    uint16_t cursor, name[9];
    fputs(",\"menu_cursor\":", g_log);
    if (has_page && page < 17 && read_at(frontend, 0x122 + page * 0xBCA + 0xBC6, &cursor, 2))
        fprintf(g_log, "%u", cursor);
    else fputs("null", g_log);
    fputs(",\"edit_name\":", g_log);
    if (read_at(frontend, 0xC98C, name, sizeof name)) {
        fputc('"', g_log);
        for (int i = 0; i < 9 && name[i]; i++) fprintf(g_log, "\\u%04x", name[i]);
        fputc('"', g_log);
    } else fputs("null", g_log);
    number("game_state", game, 0, 0);
    number("cash", player, 0x2D4, 1);
    position("ped_position_q14", ped, 0x1AC);
    position("vehicle_position_q14", sprite, 0x14);
    uint16_t heading;
    fputs(",\"heading_u16\":", g_log);
    if (read_at(vehicle ? sprite : physics, vehicle ? 0 : 0x40, &heading, 2)) fprintf(g_log, "%u", heading);
    else fputs("null", g_log);
    uint16_t tick;
    fputs(",\"world_tick_u16\":", g_log);
    if (read_at(0x005E5BF8u, 0, &tick, sizeof tick)) fprintf(g_log, "%u", tick);
    else fputs("null", g_log);
    uint8_t actions[12], prompt;
    fputs(",\"host_key_mask\":", g_log);
    if (g_read_host_keys) fprintf(g_log, "%u", g_read_host_keys()); else fputs("null", g_log);
    fputs(",\"held_actions\":", g_log);
    if (read_at(player, 0x78, actions, sizeof actions)) {
        unsigned mask = 0;
        for (int i = 0; i < 12; i++) if (actions[i]) mask |= 1u << i;
        fprintf(g_log, "%u", mask);
    } else fputs("null", g_log);
    fputs(",\"quit_prompt\":", g_log);
    if (read_at(player, 0x78A, &prompt, 1)) fprintf(g_log, "%u", prompt);
    else fputs("null", g_log);
    fputs("}\n", g_log);
    fflush(g_log);
}
