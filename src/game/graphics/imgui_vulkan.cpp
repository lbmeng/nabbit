#include "imgui_frame.h"
#include "imgui.h"
#include "backends/imgui_impl_vulkan.h"
#include "overlay.h"

#include <cstdio>

using nabbit::frame;

static VkRenderPass render_pass;

static void check_result(VkResult result)
{
    if (result < 0)
        std::fprintf(stderr, "[settings] Vulkan error %d\n", result);
}

bool overlay_busy(void)
{
    return frame.visible.load();
}

void overlay_draw(VkCommandBuffer command, const OverlayTarget *target)
{
    if (!overlay_busy())
        return;
    std::lock_guard guard(frame.lock);
    if (!frame.visible)
        return;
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
        init.DescriptorPoolSize = IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE;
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
    ImGui_ImplVulkan_RenderDrawData(draw, command);
    frame.pending = false;
}

void overlay_shutdown(void)
{
    std::lock_guard guard(frame.lock);
    frame.visible = false;
    frame.pending = false;
    if (render_pass)
        ImGui_ImplVulkan_Shutdown();
    render_pass = VK_NULL_HANDLE;
    if (ImGui::GetCurrentContext())
        ImGui::DestroyContext();
}
