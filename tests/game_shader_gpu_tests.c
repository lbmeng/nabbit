#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>
#include <shaderc/shaderc.h>

#include "nvn/maxwell/shader.h"

#define CHECK(call)                                                                 \
    do {                                                                            \
        VkResult result_ = (call);                                                  \
        if (result_ != VK_SUCCESS) {                                                \
            fprintf(stderr, "line %d: %s returned %d\n", __LINE__, #call, result_); \
            exit(1);                                                                \
        }                                                                           \
    } while (0)

static VkDevice device;
static VkPhysicalDevice physical;
static VkCommandBuffer command;
static shaderc_compiler_t compiler;

static VkDeviceMemory allocate(VkMemoryRequirements requirements, VkMemoryPropertyFlags flags)
{
    VkPhysicalDeviceMemoryProperties properties;
    vkGetPhysicalDeviceMemoryProperties(physical, &properties);
    uint32_t index = 0;
    while (index < properties.memoryTypeCount
           && (!(requirements.memoryTypeBits & (1u << index))
               || (properties.memoryTypes[index].propertyFlags & flags) != flags))
        ++index;
    assert(index < properties.memoryTypeCount);
    VkMemoryAllocateInfo info = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                                 .allocationSize = requirements.size,
                                 .memoryTypeIndex = index};
    VkDeviceMemory memory;
    CHECK(vkAllocateMemory(device, &info, NULL, &memory));
    return memory;
}

static VkImage make_image(VkFormat format, uint32_t size, VkImageUsageFlags usage,
                          VkDeviceMemory *memory)
{
    VkImageCreateInfo info = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                              .imageType = VK_IMAGE_TYPE_2D,
                              .format = format,
                              .extent = {size, size, 1},
                              .mipLevels = 1,
                              .arrayLayers = 1,
                              .samples = VK_SAMPLE_COUNT_1_BIT,
                              .tiling = VK_IMAGE_TILING_OPTIMAL,
                              .usage = usage};
    VkImage image;
    CHECK(vkCreateImage(device, &info, NULL, &image));
    VkMemoryRequirements requirements;
    vkGetImageMemoryRequirements(device, image, &requirements);
    *memory = allocate(requirements, 0);
    CHECK(vkBindImageMemory(device, image, *memory, 0));
    return image;
}

static VkImageView make_view(VkImage image, VkFormat format)
{
    VkImageViewCreateInfo info = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                  .image = image,
                                  .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                  .format = format,
                                  .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    VkImageView view;
    CHECK(vkCreateImageView(device, &info, NULL, &view));
    return view;
}

static void barrier(VkImage image, VkImageLayout before, VkImageLayout after)
{
    VkImageMemoryBarrier barrier = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = before == VK_IMAGE_LAYOUT_UNDEFINED ? 0 : VK_ACCESS_MEMORY_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
        .oldLayout = before,
        .newLayout = after,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = image,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1, &barrier);
}

static VkShaderModule module(const char *source, shaderc_shader_kind kind)
{
    shaderc_compile_options_t options = shaderc_compile_options_initialize();
    shaderc_compile_options_set_target_env(options, shaderc_target_env_vulkan,
                                           shaderc_env_version_vulkan_1_1);
    shaderc_compilation_result_t result = shaderc_compile_into_spv(
        compiler, source, strlen(source), kind, "gpu-probe", "main", options);
    if (shaderc_result_get_compilation_status(result) != shaderc_compilation_status_success)
        fprintf(stderr, "%s\n", shaderc_result_get_error_message(result));
    assert(shaderc_result_get_compilation_status(result) == shaderc_compilation_status_success);
    VkShaderModuleCreateInfo info = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                                     .codeSize = shaderc_result_get_length(result),
                                     .pCode = (const uint32_t *)shaderc_result_get_bytes(result)};
    VkShaderModule output;
    CHECK(vkCreateShaderModule(device, &info, NULL, &output));
    shaderc_result_release(result);
    shaderc_compile_options_release(options);
    return output;
}

static uint32_t float_bits(float value)
{
    uint32_t result;
    memcpy(&result, &value, 4);
    return result;
}

static void instruction(uint64_t *binary, size_t *words, uint64_t word)
{
    if (*words % 4 == 0)
        ++*words;
    binary[(*words)++] = word;
}

static ShaderInfo *gather_shader(uint64_t gather, uint32_t b, uint32_t b1)
{
    uint64_t binary[32] = {0};
    uint32_t outputs = 15;
    memcpy((char *)binary + 0x78, &outputs, 4);
    size_t words = 16;
    unsigned registers[] = {4, 5, 8, 9};
    uint32_t values[] = {float_bits(0.375f), float_bits(0.375f), b, b1};
    for (unsigned i = 0; i < 4; ++i)
        instruction(binary, &words,
                    UINT64_C(0x0100000000070000) | registers[i] | (uint64_t)values[i] << 20);
    instruction(binary, &words, gather);
    instruction(binary, &words, UINT64_C(0xe30000000007000f));
    ShaderKey key = {.glsl = 1, .rt_kind = {2}};
    ShaderInfo *shader =
        maxwell_translate((const uint8_t *)binary, words * 8, STAGE_FRAGMENT, &key);
    if (!shader->msl)
        fprintf(stderr, "%s\n", shader->error);
    assert(shader->msl && !shader->uses_tint);
    return shader;
}

int main(void)
{
    VkInstance instance;
    VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                             .apiVersion = VK_API_VERSION_1_1};
    VkInstanceCreateInfo instance_info = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                                          .pApplicationInfo = &app};
    if (vkCreateInstance(&instance_info, NULL, &instance) != VK_SUCCESS)
        return 77;
    uint32_t count = 1;
    VkResult enumerate = vkEnumeratePhysicalDevices(instance, &count, &physical);
    if ((enumerate != VK_SUCCESS && enumerate != VK_INCOMPLETE) || !count) {
        vkDestroyInstance(instance, NULL);
        return 77;
    }
    VkPhysicalDeviceProperties properties;
    vkGetPhysicalDeviceProperties(physical, &properties);
    printf("GPU texture probe: %s\n", properties.deviceName);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, NULL);
    VkQueueFamilyProperties *families = calloc(count, sizeof *families);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, families);
    uint32_t family = 0;
    while (family < count && !(families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT))
        ++family;
    free(families);
    assert(family < count);
    float priority = 1;
    VkDeviceQueueCreateInfo queue_info = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
                                          .queueFamilyIndex = family,
                                          .queueCount = 1,
                                          .pQueuePriorities = &priority};
    VkDeviceCreateInfo device_info = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
                                      .queueCreateInfoCount = 1,
                                      .pQueueCreateInfos = &queue_info};
    CHECK(vkCreateDevice(physical, &device_info, NULL, &device));
    VkQueue queue;
    vkGetDeviceQueue(device, family, 0, &queue);
    VkCommandPoolCreateInfo pool_info = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                         .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
                                         .queueFamilyIndex = family};
    VkCommandPool pool;
    CHECK(vkCreateCommandPool(device, &pool_info, NULL, &pool));
    VkCommandBufferAllocateInfo command_info = {.sType =
                                                    VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                                .commandPool = pool,
                                                .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
                                                .commandBufferCount = 1};
    CHECK(vkAllocateCommandBuffers(device, &command_info, &command));
    VkBufferCreateInfo buffer_info = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                                      .size = 512,
                                      .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT
                                               | VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    VkBuffer buffer;
    CHECK(vkCreateBuffer(device, &buffer_info, NULL, &buffer));
    VkMemoryRequirements requirements;
    vkGetBufferMemoryRequirements(device, buffer, &requirements);
    VkDeviceMemory buffer_memory = allocate(
        requirements, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    CHECK(vkBindBufferMemory(device, buffer, buffer_memory, 0));
    float *mapped;
    CHECK(vkMapMemory(device, buffer_memory, 0, VK_WHOLE_SIZE, 0, (void **)&mapped));
    for (unsigned i = 0; i < 64; ++i)
        mapped[i] = (float)i;
    VkDeviceMemory input_memory, output_memory;
    VkImage input =
        make_image(VK_FORMAT_R32G32B32A32_SFLOAT, 4,
                   VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, &input_memory);
    VkImage output = make_image(
        VK_FORMAT_R32G32B32A32_UINT, 1,
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, &output_memory);
    VkImageView input_view = make_view(input, VK_FORMAT_R32G32B32A32_SFLOAT);
    VkImageView output_view = make_view(output, VK_FORMAT_R32G32B32A32_UINT);
    VkSamplerCreateInfo sampler_info = {.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
                                        .magFilter = VK_FILTER_NEAREST,
                                        .minFilter = VK_FILTER_NEAREST,
                                        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                                        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                                        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
    VkSampler sampler;
    CHECK(vkCreateSampler(device, &sampler_info, NULL, &sampler));
    VkDescriptorSetLayoutBinding binding = {.binding = 32,
                                            .descriptorType =
                                                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                            .descriptorCount = 1,
                                            .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT};
    VkDescriptorSetLayoutCreateInfo set_info = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    VkDescriptorSetLayout layouts[2];
    CHECK(vkCreateDescriptorSetLayout(device, &set_info, NULL, &layouts[0]));
    set_info.bindingCount = 1;
    set_info.pBindings = &binding;
    CHECK(vkCreateDescriptorSetLayout(device, &set_info, NULL, &layouts[1]));
    VkDescriptorPoolSize pool_size = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
    VkDescriptorPoolCreateInfo descriptor_info = {.sType =
                                                      VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                                  .maxSets = 1,
                                                  .poolSizeCount = 1,
                                                  .pPoolSizes = &pool_size};
    VkDescriptorPool descriptor_pool;
    CHECK(vkCreateDescriptorPool(device, &descriptor_info, NULL, &descriptor_pool));
    VkDescriptorSetAllocateInfo set_allocate = {.sType =
                                                    VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                                .descriptorPool = descriptor_pool,
                                                .descriptorSetCount = 1,
                                                .pSetLayouts = &layouts[1]};
    VkDescriptorSet set;
    CHECK(vkAllocateDescriptorSets(device, &set_allocate, &set));
    VkDescriptorImageInfo image_info = {sampler, input_view,
                                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet write = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                                  .dstSet = set,
                                  .dstBinding = 32,
                                  .descriptorCount = 1,
                                  .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                  .pImageInfo = &image_info};
    vkUpdateDescriptorSets(device, 1, &write, 0, NULL);
    VkPipelineLayoutCreateInfo layout_info = {.sType =
                                                  VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                              .setLayoutCount = 2,
                                              .pSetLayouts = layouts};
    VkPipelineLayout layout;
    CHECK(vkCreatePipelineLayout(device, &layout_info, NULL, &layout));
    VkAttachmentDescription attachment = {.format = VK_FORMAT_R32G32B32A32_UINT,
                                          .samples = VK_SAMPLE_COUNT_1_BIT,
                                          .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                          .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
                                          .initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                          .finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference reference = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass = {.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
                                    .colorAttachmentCount = 1,
                                    .pColorAttachments = &reference};
    VkRenderPassCreateInfo render_info = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
                                          .attachmentCount = 1,
                                          .pAttachments = &attachment,
                                          .subpassCount = 1,
                                          .pSubpasses = &subpass};
    VkRenderPass render_pass;
    CHECK(vkCreateRenderPass(device, &render_info, NULL, &render_pass));
    VkFramebufferCreateInfo framebuffer_info = {.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                                                .renderPass = render_pass,
                                                .attachmentCount = 1,
                                                .pAttachments = &output_view,
                                                .width = 1,
                                                .height = 1,
                                                .layers = 1};
    VkFramebuffer framebuffer;
    CHECK(vkCreateFramebuffer(device, &framebuffer_info, NULL, &framebuffer));
    compiler = shaderc_compiler_initialize();
    VkShaderModule vertex = module(
        "#version 450\nvoid main(){const vec2 p[3]=vec2[3](vec2(-1,-1),vec2(3,-1),vec2(-1,3));gl_Position=vec4(p[gl_VertexIndex],0,1);}",
        shaderc_vertex_shader);
    VkPipelineVertexInputStateCreateInfo vertex_input = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo assembly = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    VkViewport viewport = {0, 0, 1, 1, 0, 1};
    VkRect2D scissor = {{0, 0}, {1, 1}};
    VkPipelineViewportStateCreateInfo viewport_info = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1,
        .pViewports = &viewport,
        .scissorCount = 1,
        .pScissors = &scissor};
    VkPipelineRasterizationStateCreateInfo raster = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL,
        .lineWidth = 1};
    VkPipelineMultisampleStateCreateInfo samples = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
    VkPipelineColorBlendAttachmentState blend_attachment = {.colorWriteMask = 15};
    VkPipelineColorBlendStateCreateInfo blend = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount = 1,
        .pAttachments = &blend_attachment};

    // clang-format off
    const uint64_t gathers[] = {UINT64_C(0xdf00008020870400), UINT64_C(0xc8380087a0870400),
        UINT64_C(0xdf08008020870400), UINT64_C(0xc8b80087a0870400)};
    const uint32_t offsets[] = {0, 0, 0x013f, 0x0001003f};
    const unsigned pixels[][4] = {{9, 10, 6, 5}, {9, 10, 6, 5}, {12, 13, 9, 8}, {4, 6, 1, 9}};
    // clang-format on
    for (unsigned test = 0; test < 4; ++test) {
        bool split = test == 0 || test == 2;
        for (unsigned component = 0; component < 4; ++component) {
            ShaderInfo *shader = gather_shader(
                gathers[test] | (uint64_t)component << (split ? 52 : 56),
                test < 2 ? float_bits(0.375f) : offsets[test], test == 3 ? 0x01003f00 : 0);
            VkShaderModule fragment = module(shader->msl, shaderc_fragment_shader);
            maxwell_free(shader);
            VkPipelineShaderStageCreateInfo stages[] = {
                {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                 .stage = VK_SHADER_STAGE_VERTEX_BIT,
                 .module = vertex,
                 .pName = "main"},
                {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                 .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
                 .module = fragment,
                 .pName = "main"}};
            VkGraphicsPipelineCreateInfo pipeline_info = {
                .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
                .stageCount = 2,
                .pStages = stages,
                .pVertexInputState = &vertex_input,
                .pInputAssemblyState = &assembly,
                .pViewportState = &viewport_info,
                .pRasterizationState = &raster,
                .pMultisampleState = &samples,
                .pColorBlendState = &blend,
                .layout = layout,
                .renderPass = render_pass};
            VkPipeline pipeline;
            CHECK(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pipeline_info, NULL,
                                            &pipeline));
            CHECK(vkResetCommandBuffer(command, 0));
            VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            CHECK(vkBeginCommandBuffer(command, &begin));
            bool first = !test && !component;
            if (first) {
                barrier(input, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
                VkBufferImageCopy upload = {
                    .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                    .imageExtent = {4, 4, 1}};
                vkCmdCopyBufferToImage(command, buffer, input, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                       1, &upload);
                barrier(input, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            }
            barrier(output,
                    first ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            VkRenderPassBeginInfo pass = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
                                          .renderPass = render_pass,
                                          .framebuffer = framebuffer,
                                          .renderArea = scissor};
            vkCmdBeginRenderPass(command, &pass, VK_SUBPASS_CONTENTS_INLINE);
            vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
            vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 1, 1, &set, 0,
                                    NULL);
            vkCmdDraw(command, 3, 1, 0, 0);
            vkCmdEndRenderPass(command);
            barrier(output, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            VkBufferImageCopy readback = {.bufferOffset = 256,
                                          .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                                          .imageExtent = {1, 1, 1}};
            vkCmdCopyImageToBuffer(command, output, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1,
                                   &readback);
            VkMemoryBarrier host = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                                    .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                                    .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
            vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, NULL, 0, NULL);
            CHECK(vkEndCommandBuffer(command));
            VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                                   .commandBufferCount = 1,
                                   .pCommandBuffers = &command};
            CHECK(vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
            CHECK(vkQueueWaitIdle(queue));
            for (unsigned i = 0; i < 4; ++i) {
                float wanted = (float)(pixels[test][i] * 4 + component);
                if (mapped[64 + i] != wanted) {
                    fprintf(stderr, "case %u component %u lane %u: expected %g, got %g\n", test,
                            component, i, wanted, mapped[64 + i]);
                    return 1;
                }
            }
            vkDestroyPipeline(device, pipeline, NULL);
            vkDestroyShaderModule(device, fragment, NULL);
        }
    }
    puts("GPU readback verified gather order, all components and signed offsets");
    shaderc_compiler_release(compiler);
    vkDestroyShaderModule(device, vertex, NULL);
    vkDestroyFramebuffer(device, framebuffer, NULL);
    vkDestroyRenderPass(device, render_pass, NULL);
    vkDestroyPipelineLayout(device, layout, NULL);
    vkDestroyDescriptorPool(device, descriptor_pool, NULL);
    for (unsigned i = 0; i < 2; ++i)
        vkDestroyDescriptorSetLayout(device, layouts[i], NULL);
    vkDestroySampler(device, sampler, NULL);
    vkDestroyImageView(device, output_view, NULL);
    vkDestroyImageView(device, input_view, NULL);
    vkDestroyImage(device, output, NULL);
    vkDestroyImage(device, input, NULL);
    vkFreeMemory(device, output_memory, NULL);
    vkFreeMemory(device, input_memory, NULL);
    vkUnmapMemory(device, buffer_memory);
    vkDestroyBuffer(device, buffer, NULL);
    vkFreeMemory(device, buffer_memory, NULL);
    vkDestroyCommandPool(device, pool, NULL);
    vkDestroyDevice(device, NULL);
    vkDestroyInstance(instance, NULL);
    return 0;
}
