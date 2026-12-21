#include "imgui_frame.h"
#include "imgui.h"
#include "backends/imgui_impl_vulkan.h"
#include "overlay.h"

#include <algorithm>
#include <cstdio>

using nabbit::frame;

static VkRenderPass render_pass;

static void check_result(VkResult result)
{
    if (result < 0)
        std::fprintf(stderr, "[settings] Vulkan error %d\n", result);
}

// The renderer lock protects this reusable scene copy. The swapchain and
// offscreen targets drain submissions before changing extent.
struct Scene {
    VkDevice device;
    VkImage image;
    VkDeviceMemory memory;
    VkImageView view;
    VkDescriptorSet texture;
    VkFormat format;
    uint32_t width, height, levels;
};

static Scene scene{};

static void release_scene()
{
    if (scene.texture)
        ImGui_ImplVulkan_RemoveTexture(scene.texture);
    if (scene.view)
        vkDestroyImageView(scene.device, scene.view, nullptr);
    if (scene.image)
        vkDestroyImage(scene.device, scene.image, nullptr);
    if (scene.memory)
        vkFreeMemory(scene.device, scene.memory, nullptr);
    scene = {};
}

static bool create_scene(const OverlayTarget &t)
{
    scene.device = t.dev;
    scene.width = t.width;
    scene.height = t.height;
    scene.format = t.format;
    VkFormatProperties support;
    vkGetPhysicalDeviceFormatProperties(t.phys, t.format, &support);
    constexpr VkFormatFeatureFlags needed = VK_FORMAT_FEATURE_BLIT_SRC_BIT
                                            | VK_FORMAT_FEATURE_BLIT_DST_BIT
                                            | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    if ((support.optimalTilingFeatures & needed) == needed) {
        // Successive linear reductions average the scene instead of picking a
        // sparse set of sharp samples. Keep a similar radius at different DPIs.
        while ((std::min(t.width, t.height) >> scene.levels) >= 64)
            ++scene.levels;
    }
    VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    image.imageType = VK_IMAGE_TYPE_2D;
    image.extent =
        scene.levels ? VkExtent3D{t.width / 2, t.height / 2, 1} : VkExtent3D{t.width, t.height, 1};
    image.mipLevels = std::max(1u, scene.levels);
    image.arrayLayers = 1;
    image.format = t.format;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    if (scene.levels > 1)
        image.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (vkCreateImage(t.dev, &image, nullptr, &scene.image) != VK_SUCCESS)
        return false;

    VkMemoryRequirements requirements;
    VkPhysicalDeviceMemoryProperties properties;
    vkGetImageMemoryRequirements(t.dev, scene.image, &requirements);
    vkGetPhysicalDeviceMemoryProperties(t.phys, &properties);
    for (uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
        if (!(requirements.memoryTypeBits & (1u << i))
            || !(properties.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
            continue;
        VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocation.memoryTypeIndex = i;
        allocation.allocationSize = requirements.size;
        if (vkAllocateMemory(t.dev, &allocation, nullptr, &scene.memory) == VK_SUCCESS)
            break;
        scene.memory = VK_NULL_HANDLE;
    }
    if (!scene.memory || vkBindImageMemory(t.dev, scene.image, scene.memory, 0) != VK_SUCCESS)
        return false;

    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.image = scene.image;
    view.format = t.format;
    view.components.a = VK_COMPONENT_SWIZZLE_ONE;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, image.mipLevels - 1, 1, 0, 1};
    return vkCreateImageView(t.dev, &view, nullptr, &scene.view) == VK_SUCCESS;
}

static bool copy_scene(VkCommandBuffer cb, const OverlayTarget &t)
{
    if (scene.width != t.width || scene.height != t.height || scene.format != t.format) {
        release_scene();
        if (!create_scene(t)) {
            release_scene();
            // Avoid retrying an allocation failure on every frame of the same surface
            scene.width = t.width;
            scene.height = t.height;
            scene.format = t.format;
            std::fprintf(stderr,
                         "[settings] Cannot allocate scene copy, drawing opaque controls\n");
        }
    }
    if (!scene.view)
        return false;
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = scene.image;
    // Previous frames may still be sampling the last level or copying the intermediate levels
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, std::max(1u, scene.levels), 0, 1};
    b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
    b.subresourceRange.levelCount = 1;
    b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    if (!scene.levels) {
        VkImageCopy copy{};
        copy.srcSubresource = copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.extent = {t.width, t.height, 1};
        vkCmdCopyImage(cb, t.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, scene.image, b.oldLayout,
                       1, &copy);
    }
    for (uint32_t level = 0; level < scene.levels; ++level) {
        if (level) {
            b.subresourceRange.baseMipLevel = level - 1;
            b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            b.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 0, 0, nullptr, 0, nullptr, 1, &b);
        }
        VkImageBlit region{};
        region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level ? level - 1 : 0, 0, 1};
        region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
        int w = t.width >> level, h = t.height >> level;
        region.srcOffsets[1] = {w, h, 1};
        region.dstOffsets[1] = {w / 2, h / 2, 1};
        vkCmdBlitImage(cb, level ? scene.image : t.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       scene.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region,
                       VK_FILTER_LINEAR);
    }
    b.subresourceRange.baseMipLevel = std::max(1u, scene.levels) - 1;
    b.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &b);
    return true;
}

bool overlay_busy(void)
{
    return frame.visible.load();
}

static void draw_panel(VkCommandBuffer command, const OverlayTarget *target, bool blend)
{
    ImDrawData *draw = ImGui::GetDrawData();
    if (!draw || draw->DisplaySize.x <= 0 || draw->DisplaySize.y <= 0)
        return;

    ImGui_ImplVulkan_PipelineInfo pipeline{};
    pipeline.RenderPass = target->pass;
    if (!render_pass) {
        ImGui_ImplVulkan_InitInfo init{};
        init.ApiVersion = VK_API_VERSION_1_1;
        init.Instance = target->inst;
        init.PhysicalDevice = target->phys;
        init.Device = target->dev;
        init.QueueFamily = target->qfam;
        init.Queue = target->queue;
        init.PipelineCache = target->cache;
        init.PipelineInfoMain = pipeline;
        init.DescriptorPoolSize = IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE + 1;
        // Buffer reuse follows the renderer's submission slots, even on a two-image surface
        init.MinImageCount = 2;
        init.ImageCount = target->frames;
        init.CheckVkResultFn = check_result;
        if (!ImGui_ImplVulkan_Init(&init))
            return;
    } else if (target->pass != render_pass) {
        // Swapchain replacement has already idled the device
        ImGui_ImplVulkan_CreateMainPipeline(&pipeline);
    }
    render_pass = target->pass;
    draw->FramebufferScale =
        ImVec2(target->width / draw->DisplaySize.x, target->height / draw->DisplaySize.y);
    if (blend && !scene.texture)
        scene.texture =
            ImGui_ImplVulkan_AddTexture(scene.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    if (blend && scene.texture) {
        // Mix the scene back once so overlapping widgets share the same transparency
        const ImU32 scene_tint = ImGui::ColorConvertFloat4ToU32({1, 1, 1, 0.30f});
        ImDrawList mix(ImGui::GetDrawListSharedData());
        mix._ResetForNewFrame();
        mix.PushClipRect({0, 0}, draw->DisplaySize);
        const ImVec2 size = draw->DisplaySize;
        mix.AddImageRounded((ImTextureID)scene.texture, {frame.left, frame.top},
                            {frame.right, frame.bottom}, {frame.left / size.x, frame.top / size.y},
                            {frame.right / size.x, frame.bottom / size.y}, scene_tint,
                            frame.radius);
        mix.PopClipRect();
        ImDrawData composed = *draw;
        composed.AddDrawList(&mix);
        ImGui_ImplVulkan_RenderDrawData(&composed, command);
    } else {
        ImGui_ImplVulkan_RenderDrawData(draw, command);
    }
    frame.pending = false;
}

void overlay_draw(VkCommandBuffer cb, const OverlayTarget *target)
{
    std::lock_guard guard(frame.lock);
    if (!target->image) {
        if (frame.visible)
            draw_panel(cb, target, false);
        return;
    }

    bool blend = frame.visible && copy_scene(cb, *target);
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    b.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    b.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = target->image;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, nullptr, 0, nullptr,
                         1, &b);

    // Complete the final layout transition even if SDL dismissed the menu during readback
    VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    pass.renderPass = target->pass;
    pass.framebuffer = target->framebuffer;
    pass.renderArea.extent = {target->width, target->height};
    vkCmdBeginRenderPass(cb, &pass, VK_SUBPASS_CONTENTS_INLINE);
    if (frame.visible)
        draw_panel(cb, target, blend);
    vkCmdEndRenderPass(cb);
}

void overlay_shutdown(void)
{
    std::lock_guard guard(frame.lock);
    frame.visible = false;
    frame.pending = false;
    release_scene();
    if (render_pass)
        ImGui_ImplVulkan_Shutdown();
    render_pass = VK_NULL_HANDLE;
    if (ImGui::GetCurrentContext())
        ImGui::DestroyContext();
}
