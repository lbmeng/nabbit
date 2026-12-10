#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { NABBIT_CATALOG_LIMIT = 256 * 1024 * 1024, NABBIT_CATALOG_STAGES = 6 };

typedef struct {
    uint32_t stage, constant_offset, constant_size, code_size;
    uint32_t local_size[3], shared_memory;
    uint64_t code_offset, padding;
} NabbitCatalogShader;

typedef struct {
    const unsigned char *data;
    size_t size;
    uint32_t shaders, programs;
} NabbitShaderCatalog;

// The caller retains ownership of data until all shader compilation has finished
bool nabbit_catalog_read(const void *data, size_t size, NabbitShaderCatalog *catalog);
void nabbit_catalog_shader(const NabbitShaderCatalog *catalog, uint32_t index,
                           NabbitCatalogShader *shader);
void nabbit_catalog_program(const NabbitShaderCatalog *catalog, uint32_t index,
                            uint32_t stages[NABBIT_CATALOG_STAGES]);
