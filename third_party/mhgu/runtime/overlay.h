#pragma once
#include <stdbool.h>
#include <stdio.h>
#include <vulkan/vulkan.h>

typedef struct {
    VkInstance inst;
    VkPhysicalDevice phys;
    VkDevice dev;
    uint32_t qfam;
    VkQueue queue;
    VkPipelineCache cache;
    VkRenderPass pass;
    uint32_t width, height, frames;
    // When provided, image is in TRANSFER_SRC and pass loads the same attachment
    VkImage image;
    VkFormat format;
    VkFramebuffer framebuffer;
} OverlayTarget;

#ifdef __cplusplus
extern "C" {
#endif
bool overlay_busy(void);
void overlay_draw(VkCommandBuffer cb, const OverlayTarget *target);
void overlay_shutdown(void);
#ifdef __cplusplus
}
#endif

static inline void overlay_notice(const char *title, const char *message) { fprintf(stderr, "%s: %s\n", title, message); }
