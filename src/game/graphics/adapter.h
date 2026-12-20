#pragma once

#include <vulkan/vulkan.h>

enum { NABBIT_NO_VULKAN = -1, NABBIT_NO_PRESENT_QUEUE = -2, NABBIT_QUEUE_ALLOCATION_FAILED = -3 };

int nabbit_select_adapter(const VkPhysicalDevice *devices, uint32_t count, VkSurfaceKHR surface,
                          int preferred, uint32_t *family);
