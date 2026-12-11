#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>

#include "rt.h"
#include "catalog.h"
#include "prepare.h"
#include "report_sink.h"
#include "nvn/vulkan/vk.h"
#include "nvn/vulkan/shaders.h"

static void json_string(FILE *file, const char *text)
{
    fputc('"', file);
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p) {
        if (*p == '"' || *p == '\\') {
            fputc('\\', file);
            fputc(*p, file);
        } else if (*p < 32)
            fprintf(file, "\\u%04x", *p);
        else
            fputc(*p, file);
    }
    fputc('"', file);
}

static bool report(ReportSink *output, const char *status, uint32_t total, uint32_t ready,
                   uint32_t failed, uint32_t unsupported, bool saved, uint64_t started)
{
    FILE *file = report_sink_begin(output);
    if (!file)
        return false;
    uint64_t hits, compiled;
    vk_shader_cache_stats(&hits, &compiled);
    fprintf(
        file,
        "{\"schema\":1,\"status\":\"%s\",\"renderer\":\"%s\",\"programs\":%u,"
        "\"ready\":%u,\"failed\":%u,\"unsupported\":%u,\"pipelines_created\":%u,"
        "\"spirv_cache_hits\":%llu,\"spirv_compiled\":%llu,\"pipeline_cache_loaded_bytes\":%llu,"
        "\"cache_saved\":%s,\"elapsed_ms\":%llu,\"vendor_id\":%u,\"device_id\":%u,"
        "\"driver_version\":%u,\"api_version\":%u,\"device_name\":",
        status, SHADER_ID, total, ready, failed, unsupported, vk_prepare_pipeline_count(),
        (unsigned long long)hits, (unsigned long long)compiled,
        (unsigned long long)g_vk.pipeline_cache_loaded, saved ? "true" : "false",
        (unsigned long long)((plat_now_ns() - started) / 1000000), g_vk.props.vendorID,
        g_vk.props.deviceID, g_vk.props.driverVersion, g_vk.props.apiVersion);
    json_string(file, g_vk.props.deviceName);
    fputs(",\"pipeline_cache_uuid\":\"", file);
    for (unsigned i = 0; i < VK_UUID_SIZE; ++i)
        fprintf(file, "%02x", g_vk.props.pipelineCacheUUID[i]);
    fputs("\"}\n", file);
    return report_sink_publish(output, file);
}

int nabbit_prepare_graphics(const char *catalog_path, const char *report_path)
{
    ReportSink *output = report_sink_create(report_path);
    if (!output) {
        LOG("[prepare] invalid report path\n");
        return 1;
    }
    FILE *file = plat_fopen_utf8(catalog_path, "rb");
    if (!file) {
        LOG("[prepare] cannot open the shader catalog\n");
        free(output);
        return 1;
    }
    bool ok = !fseek(file, 0, SEEK_END);
    long size = ok ? ftell(file) : -1;
    unsigned char *data = size > 0 && size <= NABBIT_CATALOG_LIMIT ? malloc((size_t)size) : NULL;
    ok = data && !fseek(file, 0, SEEK_SET) && fread(data, 1, (size_t)size, file) == (size_t)size;
    fclose(file);
    NabbitShaderCatalog catalog;
    if (!ok || !nabbit_catalog_read(data, (size_t)size, &catalog) || catalog.programs >= 16384) {
        LOG("[prepare] invalid or oversized shader catalog\n");
        free(data);
        free(output);
        return 1;
    }
    if (!plat_map_shader_code((size_t)size)) {
        LOG("[prepare] cannot map shader code\n");
        free(data);
        free(output);
        return 1;
    }
    memcpy(G2H(HEAP_BASE), data, (size_t)size);
    free(data);
    catalog.data = G2H(HEAP_BASE);
    NvnProgram *programs = calloc(catalog.programs, sizeof *programs);
    unsigned char *controls = calloc(catalog.shaders, 0x758);
    void **pending = calloc(catalog.programs, sizeof *pending);
    if (!programs || !controls || !pending) {
        LOG("[prepare] cannot allocate program metadata\n");
        free(programs);
        free(controls);
        free(pending);
        free(output);
        return 1;
    }
    for (uint32_t i = 0; i < catalog.programs; ++i) {
        uint32_t indices[6];
        nabbit_catalog_program(&catalog, i, indices);
        for (unsigned stage = 0; stage < 6; ++stage) {
            if (indices[stage] == UINT32_MAX)
                continue;
            NabbitCatalogShader shader;
            nabbit_catalog_shader(&catalog, indices[stage], &shader);
            unsigned char *control = controls + (size_t)indices[stage] * 0x758;
            memcpy(control + 0x748, shader.local_size, sizeof shader.local_size);
            memcpy(control + 0x754, &shader.shared_memory, sizeof shader.shared_memory);
            programs[i].stages[stage] =
                (NvnShaderStage){.stage = stage,
                                 .code_addr = HEAP_BASE + shader.code_offset,
                                 .const_offset = shader.constant_offset,
                                 .const_size = shader.constant_size,
                                 .control = control};
            programs[i].stage_mask |= 1u << stage;
        }
    }
    uint64_t started = plat_now_ns(), last_report = 0;
    nabbit_ui_init_for_preparation();
    backend_init();
    if (!vk_prepare_begin()) {
        LOG("[prepare] shader cache is disabled or owned by another process\n");
        rt_exit(1);
    }
    uint32_t queued = 0, ready = 0, failed = 0, unsupported = 0;
    while (ready + failed + unsupported < catalog.programs || !vk_prepare_idle()) {
        SDL_PumpEvents();
        // Bound compiler pressure while keeping all three compilation workers fed
        if (queued < catalog.programs && queued - ready - failed - unsupported < 32) {
            pending[queued] = vk_prepare_program(&programs[queued]);
            if (!pending[queued])
                ++unsupported;
            ++queued;
        }
        for (uint32_t i = 0; i < queued; ++i) {
            if (!pending[i])
                continue;
            int state = vk_prepare_poll(pending[i]);
            if (!state)
                continue;
            if (state > 0)
                ++ready;
            else {
                ++failed;
                LOG("[prepare] program %u failed\n", i);
            }
            vk_prepare_release(pending[i]);
            pending[i] = NULL;
        }
        vk_prepare_idle();
        uint64_t now = plat_now_ns();
        if (now - last_report >= 250000000) {
            if (!report(output, "running", catalog.programs, ready, failed, unsupported, false,
                        started))
                FATAL("cannot publish graphics preparation progress\n");
            last_report = now;
        }
        SDL_Delay(1);
    }
    bool saved = vk_save_pipeline_cache();
    bool complete = !failed && !unsupported && saved;
    if (!report(output, complete ? "complete" : "failed", catalog.programs, ready, failed,
                unsupported, saved, started))
        FATAL("cannot publish graphics preparation result\n");
    LOG("[prepare] %u ready, %u failed, %u unsupported; %u pipelines created\n", ready, failed,
        unsupported, vk_prepare_pipeline_count());
    free(programs);
    free(controls);
    free(pending);
    free(output);
    rt_exit(complete ? 0 : 1);
}
