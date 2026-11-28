// Third-party implementations compiled once for the Vulkan backend (warnings off):
// volk (the Vulkan loader, loaded at runtime) and the Vulkan Memory Allocator.

#include <volk.h>

#define VMA_IMPLEMENTATION
#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1
#include <vk_mem_alloc.h>
