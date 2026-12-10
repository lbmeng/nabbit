#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <shaderc/shaderc.h>

#include "nvn/maxwell/shader.h"

static shaderc_compiler_t compiler;

static ShaderInfo *translate(uint64_t instruction)
{
    uint64_t binary[19] = {0};
    uint32_t outputs = 15;
    memcpy((char *)binary + 0x78, &outputs, sizeof outputs);
    binary[17] = instruction;
    binary[18] = UINT64_C(0xe30000000007000f);
    ShaderKey key = {.glsl = 1};
    ShaderInfo *shader =
        maxwell_translate((const uint8_t *)binary, sizeof binary, STAGE_FRAGMENT, &key);
    if (!shader->msl)
        fprintf(stderr, "%016llx: %s\n", (unsigned long long)instruction, shader->error);
    assert(shader->msl);
    return shader;
}

static void compile(ShaderInfo *shader, unsigned opcode)
{
    shaderc_compile_options_t options = shaderc_compile_options_initialize();
    shaderc_compile_options_set_target_env(options, shaderc_target_env_vulkan,
                                           shaderc_env_version_vulkan_1_1);
    shaderc_compilation_result_t result = shaderc_compile_into_spv(
        compiler, shader->msl, strlen(shader->msl),
        shader->stage == STAGE_COMPUTE ? shaderc_compute_shader : shaderc_fragment_shader,
        "synthetic", "main", options);
    if (shaderc_result_get_compilation_status(result) != shaderc_compilation_status_success)
        fprintf(stderr, "%s\n%s\n", shaderc_result_get_error_message(result), shader->msl);
    assert(shaderc_result_get_compilation_status(result) == shaderc_compilation_status_success);
    const uint32_t *words = (const uint32_t *)shaderc_result_get_bytes(result);
    size_t count = shaderc_result_get_length(result) / 4;
    bool found = false;
    for (size_t i = 5; i < count; i += words[i] >> 16) {
        assert(words[i] >> 16);
        if ((words[i] & 0xffff) == opcode)
            found = true;
    }
    assert(found);
    shaderc_result_release(result);
    shaderc_compile_options_release(options);
}

static void gather(void)
{
    for (unsigned component = 0; component < 4; ++component)
        for (unsigned shadow = 0; shadow < 2; ++shadow)
            for (unsigned offset = 0; offset < 2; ++offset)
                for (unsigned half = 0; half < 2; ++half) {
                    uint64_t word = UINT64_C(0xdf00008020870400) | (uint64_t)component << 52
                                    | (uint64_t)shadow << 50 | (uint64_t)offset << 51
                                    | (uint64_t)half << 55;
                    ShaderInfo *shader = translate(word);
                    assert(shader->ntex == 1 && shader->tex[0].type == TEXTYPE_2D);
                    assert(shader->tex[0].shadow == (bool)shadow);
                    assert(shader->tex[0].handle_offset == 32);
                    if (shadow && offset)
                        assert(strstr(shader->msl, "gather_compare = as_f(r9)"));
                    if (!shadow && !offset)
                        assert(strstr(shader->msl, "vec2(as_f(r4), as_f(r8))"));
                    if (half)
                        assert(strstr(shader->msl, "packHalf2x16(vec2(t[0], t[1]))"));
                    compile(shader, shadow ? 97 : 96);
                    maxwell_free(shader);
                }
    for (unsigned dimension = 2; dimension <= 7; ++dimension) {
        if (dimension == 4 || dimension == 5)
            continue;
        for (unsigned offset = 0; offset < (dimension < 4 ? 3 : 1); ++offset) {
            uint64_t word =
                UINT64_C(0xc838008380870400) | (uint64_t)dimension << 28 | (uint64_t)offset << 54;
            ShaderInfo *shader = translate(word);
            assert(shader->tex[0].is_array == (bool)(dimension & 1));
            if (offset == 2) {
                assert(strstr(shader->msl, "gather_offset0 = r8"));
                assert(strstr(shader->msl, "gather_offset1 = r9"));
                assert(strstr(shader->msl, "gather_value[3] = textureGather"));
                assert(strstr(shader->msl, ")[3]"));
            }
            compile(shader, 96);
            maxwell_free(shader);
        }
    }
    ShaderInfo *zero = translate(UINT64_C(0xc8380087aff7fffe));
    assert(!strstr(zero->msl, "r256") && !strstr(zero->msl, "r255"));
    compile(zero, 96);
    maxwell_free(zero);
}

static void surfaces(void)
{
    for (unsigned dimension = 0; dimension < 6; ++dimension) {
        if (dimension == 1)
            continue;
        for (unsigned raw = 0; raw < 2; ++raw) {
            uint64_t binary[] = {0,
                                 UINT64_C(0xeb28000000070400) | (uint64_t)dimension << 33
                                     | UINT64_C(72) << 36 | (uint64_t)raw << 52
                                     | (uint64_t)(raw ? 4 : 15) << 20,
                                 UINT64_C(0xe30000000007000f)};
            ShaderKey key = {.glsl = 1};
            ShaderInfo *shader =
                maxwell_translate((const uint8_t *)binary, sizeof binary, STAGE_COMPUTE, &key);
            assert(shader->msl && shader->tex[0].is_image && shader->tex[0].image_write);
            assert(shader->tex[0].handle_offset == 0x120 && !shader->tex[0].image_read);
            compile(shader, 99);
            maxwell_free(shader);
            if (!raw)
                continue;
            binary[1] ^= UINT64_C(1) << 53;
            binary[1] |= UINT64_C(1) << 23;
            shader = maxwell_translate((const uint8_t *)binary, sizeof binary, STAGE_COMPUTE, &key);
            assert(shader->msl && shader->tex[0].image_read && !shader->tex[0].image_write);
            assert(strstr(shader->msl, "int(r4) >> 2"));
            compile(shader, 98);
            maxwell_free(shader);
        }
    }
    for (unsigned sign = 0; sign < 2; ++sign) {
        uint64_t binary[] = {0, UINT64_C(0xea00048600d70404) | (uint64_t)sign << 51,
                             UINT64_C(0xe30000000007000f)};
        ShaderKey key = {.glsl = 1};
        ShaderInfo *shader =
            maxwell_translate((const uint8_t *)binary, sizeof binary, STAGE_COMPUTE, &key);
        assert(shader->msl && shader->tex[0].image_atomic && shader->tex[0].image_write
               && shader->tex[0].image_read);
        compile(shader, 234);
        maxwell_free(shader);
    }
}

int main(void)
{
    compiler = shaderc_compiler_initialize();
    assert(compiler);
    gather();
    surfaces();
    ShaderInfo *multisample = translate(UINT64_C(0xdad0008020870400));
    assert(multisample->tex[0].type == TEXTYPE_2D_MS);
    assert(strstr(multisample->msl, "sampler2DMS t0"));
    assert(strstr(multisample->msl, "texelFetch(t0, ivec2(r4, r5), int(r8))"));
    assert(!multisample->uses_rscale);
    compile(multisample, 95);
    maxwell_free(multisample);
    for (unsigned size = 0; size <= 6; ++size) {
        uint64_t binary[] = {0,
                             UINT64_C(0xef58000000070408) | (uint64_t)size << 48,
                             UINT64_C(0xf0a8000000070000),
                             UINT64_C(0xef48000000070400) | (uint64_t)size << 48,
                             0,
                             UINT64_C(0xe30000000007000f)};
        ShaderKey key = {.glsl = 1, .shared_memory = 800};
        ShaderInfo *shared =
            maxwell_translate((const uint8_t *)binary, sizeof binary, STAGE_COMPUTE, &key);
        assert(shared->msl && strstr(shared->msl, "shared uint smem[200]"));
        if (size < 4)
            assert(strstr(shared->msl, "atomicAnd(smem"));
        compile(shared, 224);
        maxwell_free(shared);
        key.shared_memory = 0;
        shared = maxwell_translate((const uint8_t *)binary, sizeof binary, STAGE_COMPUTE, &key);
        assert(!shared->msl && strstr(shared->error, "invalid shared memory"));
        maxwell_free(shared);
    }
    shaderc_compiler_release(compiler);
    puts("Maxwell gather encodings, operands and SPIR-V compilation passed");
    return 0;
}
