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
    uint32_t width, height;
} OverlayTarget;

static inline bool overlay_busy(void) { return false; }
static inline void overlay_draw(VkCommandBuffer cb, const OverlayTarget *target) { (void)cb; (void)target; }
static inline void overlay_loading(VkCommandBuffer cb, const OverlayTarget *target) { (void)cb; (void)target; }
static inline void overlay_notice(const char *title, const char *message) { fprintf(stderr, "%s: %s\n", title, message); }
static inline void overlay_user_textures_prepare(VkImageView (*view_of)(uint32_t, const void *)) { (void)view_of; }
