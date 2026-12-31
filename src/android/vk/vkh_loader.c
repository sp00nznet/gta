/*
 * Adapted from ps3recomp (MIT, Copyright (c) 2026 Ned Heller / sp00nznet),
 * libs/video/rsx_vulkan_backend.c at e85647a, lines 313-382; see
 * src/android/vk/LICENSE.ps3recomp.txt.
 *
 * vkh_loader.c - GTA2 on Android (docs/android.md), stage 2: libvulkan.so by
 * dlopen and Vulkan's entry points by name (vkh_loader.h). ps3recomp's
 * loader, narrowed to Android: one library, three X-macro lists, and the
 * missing name kept for the caller's fallback line.
 */
#include "vkh_loader.h"

#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

#define VKH_DEFINE(name) PFN_##name name;
PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr;
PFN_vkEnumerateInstanceVersion vkEnumerateInstanceVersion;
VKH_GLOBAL_FUNCS(VKH_DEFINE)
VKH_INSTANCE_FUNCS(VKH_DEFINE)
VKH_DEVICE_FUNCS(VKH_DEFINE)
#undef VKH_DEFINE

static void *g_lib;
static const char *g_missing = "";

const char *vkh_load_missing(void) { return g_missing; }

int vkh_load(char *why, size_t n)
{
    if (!g_lib) {
        g_lib = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
        if (!g_lib) {
            const char *e = dlerror();
            snprintf(why, n, "no Vulkan loader (dlopen libvulkan.so: %s)", e ? e : "no reason given");
            return -1;
        }
    }
    vkGetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)dlsym(g_lib, "vkGetInstanceProcAddr");
    if (!vkGetInstanceProcAddr) {
        g_missing = "vkGetInstanceProcAddr";
        snprintf(why, n, "libvulkan.so has no vkGetInstanceProcAddr");
        return -1;
    }
    /* Vulkan 1.1's; a 1.0 loader has none, and vkh_init then reports Vulkan 1.0. */
    vkEnumerateInstanceVersion =
        (PFN_vkEnumerateInstanceVersion)vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkEnumerateInstanceVersion");
#define LOAD_G(name) \
    if (!(name = (PFN_##name)vkGetInstanceProcAddr(VK_NULL_HANDLE, #name))) { \
        g_missing = #name; \
        snprintf(why, n, "libvulkan.so has no global function " #name); \
        return -1; \
    }
    VKH_GLOBAL_FUNCS(LOAD_G)
#undef LOAD_G
    return 0;
}

int vkh_load_instance(VkInstance i)
{
#define LOAD_I(name) \
    if (!(name = (PFN_##name)vkGetInstanceProcAddr(i, #name))) { \
        g_missing = #name; \
        fprintf(stderr, "[vkh] missing instance function " #name "\n"); \
        return -1; \
    }
    VKH_INSTANCE_FUNCS(LOAD_I)
#undef LOAD_I
    return 0;
}

int vkh_load_device(VkDevice d)
{
#define LOAD_D(name) \
    if (!(name = (PFN_##name)vkGetDeviceProcAddr(d, #name))) { \
        g_missing = #name; \
        fprintf(stderr, "[vkh] missing device function " #name "\n"); \
        return -1; \
    }
    VKH_DEVICE_FUNCS(LOAD_D)
#undef LOAD_D
    return 0;
}

void vkh_unload(void)
{
#define CLEAR(name) name = NULL;
    VKH_GLOBAL_FUNCS(CLEAR)
    VKH_INSTANCE_FUNCS(CLEAR)
    VKH_DEVICE_FUNCS(CLEAR)
#undef CLEAR
    vkGetInstanceProcAddr = NULL;
    vkEnumerateInstanceVersion = NULL;
    /* libvulkan.so stays loaded: a GPU driver is not made to be unloaded, and vkh_load takes it again. */
}
