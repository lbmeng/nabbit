#include "graphics/adapter.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(test)                                            \
    do {                                                       \
        if (!(test)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #test); \
            exit(1);                                           \
        }                                                      \
    } while (0)

typedef struct {
    VkPhysicalDeviceProperties properties;
    VkBool32 present;
    VkResult query;
} Device;

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceProperties(VkPhysicalDevice device,
                                                         VkPhysicalDeviceProperties *properties)
{
    *properties = ((Device *)device)->properties;
}

VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceQueueFamilyProperties(
    VkPhysicalDevice device, uint32_t *count, VkQueueFamilyProperties *families)
{
    (void)device;
    if (families) {
        CHECK(*count == 2);
        families[0] =
            (VkQueueFamilyProperties){.queueCount = 1, .queueFlags = VK_QUEUE_GRAPHICS_BIT};
        families[1] = (VkQueueFamilyProperties){
            .queueCount = 1, .queueFlags = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT};
    }
    *count = 2;
}

VKAPI_ATTR VkResult VKAPI_CALL vkGetPhysicalDeviceSurfaceSupportKHR(VkPhysicalDevice device,
                                                                    uint32_t family,
                                                                    VkSurfaceKHR surface,
                                                                    VkBool32 *supported)
{
    CHECK(family == 1 && surface == VK_NULL_HANDLE);
    *supported = ((Device *)device)->present;
    return ((Device *)device)->query;
}

int main(void)
{
    Device dedicated = {.properties = {.apiVersion = VK_API_VERSION_1_2,
                                       .deviceType = VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU}};
    Device integrated = {.properties = {.apiVersion = VK_API_VERSION_1_2,
                                        .deviceType = VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU},
                         .present = VK_TRUE};
    VkPhysicalDevice list[] = {(VkPhysicalDevice)&dedicated, (VkPhysicalDevice)&integrated};
    VkPhysicalDevice reversed[] = {list[1], list[0]};
    uint32_t family = UINT32_MAX;
    CHECK(nabbit_select_adapter(list, 2, VK_NULL_HANDLE, -1, &family) == 1 && family == 1);
    CHECK(nabbit_select_adapter(reversed, 2, VK_NULL_HANDLE, -1, &family) == 0 && family == 1);
    CHECK(nabbit_select_adapter(list, 2, VK_NULL_HANDLE, 0, &family) == NABBIT_NO_PRESENT_QUEUE);
    dedicated.present = VK_TRUE;
    dedicated.query = VK_ERROR_SURFACE_LOST_KHR;
    CHECK(nabbit_select_adapter(list, 2, VK_NULL_HANDLE, -1, &family) == 1);
    dedicated.query = VK_SUCCESS;
    CHECK(nabbit_select_adapter(list, 2, VK_NULL_HANDLE, -1, &family) == 0);
    CHECK(nabbit_select_adapter(list, 2, VK_NULL_HANDLE, 1, &family) == 1);
    strcpy(dedicated.properties.deviceName, "Microsoft Direct3D12 (GPU)");
    CHECK(nabbit_select_adapter(list, 2, VK_NULL_HANDLE, -1, &family) == 1);
    integrated.present = dedicated.present = VK_FALSE;
    CHECK(nabbit_select_adapter(list, 2, VK_NULL_HANDLE, -1, &family) == NABBIT_NO_PRESENT_QUEUE);
    dedicated.properties.apiVersion = integrated.properties.apiVersion = VK_API_VERSION_1_0;
    CHECK(nabbit_select_adapter(list, 2, VK_NULL_HANDLE, -1, &family) == NABBIT_NO_VULKAN);
    return 0;
}
