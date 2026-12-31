/*
 * vkh_loader.h - GTA2 on Android (docs/android.md), stage 2: Vulkan's entry
 * points, loaded from libvulkan.so with dlopen, so no library links Vulkan
 * and a tablet without it still runs the game in software.
 *
 * Every entry point the helper (vkh.c) and its callers use is a function
 * pointer named as Vulkan's own function, so callers write plain
 * vkCmdDraw(...). They are hidden: libmain.so exports none of them, so they
 * can never stand in for libvulkan.so's own symbols.
 *
 *   vkh_load            dlopen libvulkan.so and the global functions;
 *   vkh_load_instance   the instance functions, once the instance exists;
 *   vkh_load_device     the device functions, once the device exists.
 *
 * Each returns 0, or -1 with the missing name in vkh_load_missing().
 */
#ifndef GTA2_VKH_LOADER_H
#define GTA2_VKH_LOADER_H

#define VK_NO_PROTOTYPES
#ifndef VK_USE_PLATFORM_ANDROID_KHR
#define VK_USE_PLATFORM_ANDROID_KHR        /* VK_KHR_android_surface's names */
#endif
#include <stddef.h>
#include <vulkan/vulkan.h>

/* Found through vkGetInstanceProcAddr(NULL, ...). */
#define VKH_GLOBAL_FUNCS(X) \
    X(vkCreateInstance) \
    X(vkEnumerateInstanceExtensionProperties)

/* Found through vkGetInstanceProcAddr(instance, ...): the instance's own and
 * its extensions' (VK_KHR_surface, VK_KHR_android_surface). */
#define VKH_INSTANCE_FUNCS(X) \
    X(vkDestroyInstance) \
    X(vkEnumeratePhysicalDevices) \
    X(vkGetPhysicalDeviceProperties) \
    X(vkGetPhysicalDeviceProperties2) \
    X(vkGetPhysicalDeviceFeatures2) \
    X(vkGetPhysicalDeviceQueueFamilyProperties) \
    X(vkGetPhysicalDeviceMemoryProperties) \
    X(vkGetPhysicalDeviceFormatProperties) \
    X(vkEnumerateDeviceExtensionProperties) \
    X(vkCreateDevice) \
    X(vkGetDeviceProcAddr) \
    X(vkDestroySurfaceKHR) \
    X(vkGetPhysicalDeviceSurfaceSupportKHR) \
    X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) \
    X(vkGetPhysicalDeviceSurfaceFormatsKHR) \
    X(vkGetPhysicalDeviceSurfacePresentModesKHR) \
    X(vkCreateAndroidSurfaceKHR)

/* Found through vkGetDeviceProcAddr: Vulkan 1.3's core and the device
 * extensions vkh_init requires (VK_KHR_push_descriptor, VK_KHR_swapchain). */
#define VKH_DEVICE_FUNCS(X) \
    X(vkDestroyDevice) \
    X(vkGetDeviceQueue) \
    X(vkDeviceWaitIdle) \
    X(vkQueueSubmit2) \
    X(vkQueueWaitIdle) \
    X(vkCreateCommandPool) \
    X(vkDestroyCommandPool) \
    X(vkAllocateCommandBuffers) \
    X(vkFreeCommandBuffers) \
    X(vkBeginCommandBuffer) \
    X(vkEndCommandBuffer) \
    X(vkResetCommandBuffer) \
    X(vkCreateSemaphore) \
    X(vkDestroySemaphore) \
    X(vkGetSemaphoreCounterValue) \
    X(vkWaitSemaphores) \
    X(vkSignalSemaphore) \
    X(vkAllocateMemory) \
    X(vkFreeMemory) \
    X(vkMapMemory) \
    X(vkUnmapMemory) \
    X(vkCreateBuffer) \
    X(vkDestroyBuffer) \
    X(vkGetBufferMemoryRequirements) \
    X(vkBindBufferMemory) \
    X(vkCreateImage) \
    X(vkDestroyImage) \
    X(vkGetImageMemoryRequirements) \
    X(vkBindImageMemory) \
    X(vkCreateImageView) \
    X(vkDestroyImageView) \
    X(vkCreateSampler) \
    X(vkDestroySampler) \
    X(vkCreateShaderModule) \
    X(vkDestroyShaderModule) \
    X(vkCreateDescriptorSetLayout) \
    X(vkDestroyDescriptorSetLayout) \
    X(vkCreatePipelineLayout) \
    X(vkDestroyPipelineLayout) \
    X(vkCreatePipelineCache) \
    X(vkDestroyPipelineCache) \
    X(vkGetPipelineCacheData) \
    X(vkCreateGraphicsPipelines) \
    X(vkCreateComputePipelines) \
    X(vkDestroyPipeline) \
    X(vkCmdPipelineBarrier2) \
    X(vkCmdBeginRendering) \
    X(vkCmdEndRendering) \
    X(vkCmdBindPipeline) \
    X(vkCmdPushConstants) \
    X(vkCmdPushDescriptorSetKHR) \
    X(vkCmdBindVertexBuffers) \
    X(vkCmdBindIndexBuffer) \
    X(vkCmdSetViewport) \
    X(vkCmdSetScissor) \
    X(vkCmdSetDepthTestEnable) \
    X(vkCmdSetDepthWriteEnable) \
    X(vkCmdSetDepthCompareOp) \
    X(vkCmdSetCullMode) \
    X(vkCmdDraw) \
    X(vkCmdDrawIndexed) \
    X(vkCmdDispatch) \
    X(vkCmdCopyBuffer) \
    X(vkCmdCopyBufferToImage) \
    X(vkCmdCopyImage) \
    X(vkCmdCopyImageToBuffer) \
    X(vkCmdBlitImage) \
    X(vkCreateSwapchainKHR) \
    X(vkDestroySwapchainKHR) \
    X(vkGetSwapchainImagesKHR) \
    X(vkAcquireNextImageKHR) \
    X(vkQueuePresentKHR)

#define VKH_DECLARE(name) extern __attribute__((visibility("hidden"))) PFN_##name name;
extern __attribute__((visibility("hidden"))) PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr;
/* NULL when the loader is Vulkan 1.0's (no vkEnumerateInstanceVersion). */
extern __attribute__((visibility("hidden"))) PFN_vkEnumerateInstanceVersion vkEnumerateInstanceVersion;
VKH_GLOBAL_FUNCS(VKH_DECLARE)
VKH_INSTANCE_FUNCS(VKH_DECLARE)
VKH_DEVICE_FUNCS(VKH_DECLARE)
#undef VKH_DECLARE

int vkh_load(char *why, size_t n);         /* 0, or -1 with the reason in why */
int vkh_load_instance(VkInstance i);
int vkh_load_device(VkDevice d);
const char *vkh_load_missing(void);        /* the entry point the last failed load lacked */
void vkh_unload(void);                     /* every pointer back to NULL (libvulkan.so stays loaded) */

#endif
