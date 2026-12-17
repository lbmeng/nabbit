#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>
#include <shaderc/shaderc.h>

#include "nvn/maxwell/shader.h"
#include "nvn/vulkan/builtin.h"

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

static VkImage make_image_type(VkFormat format, uint32_t size, VkImageUsageFlags usage,
                               VkSampleCountFlagBits samples, VkImageType type,
                               VkDeviceMemory *memory)
{
    VkImageCreateInfo info = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                              .imageType = type,
                              .format = format,
                              .extent = {size, type == VK_IMAGE_TYPE_1D ? 1 : size, 1},
                              .mipLevels = 1,
                              .arrayLayers = 1,
                              .samples = samples,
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

static VkImage make_image(VkFormat format, uint32_t size, VkImageUsageFlags usage,
                          VkSampleCountFlagBits samples, VkDeviceMemory *memory)
{
    return make_image_type(format, size, usage, samples, VK_IMAGE_TYPE_2D, memory);
}

static VkImageView make_view_type(VkImage image, VkFormat format, VkImageViewType type)
{
    VkImageViewCreateInfo info = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                  .image = image,
                                  .viewType = type,
                                  .format = format,
                                  .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    VkImageView view;
    CHECK(vkCreateImageView(device, &info, NULL, &view));
    return view;
}

static VkImageView make_view(VkImage image, VkFormat format)
{
    return make_view_type(image, format, VK_IMAGE_VIEW_TYPE_2D);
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

static ShaderInfo *texture_shader(uint64_t operation, uint32_t coordinate, uint32_t b, uint32_t b1)
{
    uint64_t binary[32] = {0};
    uint32_t outputs = 15;
    memcpy((char *)binary + 0x78, &outputs, 4);
    size_t words = 16;
    unsigned registers[] = {4, 5, 8, 9};
    uint32_t values[] = {coordinate, coordinate, b, b1};
    for (unsigned i = 0; i < 4; ++i)
        instruction(binary, &words,
                    UINT64_C(0x0100000000070000) | registers[i] | (uint64_t)values[i] << 20);
    instruction(binary, &words, operation);
    instruction(binary, &words, UINT64_C(0xe30000000007000f));
    ShaderKey key = {.glsl = 1, .rt_kind = {2}};
    ShaderInfo *shader =
        maxwell_translate((const uint8_t *)binary, words * 8, STAGE_FRAGMENT, &key);
    if (!shader->msl)
        fprintf(stderr, "%s\n", shader->error);
    assert(shader->msl && !shader->uses_tint);
    return shader;
}

static VkPipeline draw(VkRenderPass pass, VkFramebuffer framebuffer, VkPipelineLayout layout,
                       VkShaderModule vertex, VkShaderModule fragment, VkDescriptorSet set,
                       uint32_t size, VkSampleCountFlagBits sample_count, uint32_t set_index)
{
    VkPipelineShaderStageCreateInfo stages[] = {
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
         .stage = VK_SHADER_STAGE_VERTEX_BIT,
         .module = vertex,
         .pName = "main"},
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
         .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
         .module = fragment,
         .pName = "main"}};
    VkPipelineVertexInputStateCreateInfo vertex_input = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo assembly = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    VkViewport viewport = {0, 0, (float)size, (float)size, 0, 1};
    VkRect2D scissor = {{0, 0}, {size, size}};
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
        .rasterizationSamples = sample_count,
        .sampleShadingEnable = sample_count > 1,
        .minSampleShading = 1};
    VkPipelineColorBlendAttachmentState blend_attachment = {.colorWriteMask = 15};
    VkPipelineColorBlendStateCreateInfo blend = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount = 1,
        .pAttachments = &blend_attachment};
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
        .renderPass = pass};
    VkPipeline pipeline;
    CHECK(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pipeline_info, NULL, &pipeline));
    VkRenderPassBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
                                   .renderPass = pass,
                                   .framebuffer = framebuffer,
                                   .renderArea = scissor};
    vkCmdBeginRenderPass(command, &begin, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    if (set)
        vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, set_index, 1,
                                &set, 0, NULL);
    vkCmdDraw(command, 3, 1, 0, 0);
    vkCmdEndRenderPass(command);
    return pipeline;
}

static void start_commands(void)
{
    CHECK(vkResetCommandBuffer(command, 0));
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    CHECK(vkBeginCommandBuffer(command, &begin));
}

static void submit_commands(VkQueue queue)
{
    CHECK(vkEndCommandBuffer(command));
    VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                           .commandBufferCount = 1,
                           .pCommandBuffers = &command};
    CHECK(vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
    CHECK(vkQueueWaitIdle(queue));
}

static void readback(VkImage output, VkBuffer buffer)
{
    barrier(output, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy copy = {.bufferOffset = 256,
                              .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                              .imageExtent = {1, 1, 1}};
    vkCmdCopyImageToBuffer(command, output, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &copy);
    VkMemoryBarrier host = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                            .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1,
                         &host, 0, NULL, 0, NULL);
}

static void fxaa_probe(VkQueue queue, VkBuffer buffer, float *mapped)
{
    const VkFormat format = VK_FORMAT_R32G32B32A32_SFLOAT;
    VkDeviceMemory input_memory, output_memory;
    VkImage input =
        make_image(format, 4, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                   VK_SAMPLE_COUNT_1_BIT, &input_memory);
    VkImage output =
        make_image(format, 4, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                   VK_SAMPLE_COUNT_1_BIT, &output_memory);
    VkImageView views[] = {make_view(input, format), make_view(output, format)};
    VkSamplerCreateInfo sampler_info = {.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
                                        .magFilter = VK_FILTER_LINEAR,
                                        .minFilter = VK_FILTER_LINEAR,
                                        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                                        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
    VkSampler sampler;
    CHECK(vkCreateSampler(device, &sampler_info, NULL, &sampler));
    VkDescriptorSetLayoutBinding binding = {.binding = 0,
                                            .descriptorType =
                                                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                            .descriptorCount = 1,
                                            .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT};
    VkDescriptorSetLayoutCreateInfo set_info = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 1,
        .pBindings = &binding};
    VkDescriptorSetLayout set_layout;
    CHECK(vkCreateDescriptorSetLayout(device, &set_info, NULL, &set_layout));
    VkPipelineLayoutCreateInfo layout_info = {.sType =
                                                  VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                              .setLayoutCount = 1,
                                              .pSetLayouts = &set_layout};
    VkPipelineLayout layout;
    CHECK(vkCreatePipelineLayout(device, &layout_info, NULL, &layout));
    VkDescriptorPoolSize pool_size = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
    VkDescriptorPoolCreateInfo pool_info = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                            .maxSets = 1,
                                            .poolSizeCount = 1,
                                            .pPoolSizes = &pool_size};
    VkDescriptorPool pool;
    CHECK(vkCreateDescriptorPool(device, &pool_info, NULL, &pool));
    VkDescriptorSetAllocateInfo allocation = {.sType =
                                                  VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                              .descriptorPool = pool,
                                              .descriptorSetCount = 1,
                                              .pSetLayouts = &set_layout};
    VkDescriptorSet set;
    CHECK(vkAllocateDescriptorSets(device, &allocation, &set));
    VkDescriptorImageInfo image_info = {sampler, views[0],
                                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet write = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                                  .dstSet = set,
                                  .descriptorCount = 1,
                                  .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                  .pImageInfo = &image_info};
    vkUpdateDescriptorSets(device, 1, &write, 0, NULL);
    VkAttachmentDescription attachment = {.format = format,
                                          .samples = VK_SAMPLE_COUNT_1_BIT,
                                          .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                          .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
                                          .initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                          .finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference reference = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass = {.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
                                    .colorAttachmentCount = 1,
                                    .pColorAttachments = &reference};
    VkRenderPassCreateInfo pass_info = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
                                        .attachmentCount = 1,
                                        .pAttachments = &attachment,
                                        .subpassCount = 1,
                                        .pSubpasses = &subpass};
    VkRenderPass pass;
    CHECK(vkCreateRenderPass(device, &pass_info, NULL, &pass));
    VkFramebufferCreateInfo frame_info = {.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                                          .renderPass = pass,
                                          .attachmentCount = 1,
                                          .pAttachments = &views[1],
                                          .width = 4,
                                          .height = 4,
                                          .layers = 1};
    VkFramebuffer framebuffer;
    CHECK(vkCreateFramebuffer(device, &frame_info, NULL, &framebuffer));
    VkShaderModule vertex = module(
        "#version 450\nlayout(location=0)out vec2 uv;void main(){"
        "vec2 p=vec2((gl_VertexIndex<<1)&2,gl_VertexIndex&2);uv=p;gl_Position=vec4(p*2-1,0,1);}",
        shaderc_vertex_shader);
    VkShaderModule fragment =
        module(vk_builtin_source("present.frag.fxaa"), shaderc_fragment_shader);
    const char *legacy[] = {"fxaa.frag", "fxaa.frag.models"};
    for (unsigned i = 0; i < 2; ++i) {
        VkShaderModule original = module(vk_builtin_source(legacy[i]), shaderc_fragment_shader);
        vkDestroyShaderModule(device, original, NULL);
    }
    for (unsigned test = 0; test < 2; ++test) {
        for (unsigned pixel = 0; pixel < 16; ++pixel) {
            const float flat[] = {0.125f, 0.5f, 0.75f};
            for (unsigned channel = 0; channel < 3; ++channel)
                mapped[4 * pixel + channel] =
                    test ? (pixel % 4 > pixel / 4 ? 1.0f : 0.0f) : flat[channel];
            mapped[4 * pixel + 3] = test ? 0.4f : 0.2f + pixel * 0.03f;
        }
        start_commands();
        barrier(input, test ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy copy = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                                  .imageExtent = {4, 4, 1}};
        vkCmdCopyBufferToImage(command, buffer, input, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                               &copy);
        barrier(input, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        barrier(output, test ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        VkPipeline pipeline =
            draw(pass, framebuffer, layout, vertex, fragment, set, 4, VK_SAMPLE_COUNT_1_BIT, 0);
        barrier(output, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        copy.bufferOffset = 256;
        vkCmdCopyImageToBuffer(command, output, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1,
                               &copy);
        VkMemoryBarrier host = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                                .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                                .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0,
                             1, &host, 0, NULL, 0, NULL);
        submit_commands(queue);
        unsigned blended = 0;
        for (unsigned pixel = 0; pixel < 16; ++pixel) {
            for (unsigned channel = 0; channel < 3; ++channel) {
                float value = mapped[64 + pixel * 4 + channel];
                assert(isfinite(value) && value >= 0 && value <= 1);
                if (!test)
                    assert(fabsf(value - mapped[pixel * 4 + channel]) < 0.00001f);
                else if (value > 0.001f && value < 0.999f)
                    ++blended;
            }
            assert(mapped[64 + pixel * 4 + 3] == 1.0f);
        }
        if (test)
            assert(blended > 0);
        vkDestroyPipeline(device, pipeline, NULL);
    }
    puts(
        "GPU readback verified presentation FXAA preserves flat RGB, smooths edges and writes opaque alpha");
    vkDestroyShaderModule(device, vertex, NULL);
    vkDestroyShaderModule(device, fragment, NULL);
    vkDestroyFramebuffer(device, framebuffer, NULL);
    vkDestroyRenderPass(device, pass, NULL);
    vkDestroyDescriptorPool(device, pool, NULL);
    vkDestroyPipelineLayout(device, layout, NULL);
    vkDestroyDescriptorSetLayout(device, set_layout, NULL);
    vkDestroySampler(device, sampler, NULL);
    for (unsigned i = 0; i < 2; ++i)
        vkDestroyImageView(device, views[i], NULL);
    vkDestroyImage(device, input, NULL);
    vkDestroyImage(device, output, NULL);
    vkFreeMemory(device, input_memory, NULL);
    vkFreeMemory(device, output_memory, NULL);
}

static void shared_probe(VkQueue queue, VkBuffer buffer, const uint32_t *mapped)
{
    VkDescriptorSetLayoutBinding binding = {.binding = 0,
                                            .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                                            .descriptorCount = 1,
                                            .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT};
    VkDescriptorSetLayoutCreateInfo set_info = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 1,
        .pBindings = &binding};
    VkDescriptorSetLayout set_layout;
    CHECK(vkCreateDescriptorSetLayout(device, &set_info, NULL, &set_layout));
    VkPipelineLayoutCreateInfo layout_info = {.sType =
                                                  VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                              .setLayoutCount = 1,
                                              .pSetLayouts = &set_layout};
    VkPipelineLayout layout;
    CHECK(vkCreatePipelineLayout(device, &layout_info, NULL, &layout));
    VkDescriptorPoolSize pool_size = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1};
    VkDescriptorPoolCreateInfo pool_info = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                            .maxSets = 1,
                                            .poolSizeCount = 1,
                                            .pPoolSizes = &pool_size};
    VkDescriptorPool pool;
    CHECK(vkCreateDescriptorPool(device, &pool_info, NULL, &pool));
    VkDescriptorSetAllocateInfo allocate_info = {.sType =
                                                     VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                                 .descriptorPool = pool,
                                                 .descriptorSetCount = 1,
                                                 .pSetLayouts = &set_layout};
    VkDescriptorSet set;
    CHECK(vkAllocateDescriptorSets(device, &allocate_info, &set));
    VkDescriptorBufferInfo buffer_info = {buffer, 256, 256};
    VkWriteDescriptorSet write = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                                  .dstSet = set,
                                  .dstBinding = 0,
                                  .descriptorCount = 1,
                                  .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                                  .pBufferInfo = &buffer_info};
    vkUpdateDescriptorSets(device, 1, &write, 0, NULL);
    for (unsigned size = 0; size <= 6; ++size) {
        unsigned width = size < 2 ? 1 : size < 4 ? 2 : 4u << (size - 4);
        unsigned lanes = width >= 4 ? width / 4 : 1;
        uint64_t binary[40] = {0};
        size_t words = 0;
        instruction(binary, &words, UINT64_C(0xf0c8000002170000));
        instruction(binary, &words, UINT64_C(0x1f00000000070004) | (uint64_t)width << 20);
        for (unsigned i = 0; i < lanes; ++i)
            instruction(binary, &words,
                        UINT64_C(0x0420000000070000) | (8 + i)
                            | (uint64_t)(0x80808080u + i * 0x10000) << 20);
        instruction(binary, &words, UINT64_C(0xef58000000070408) | (uint64_t)size << 48);
        instruction(binary, &words, UINT64_C(0xf0a8000000070000));
        instruction(binary, &words, UINT64_C(0x0440000000070404) | (uint64_t)width << 20);
        instruction(binary, &words, UINT64_C(0xef48000000070400) | (uint64_t)size << 48);
        instruction(binary, &words, UINT64_C(0xe30000000007000f));
        ShaderKey key = {.glsl = 1, .shared_memory = 16 * width};
        ShaderInfo *shader =
            maxwell_translate((const uint8_t *)binary, words * 8, STAGE_COMPUTE, &key);
        assert(shader->msl);
        // Observe registers after translated execution without adding guest memory dependencies
        const char *main_start = strstr(shader->msl, "void main()"),
                   *main_end = strrchr(shader->msl, '}');
        assert(main_start && main_end);
        char *source = malloc(strlen(shader->msl) + 256);
        assert(source);
        snprintf(source, strlen(shader->msl) + 256,
                 "%.*slayout(set=0,binding=0,std430) buffer Probe { uvec4 result[]; } probe;\n"
                 "%.*sprobe.result[gl_LocalInvocationID.x] = uvec4(r0,%s,%s,%s);\n}\n",
                 (int)(main_start - shader->msl), shader->msl, (int)(main_end - main_start),
                 main_start, lanes > 1 ? "r1" : "0u", lanes > 2 ? "r2" : "0u",
                 lanes > 3 ? "r3" : "0u");
        VkShaderModule compute = module(source, shaderc_compute_shader);
        free(source);
        maxwell_free(shader);
        uint32_t local[] = {16, 1, 1};
        VkSpecializationMapEntry entries[] = {{0, 0, 4}, {1, 4, 4}, {2, 8, 4}};
        VkSpecializationInfo specialization = {3, entries, sizeof local, local};
        VkComputePipelineCreateInfo pipeline_info = {
            .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
            .stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                      .stage = VK_SHADER_STAGE_COMPUTE_BIT,
                      .module = compute,
                      .pName = "main",
                      .pSpecializationInfo = &specialization},
            .layout = layout};
        VkPipeline pipeline;
        CHECK(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &pipeline_info, NULL, &pipeline));
        start_commands();
        vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
        vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0,
                                NULL);
        vkCmdDispatch(command, 1, 1, 1);
        VkMemoryBarrier host = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                                .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
                                .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, NULL, 0, NULL);
        submit_commands(queue);
        for (unsigned invocation = 0; invocation < 16; ++invocation)
            for (unsigned lane = 0; lane < 4; ++lane) {
                uint32_t expected =
                    lane < lanes ? ((0x80808080u + lane * 0x10000) | (invocation ^ 1)) : 0;
                if (size == 0)
                    expected &= 255;
                if (size == 1 && lane < lanes)
                    expected = (uint32_t)(int32_t)(int8_t)expected;
                if (size == 2)
                    expected &= 65535;
                if (size == 3 && lane < lanes)
                    expected = (uint32_t)(int32_t)(int16_t)expected;
                uint32_t actual = mapped[64 + invocation * 4 + lane];
                if (actual != expected) {
                    fprintf(stderr, "shared size %u thread %u lane %u: expected %08x, got %08x\n",
                            size, invocation, lane, expected, actual);
                    exit(1);
                }
            }
        vkDestroyPipeline(device, pipeline, NULL);
        vkDestroyShaderModule(device, compute, NULL);
    }
    puts("GPU readback verified shared byte/half/word/vector exchange between 16 invocations");
    vkDestroyDescriptorPool(device, pool, NULL);
    vkDestroyPipelineLayout(device, layout, NULL);
    vkDestroyDescriptorSetLayout(device, set_layout, NULL);
}

static void surface_probe(VkQueue queue, VkBuffer buffer, uint32_t *mapped)
{
    VkDescriptorSetLayoutBinding bindings[] = {{.binding = 32,
                                                .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                                                .descriptorCount = 1,
                                                .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT},
                                               {.binding = 33,
                                                .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                                                .descriptorCount = 1,
                                                .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT}};
    VkDescriptorSetLayoutCreateInfo set_info = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 2,
        .pBindings = bindings};
    VkDescriptorSetLayout set_layout;
    CHECK(vkCreateDescriptorSetLayout(device, &set_info, NULL, &set_layout));
    VkPipelineLayoutCreateInfo layout_info = {.sType =
                                                  VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                              .setLayoutCount = 1,
                                              .pSetLayouts = &set_layout};
    VkPipelineLayout layout;
    CHECK(vkCreatePipelineLayout(device, &layout_info, NULL, &layout));
    VkDescriptorPoolSize pool_size = {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 2};
    VkDescriptorPoolCreateInfo pool_info = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                            .maxSets = 1,
                                            .poolSizeCount = 1,
                                            .pPoolSizes = &pool_size};
    VkDescriptorPool pool;
    CHECK(vkCreateDescriptorPool(device, &pool_info, NULL, &pool));
    VkDescriptorSetAllocateInfo allocate_info = {.sType =
                                                     VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                                 .descriptorPool = pool,
                                                 .descriptorSetCount = 1,
                                                 .pSetLayouts = &set_layout};
    VkDescriptorSet set;
    CHECK(vkAllocateDescriptorSets(device, &allocate_info, &set));
    for (unsigned test = 0; test < 6; ++test) {
        bool atomic = test >= 4, negative = test == 5;
        bool one = test < 2, bytes = !atomic && (test & 1);
        VkFormat output_format = bytes ? VK_FORMAT_R8G8B8A8_UNORM : VK_FORMAT_R32G32B32A32_SFLOAT;
        VkDeviceMemory input_memory, output_memory;
        VkImage input = make_image_type(VK_FORMAT_R32_UINT, 4,
                                        VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT
                                            | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                                        VK_SAMPLE_COUNT_1_BIT,
                                        one ? VK_IMAGE_TYPE_1D : VK_IMAGE_TYPE_2D, &input_memory);
        VkImage output = make_image(output_format, 4,
                                    VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                                    VK_SAMPLE_COUNT_1_BIT, &output_memory);
        VkImageView views[] = {make_view_type(input, VK_FORMAT_R32_UINT,
                                              one ? VK_IMAGE_VIEW_TYPE_1D : VK_IMAGE_VIEW_TYPE_2D),
                               make_view(output, output_format)};
        VkDescriptorImageInfo images[] = {{VK_NULL_HANDLE, views[0], VK_IMAGE_LAYOUT_GENERAL},
                                          {VK_NULL_HANDLE, views[1], VK_IMAGE_LAYOUT_GENERAL}};
        VkWriteDescriptorSet writes[2];
        for (unsigned i = 0; i < 2; ++i)
            writes[i] = (VkWriteDescriptorSet){.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                                               .dstSet = set,
                                               .dstBinding = 32 + i,
                                               .descriptorCount = 1,
                                               .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                                               .pImageInfo = &images[i]};
        vkUpdateDescriptorSets(device, 2, writes, 0, NULL);
        uint64_t binary[32] = {0};
        size_t words = 0;
        instruction(binary, &words, UINT64_C(0xf0c8000002170006));
        instruction(binary, &words, UINT64_C(0xf0c8000002270007));
        if (atomic) {
            instruction(binary, &words, UINT64_C(0x0100000000070004));
            instruction(binary, &words, UINT64_C(0x0100000000070005));
            instruction(binary, &words,
                        UINT64_C(0x010000000007000d) | (uint64_t)(negative ? UINT32_MAX : 1) << 20);
            instruction(binary, &words,
                        UINT64_C(0xea00000000d70408) | UINT64_C(74) << 36 | UINT64_C(3) << 33
                            | (uint64_t)negative << 51);
        } else {
            instruction(binary, &words,
                        UINT64_C(0x1f00000000070604) | (uint64_t)(bytes ? 4 : 1) << 20);
            instruction(binary, &words, UINT64_C(0x1f00000000170705));
            instruction(binary, &words,
                        UINT64_C(0xeb18000000470408) | UINT64_C(74) << 36
                            | (uint64_t)(one ? 0 : 3) << 33 | (uint64_t)bytes << 23);
        }
        const float constants[] = {0.25f, 0.5f, 1.0f};
        for (unsigned i = 0; i < 3; ++i)
            instruction(binary, &words,
                        UINT64_C(0x0100000000070000) | (9 + i)
                            | (uint64_t)float_bits(constants[i]) << 20);
        instruction(binary, &words,
                    UINT64_C(0xeb28000000f70608) | UINT64_C(72) << 36 | UINT64_C(3) << 33);
        instruction(binary, &words, UINT64_C(0xe30000000007000f));
        ShaderKey key = {.glsl = 1};
        ShaderInfo *shader =
            maxwell_translate((const uint8_t *)binary, words * 8, STAGE_COMPUTE, &key);
        assert(shader->msl && shader->ntex == 2);
        VkShaderModule compute = module(shader->msl, shaderc_compute_shader);
        maxwell_free(shader);
        uint32_t local[] = {4, 4, 1};
        VkSpecializationMapEntry entries[] = {{0, 0, 4}, {1, 4, 4}, {2, 8, 4}};
        VkSpecializationInfo specialization = {3, entries, sizeof local, local};
        VkComputePipelineCreateInfo pipeline_info = {
            .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
            .stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                      .stage = VK_SHADER_STAGE_COMPUTE_BIT,
                      .module = compute,
                      .pName = "main",
                      .pSpecializationInfo = &specialization},
            .layout = layout};
        VkPipeline pipeline;
        CHECK(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &pipeline_info, NULL, &pipeline));
        for (unsigned i = 0; i < 16; ++i)
            mapped[i] = float_bits((float)i / 16);
        if (atomic)
            mapped[0] = float_bits(1.0f);
        start_commands();
        barrier(input, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
        VkBufferImageCopy copy = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                                  .imageExtent = {4, one ? 1 : 4, 1}};
        vkCmdCopyBufferToImage(command, buffer, input, VK_IMAGE_LAYOUT_GENERAL, 1, &copy);
        barrier(input, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
        barrier(output, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
        vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
        vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0,
                                NULL);
        vkCmdDispatch(command, 1, 1, 1);
        barrier(output, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        copy.bufferOffset = 256;
        copy.imageExtent.height = 4;
        vkCmdCopyImageToBuffer(command, output, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1,
                               &copy);
        if (atomic) {
            barrier(input, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            copy.bufferOffset = 0;
            vkCmdCopyImageToBuffer(command, input, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1,
                                   &copy);
        }
        VkMemoryBarrier host = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                                .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                                .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0,
                             1, &host, 0, NULL, 0, NULL);
        submit_commands(queue);
        uint32_t seen = 0;
        for (unsigned pixel = 0; pixel < 16; ++pixel)
            for (unsigned channel = 0; channel < 4; ++channel) {
                float wanted =
                    channel ? constants[channel - 1] : (float)(one ? pixel % 4 : pixel) / 16;
                uint32_t actual = bytes ? ((uint8_t *)(mapped + 64))[pixel * 4 + channel]
                                        : mapped[64 + pixel * 4 + channel];
                uint32_t expected = bytes ? (uint32_t)(wanted * 255 + 0.5f) : float_bits(wanted);
                if (atomic && !channel) {
                    uint32_t order =
                        negative ? float_bits(1.0f) - actual : actual - float_bits(1.0f);
                    assert(order < 16 && !(seen & (1u << order)));
                    seen |= 1u << order;
                    continue;
                }
                // UNORM conversion permits implementation-dependent rounding at half steps
                if (bytes ? abs((int)actual - (int)expected) > 1 : actual != expected) {
                    fprintf(stderr,
                            "surface case %u pixel %u channel %u: expected %08x, got %08x\n", test,
                            pixel, channel, expected, actual);
                    exit(1);
                }
            }
        if (atomic)
            assert(seen == 65535 && mapped[0] == float_bits(1.0f) + (negative ? -16u : 16u));
        vkDestroyPipeline(device, pipeline, NULL);
        vkDestroyShaderModule(device, compute, NULL);
        for (unsigned i = 0; i < 2; ++i)
            vkDestroyImageView(device, views[i], NULL);
        vkDestroyImage(device, input, NULL);
        vkDestroyImage(device, output, NULL);
        vkFreeMemory(device, input_memory, NULL);
        vkFreeMemory(device, output_memory, NULL);
    }
    puts("GPU readback verified 1D/2D raw loads, byte coordinates and float/UNORM image stores");
    puts(
        "GPU readback verified contended signed/unsigned image atomics and all returned old values");
    vkDestroyDescriptorPool(device, pool, NULL);
    vkDestroyPipelineLayout(device, layout, NULL);
    vkDestroyDescriptorSetLayout(device, set_layout, NULL);
}

#include "game_shader_storage_probe.h"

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
    VkPhysicalDeviceFeatures supported, enabled = {0};
    vkGetPhysicalDeviceFeatures(physical, &supported);
    enabled.sampleRateShading = supported.sampleRateShading;
    enabled.shaderStorageImageWriteWithoutFormat = supported.shaderStorageImageWriteWithoutFormat;
    enabled.shaderInt64 = supported.shaderInt64;
    enabled.fragmentStoresAndAtomics = supported.fragmentStoresAndAtomics;
    enabled.vertexPipelineStoresAndAtomics = supported.vertexPipelineStoresAndAtomics;
#ifdef NABBIT_REQUIRE_GPU_TESTS
    // Partial device support must not silently reduce CI coverage
    assert(properties.apiVersion >= VK_API_VERSION_1_1);
    assert(enabled.sampleRateShading);
    assert(enabled.shaderStorageImageWriteWithoutFormat);
    assert(enabled.shaderInt64);
    assert(enabled.fragmentStoresAndAtomics);
    assert(enabled.vertexPipelineStoresAndAtomics);
#endif
    device_info.pEnabledFeatures = &enabled;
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
                                               | VK_BUFFER_USAGE_TRANSFER_DST_BIT
                                               | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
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
    VkImage input = make_image(VK_FORMAT_R32G32B32A32_SFLOAT, 4,
                               VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                               VK_SAMPLE_COUNT_1_BIT, &input_memory);
    VkImage output =
        make_image(VK_FORMAT_R32G32B32A32_UINT, 1,
                   VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                   VK_SAMPLE_COUNT_1_BIT, &output_memory);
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
    if (enabled.shaderInt64)
        storage_probe(queue, enabled.fragmentStoresAndAtomics,
                      enabled.vertexPipelineStoresAndAtomics);
    VkShaderModule vertex = module(
        "#version 450\nvoid main(){const vec2 p[3]=vec2[3](vec2(-1,-1),vec2(3,-1),vec2(-1,3));gl_Position=vec4(p[gl_VertexIndex],0,1);}",
        shaderc_vertex_shader);
    // clang-format off
    const uint64_t gathers[] = {UINT64_C(0xdf00008020870400), UINT64_C(0xc8380087a0870400),
        UINT64_C(0xdf08008020870400), UINT64_C(0xc8b80087a0870400)};
    const uint32_t offsets[] = {0, 0, 0x013f, 0x0001003f};
    const unsigned pixels[][4] = {{9, 10, 6, 5}, {9, 10, 6, 5}, {12, 13, 9, 8}, {4, 6, 1, 9}};
    // clang-format on
    for (unsigned test = 0; test < 4; ++test) {
        bool split = test == 0 || test == 2;
        for (unsigned component = 0; component < 4; ++component) {
            ShaderInfo *shader = texture_shader(
                gathers[test] | (uint64_t)component << (split ? 52 : 56), float_bits(0.375f),
                test < 2 ? float_bits(0.375f) : offsets[test], test == 3 ? 0x01003f00 : 0);
            VkShaderModule fragment = module(shader->msl, shaderc_fragment_shader);
            maxwell_free(shader);
            start_commands();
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
            VkPipeline pipeline = draw(render_pass, framebuffer, layout, vertex, fragment, set, 1,
                                       VK_SAMPLE_COUNT_1_BIT, 1);
            readback(output, buffer);
            submit_commands(queue);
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
    if (enabled.sampleRateShading) {
        VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        VkImageFormatProperties image_properties;
        CHECK(vkGetPhysicalDeviceImageFormatProperties(physical, VK_FORMAT_R32G32B32A32_SFLOAT,
                                                       VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL,
                                                       usage, 0, &image_properties));
        VkSampleCountFlags counts = image_properties.sampleCounts & ~VK_SAMPLE_COUNT_1_BIT;
        assert(counts);
        VkSampleCountFlagBits samples = (VkSampleCountFlagBits)(counts & (0u - counts));
        VkDeviceMemory ms_memory;
        VkImage ms_image = make_image(VK_FORMAT_R32G32B32A32_SFLOAT, 4, usage, samples, &ms_memory);
        VkImageView ms_view = make_view(ms_image, VK_FORMAT_R32G32B32A32_SFLOAT);
        VkAttachmentDescription ms_attachment = attachment;
        ms_attachment.format = VK_FORMAT_R32G32B32A32_SFLOAT;
        ms_attachment.samples = samples;
        render_info.pAttachments = &ms_attachment;
        VkRenderPass ms_pass;
        CHECK(vkCreateRenderPass(device, &render_info, NULL, &ms_pass));
        framebuffer_info.renderPass = ms_pass;
        framebuffer_info.pAttachments = &ms_view;
        framebuffer_info.width = framebuffer_info.height = 4;
        VkFramebuffer ms_framebuffer;
        CHECK(vkCreateFramebuffer(device, &framebuffer_info, NULL, &ms_framebuffer));
        VkShaderModule fill = module(
            "#version 450\nlayout(location=0)out vec4 c;void main(){float v=16*float(gl_SampleID)+floor(gl_FragCoord.x)+4*floor(gl_FragCoord.y);c=vec4(v,v+1,v+2,v+3);}",
            shaderc_fragment_shader);
        start_commands();
        barrier(ms_image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        VkPipeline fill_pipeline =
            draw(ms_pass, ms_framebuffer, layout, vertex, fill, VK_NULL_HANDLE, 4, samples, 1);
        barrier(ms_image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        submit_commands(queue);
        image_info.imageView = ms_view;
        vkUpdateDescriptorSets(device, 1, &write, 0, NULL);
        for (unsigned sample = 0; sample < (unsigned)samples; ++sample) {
            ShaderInfo *shader = texture_shader(UINT64_C(0xdad0008020870400), 1, sample, 0);
            VkShaderModule fragment = module(shader->msl, shaderc_fragment_shader);
            maxwell_free(shader);
            start_commands();
            barrier(output, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            VkPipeline pipeline = draw(render_pass, framebuffer, layout, vertex, fragment, set, 1,
                                       VK_SAMPLE_COUNT_1_BIT, 1);
            readback(output, buffer);
            submit_commands(queue);
            for (unsigned i = 0; i < 4; ++i) {
                float wanted = (float)(5 + 16 * sample + i);
                if (mapped[64 + i] != wanted) {
                    fprintf(stderr, "multisample %u lane %u: expected %g, got %g\n", sample, i,
                            wanted, mapped[64 + i]);
                    return 1;
                }
            }
            vkDestroyPipeline(device, pipeline, NULL);
            vkDestroyShaderModule(device, fragment, NULL);
        }
        printf("GPU readback verified TLDS selection of %u distinct samples\n", (unsigned)samples);
        vkDestroyPipeline(device, fill_pipeline, NULL);
        vkDestroyShaderModule(device, fill, NULL);
        vkDestroyFramebuffer(device, ms_framebuffer, NULL);
        vkDestroyRenderPass(device, ms_pass, NULL);
        vkDestroyImageView(device, ms_view, NULL);
        vkDestroyImage(device, ms_image, NULL);
        vkFreeMemory(device, ms_memory, NULL);
    } else
        puts("Multisample numeric probe skipped: sample-rate shading unavailable");
    shared_probe(queue, buffer, (const uint32_t *)mapped);
    if (enabled.shaderStorageImageWriteWithoutFormat)
        surface_probe(queue, buffer, (uint32_t *)mapped);
    else
        puts("Storage-image write-without-format feature unavailable: surface probe skipped");
    fxaa_probe(queue, buffer, mapped);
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
