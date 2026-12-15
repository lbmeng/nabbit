#include "graphics/storage_buffer.h"

static ShaderInfo *storage_shader(int stage, unsigned size, uint32_t address)
{
    uint64_t binary[64] = {0};
    size_t words = stage == STAGE_COMPUTE ? 0 : 16;
    const uint32_t values[] = {0x876543f1, 0x1234abcd, 0xfedcba98, 0x76543210};
    instruction(binary, &words, UINT64_C(0x0100000000070004) | (uint64_t)address << 20);
    instruction(binary, &words, UINT64_C(0x0100000000070005));
    for (unsigned i = 0; i < 4; ++i)
        instruction(binary, &words,
                    UINT64_C(0x0100000000070000) | (8 + i) | (uint64_t)values[i] << 20);
    uint64_t access = (uint64_t)size << 48 | UINT64_C(1) << 45;
    instruction(binary, &words, UINT64_C(0xeed8000000070408) | access);
    instruction(binary, &words, UINT64_C(0xeed000000007040c) | access);
    instruction(binary, &words, UINT64_C(0x0100000000070004) | UINT64_C(0x1040) << 20);
    unsigned output_size = size < 4 ? 4 : size;
    instruction(binary, &words,
                UINT64_C(0xeed800000007040c) | (uint64_t)output_size << 48 | UINT64_C(1) << 45);
    instruction(binary, &words, UINT64_C(0xe30000000007000f));
    ShaderKey key = {.glsl = 1};
    ShaderInfo *shader = maxwell_translate((const uint8_t *)binary, words * 8, stage, &key);
    if (!shader->msl)
        fprintf(stderr, "%s\n", shader->error);
    assert(shader->msl && shader->uses_gmem_store && shader->uses_gmem_map);
    return shader;
}

static void storage_probe(VkQueue queue, bool fragment_stores, bool vertex_stores)
{
    maxwell_gmem_base = 0x1000;
    maxwell_gmem_size = 0x1000;
    VkBufferCreateInfo buffer_info = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                                      .size = 2048,
                                      .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT
                                               | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT};
    VkBuffer buffer;
    CHECK(vkCreateBuffer(device, &buffer_info, NULL, &buffer));
    VkMemoryRequirements requirements;
    vkGetBufferMemoryRequirements(device, buffer, &requirements);
    VkDeviceMemory memory = allocate(requirements, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
                                                       | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    CHECK(vkBindBufferMemory(device, buffer, memory, 0));
    uint8_t *mapped;
    CHECK(vkMapMemory(device, memory, 0, VK_WHOLE_SIZE, 0, (void **)&mapped));
    StorageRange ranges[NABBIT_STORAGE_RANGES] = {{0x1020, 64}, {0x1000, 64}, {0x1100, 33}};
    StorageMap map;
    assert(storage_map_build(&map, ranges, 0x1000, 0x1000, 512));
    assert(map.entries[NABBIT_STORAGE_RANGES][0] == 2 && map.size == 132);
    memcpy(mapped, map.entries, sizeof map.entries);
    VkDescriptorSetLayoutBinding bindings[] = {
        {GMAP_BUFFER_INDEX, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_ALL, NULL},
        {GFAST_BUFFER_INDEX, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_ALL, NULL}};
    VkDescriptorSetLayoutCreateInfo set_info = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 2,
        .pBindings = bindings};
    VkDescriptorSetLayout sets[2];
    CHECK(vkCreateDescriptorSetLayout(device, &set_info, NULL, &sets[0]));
    sets[1] = sets[0];
    VkPipelineLayoutCreateInfo layout_info = {.sType =
                                                  VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                              .setLayoutCount = 2,
                                              .pSetLayouts = sets};
    VkPipelineLayout layout;
    CHECK(vkCreatePipelineLayout(device, &layout_info, NULL, &layout));
    VkDescriptorPoolSize pool_sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1},
                                         {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1}};
    VkDescriptorPoolCreateInfo pool_info = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                            .maxSets = 1,
                                            .poolSizeCount = 2,
                                            .pPoolSizes = pool_sizes};
    VkDescriptorPool pool;
    CHECK(vkCreateDescriptorPool(device, &pool_info, NULL, &pool));
    VkDescriptorSetAllocateInfo allocation = {.sType =
                                                  VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                              .descriptorPool = pool,
                                              .descriptorSetCount = 1,
                                              .pSetLayouts = sets};
    VkDescriptorSet set;
    CHECK(vkAllocateDescriptorSets(device, &allocation, &set));
    VkDescriptorBufferInfo buffers[] = {{buffer, 0, sizeof map.entries}, {buffer, 1024, map.size}};
    VkWriteDescriptorSet writes[2];
    for (unsigned i = 0; i < 2; ++i)
        writes[i] = (VkWriteDescriptorSet){.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                                           .dstSet = set,
                                           .dstBinding = bindings[i].binding,
                                           .descriptorCount = 1,
                                           .descriptorType = bindings[i].descriptorType,
                                           .pBufferInfo = &buffers[i]};
    vkUpdateDescriptorSets(device, 2, writes, 0, NULL);
    VkAttachmentDescription attachment = {.format = VK_FORMAT_R8G8B8A8_UNORM,
                                          .samples = VK_SAMPLE_COUNT_1_BIT,
                                          .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                          .storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
                                          .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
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
    VkDeviceMemory image_memory;
    VkImage image = make_image(attachment.format, 1, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                               VK_SAMPLE_COUNT_1_BIT, &image_memory);
    VkImageView view = make_view(image, attachment.format);
    VkFramebufferCreateInfo framebuffer_info = {.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                                                .renderPass = pass,
                                                .attachmentCount = 1,
                                                .pAttachments = &view,
                                                .width = 1,
                                                .height = 1,
                                                .layers = 1};
    VkFramebuffer framebuffer;
    CHECK(vkCreateFramebuffer(device, &framebuffer_info, NULL, &framebuffer));
    const char *position =
        "const vec2 p[3]=vec2[3](vec2(-1,-1),vec2(3,-1),vec2(-1,3));gl_Position=vec4(p[gl_VertexIndex],0,1);";
    char vertex_source[256];
    snprintf(vertex_source, sizeof vertex_source, "#version 450\nvoid main(){%s}", position);
    VkShaderModule vertex = module(vertex_source, shaderc_vertex_shader);
    VkShaderModule fragment = module("#version 450\nvoid main(){}", shaderc_fragment_shader);
    // clang-format off
    const struct { unsigned size; uint32_t address; bool valid; } cases[] = {
        {0, 0x1021, true}, {1, 0x1021, true}, {2, 0x1022, true}, {3, 0x1022, true},
        {4, 0x1020, true}, {5, 0x1020, true}, {6, 0x1020, true},
        {0, 0x1120, true}, {2, 0x1120, false}, {6, 0x1058, false},
        {4, 0x1080, false}, {4, 0x0ffc, false}, {4, 0x2000, false}};
    // clang-format on
    const int stages[] = {STAGE_COMPUTE, STAGE_FRAGMENT, STAGE_VERTEX};
    for (unsigned s = 0; s < 3; ++s) {
        int stage = stages[s];
        if ((stage == STAGE_FRAGMENT && !fragment_stores)
            || (stage == STAGE_VERTEX && !vertex_stores))
            continue;
        for (unsigned test = 0; test < sizeof cases / sizeof *cases; ++test) {
            unsigned size = cases[test].size, bytes = size < 2    ? 1
                                                      : size < 4  ? 2
                                                      : size == 4 ? 4
                                                      : size == 5 ? 8
                                                                  : 16;
            uint8_t before[132], expected[132], guest[132];
            memset(before, 0x5a, sizeof before);
            memcpy(expected, before, sizeof expected);
            memcpy(mapped + 1024, before, sizeof before);
            const uint32_t values[] = {0x876543f1, 0x1234abcd, 0xfedcba98, 0x76543210};
            uint32_t loaded[4] = {0};
            if (cases[test].valid) {
                unsigned offset = cases[test].address >= 0x1100 ? 96 + cases[test].address - 0x1100
                                                                : cases[test].address - 0x1000;
                memcpy(expected + offset, values, bytes);
                memcpy(loaded, values, bytes);
                if (size == 1)
                    loaded[0] = (uint32_t)(int32_t)(int8_t)loaded[0];
                if (size == 3)
                    loaded[0] = (uint32_t)(int32_t)(int16_t)loaded[0];
            }
            memcpy(expected + 64, loaded, bytes < 4 ? 4 : bytes);
            ShaderInfo *shader = storage_shader(stage, size, cases[test].address);
            if (stage == STAGE_VERTEX) {
                char *entry = strstr(shader->msl, "void main()");
                assert(entry);
                size_t prefix = (size_t)(entry - shader->msl);
                size_t capacity = strlen(shader->msl) + 512;
                char *wrapped = calloc(capacity, 1);
                snprintf(wrapped, capacity,
                         "%.*svoid storage_main()%s\nvoid main(){storage_main();%s}\n", (int)prefix,
                         shader->msl, entry + strlen("void main()"), position);
                free(shader->msl);
                shader->msl = wrapped;
            }
            VkShaderModule translated =
                module(shader->msl, stage == STAGE_COMPUTE    ? shaderc_compute_shader
                                    : stage == STAGE_FRAGMENT ? shaderc_fragment_shader
                                                              : shaderc_vertex_shader);
            maxwell_free(shader);
            start_commands();
            VkPipeline pipeline;
            if (stage == STAGE_COMPUTE) {
                uint32_t local[] = {1, 1, 1};
                VkSpecializationMapEntry entries[] = {{0, 0, 4}, {1, 4, 4}, {2, 8, 4}};
                VkSpecializationInfo specialization = {3, entries, sizeof local, local};
                VkComputePipelineCreateInfo pipeline_info = {
                    .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
                    .stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                              .stage = VK_SHADER_STAGE_COMPUTE_BIT,
                              .module = translated,
                              .pName = "main",
                              .pSpecializationInfo = &specialization},
                    .layout = layout};
                CHECK(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &pipeline_info, NULL,
                                               &pipeline));
                vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
                vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set,
                                        0, NULL);
                vkCmdDispatch(command, 1, 1, 1);
            } else
                pipeline =
                    draw(pass, framebuffer, layout, stage == STAGE_VERTEX ? translated : vertex,
                         stage == STAGE_FRAGMENT ? translated : fragment, set, 1,
                         VK_SAMPLE_COUNT_1_BIT, stage == STAGE_FRAGMENT ? 1 : 0);
            VkMemoryBarrier host = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                                    .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
                                    .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
            vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                 VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, NULL, 0, NULL);
            submit_commands(queue);
            if (memcmp(expected, mapped + 1024, sizeof expected)) {
                fprintf(stderr, "storage stage %d case %u mismatch\n", stage, test);
                for (unsigned i = 0; i < sizeof expected; ++i)
                    if (expected[i] != mapped[1024 + i])
                        fprintf(stderr, "byte %u: expected %02x, got %02x\n", i, expected[i],
                                mapped[1024 + i]);
                exit(1);
            }
            memcpy(guest, before, sizeof guest);
            guest[0] = 0xa5;
            storage_copy_changes(guest, before, mapped + 1024, sizeof guest);
            expected[0] = 0xa5;
            assert(!memcmp(guest, expected, sizeof guest));
            vkDestroyPipeline(device, pipeline, NULL);
            vkDestroyShaderModule(device, translated, NULL);
        }
    }
    puts(
        "GPU storage probe verified compute/graphics writes, signed loads, aliases, bounds and CPU merge");
    vkDestroyShaderModule(device, vertex, NULL);
    vkDestroyShaderModule(device, fragment, NULL);
    vkDestroyFramebuffer(device, framebuffer, NULL);
    vkDestroyRenderPass(device, pass, NULL);
    vkDestroyImageView(device, view, NULL);
    vkDestroyImage(device, image, NULL);
    vkFreeMemory(device, image_memory, NULL);
    vkDestroyDescriptorPool(device, pool, NULL);
    vkDestroyPipelineLayout(device, layout, NULL);
    vkDestroyDescriptorSetLayout(device, sets[0], NULL);
    vkUnmapMemory(device, memory);
    vkDestroyBuffer(device, buffer, NULL);
    vkFreeMemory(device, memory, NULL);
}
