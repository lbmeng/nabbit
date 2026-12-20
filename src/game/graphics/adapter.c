#include "adapter.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int present_family(VkPhysicalDevice device, VkSurfaceKHR surface)
{
    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(device, &count, NULL);
    if (!count)
        return NABBIT_NO_PRESENT_QUEUE;
    VkQueueFamilyProperties *queues = calloc(count, sizeof *queues);
    if (!queues)
        return NABBIT_QUEUE_ALLOCATION_FAILED;
    vkGetPhysicalDeviceQueueFamilyProperties(device, &count, queues);
    int chosen = NABBIT_NO_PRESENT_QUEUE;
    const VkQueueFlags required = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
    for (uint32_t i = 0; i < count; ++i) {
        VkBool32 present = VK_FALSE;
        if (queues[i].queueCount && (queues[i].queueFlags & required) == required
            && vkGetPhysicalDeviceSurfaceSupportKHR(device, i, surface, &present) == VK_SUCCESS
            && present) {
            chosen = (int)i;
            break;
        }
    }
    free(queues);
    return chosen;
}

int nabbit_select_adapter(const VkPhysicalDevice *devices, uint32_t count, VkSurfaceKHR surface,
                          int preferred, uint32_t *family)
{
    int best = NABBIT_NO_VULKAN, best_score = -100;
    for (uint32_t i = 0; i < count; ++i) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(devices[i], &p);
        fprintf(stderr, "[vk] gpu %u: %s (api %u.%u.%u)\n", i, p.deviceName,
                VK_API_VERSION_MAJOR(p.apiVersion), VK_API_VERSION_MINOR(p.apiVersion),
                VK_API_VERSION_PATCH(p.apiVersion));
        if (p.apiVersion < VK_API_VERSION_1_1)
            continue;
        if (best == NABBIT_NO_VULKAN)
            best = NABBIT_NO_PRESENT_QUEUE;
        int score = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU     ? 3
                    : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2
                                                                             : 1;
        if (p.apiVersion < VK_API_VERSION_1_2)
            score -= 3;
        // Prefer the native driver to the Windows D3D12 compatibility layer.
        if (!strncmp(p.deviceName, "Microsoft Direct3D12", 20))
            score -= 4;
        if ((int)i == preferred)
            score = 100;
        if (score <= best_score)
            continue;

        // Presentation support belongs to a device/surface pair. Keep the
        // previous candidate if this higher-ranked adapter cannot present.
        int queue = present_family(devices[i], surface);
        if (queue == NABBIT_QUEUE_ALLOCATION_FAILED)
            return queue;
        if (queue < 0) {
            fprintf(stderr, "[vk] gpu %u has no graphics+compute+present queue for this window\n",
                    i);
            if ((int)i == preferred)
                return NABBIT_NO_PRESENT_QUEUE;
            continue;
        }
        best = (int)i;
        best_score = score;
        *family = (uint32_t)queue;
    }
    return best;
}
