#include "catalog.h"

#include <string.h>

typedef struct {
    char magic[8];
    uint32_t version, shaders, programs, reserved;
    uint64_t size;
} Header;

_Static_assert(sizeof(Header) == 32, "catalog header layout");
_Static_assert(sizeof(NabbitCatalogShader) == 48, "catalog shader layout");

void nabbit_catalog_shader(const NabbitShaderCatalog *catalog, uint32_t index,
                           NabbitCatalogShader *shader)
{
    memcpy(shader, catalog->data + sizeof(Header) + (size_t)index * sizeof *shader, sizeof *shader);
}

void nabbit_catalog_program(const NabbitShaderCatalog *catalog, uint32_t index, uint32_t stages[6])
{
    size_t base = sizeof(Header) + (size_t)catalog->shaders * sizeof(NabbitCatalogShader);
    memcpy(stages, catalog->data + base + (size_t)index * 24, 24);
}

bool nabbit_catalog_read(const void *data, size_t size, NabbitShaderCatalog *catalog)
{
    if (!data || !catalog || size < sizeof(Header) || size > NABBIT_CATALOG_LIMIT)
        return false;
    Header header;
    memcpy(&header, data, sizeof header);
    if (memcmp(header.magic, "NSMSHDR", 8) || (header.version != 1 && header.version != 2)
        || header.size != size || header.reserved || !header.shaders || header.shaders > 65536
        || !header.programs || header.programs > 65536)
        return false;
    size_t end = sizeof(Header) + (size_t)header.shaders * sizeof(NabbitCatalogShader)
                 + (size_t)header.programs * 24;
    end = (end + 15) & ~(size_t)15;
    if (end > size)
        return false;
    NabbitShaderCatalog view = {data, size, header.shaders, header.programs};
    for (uint32_t index = 0; index < header.shaders; ++index) {
        NabbitCatalogShader shader;
        nabbit_catalog_shader(&view, index, &shader);
        if (shader.stage >= 6
            || (shader.shared_memory && (header.version == 1 || shader.stage != 5))
            || shader.shared_memory > 65536 || shader.shared_memory % 4 || shader.padding
            || shader.code_offset != end || !shader.code_size || shader.code_size > 16 * 1024 * 1024
            || shader.code_size > size - end || !shader.constant_offset
            || shader.constant_offset > shader.code_size
            || shader.constant_size > shader.code_size - shader.constant_offset)
            return false;
        uint64_t group = 1;
        for (unsigned i = 0; i < 3; ++i) {
            if (!shader.local_size[i] || shader.local_size[i] > 1024)
                return false;
            group *= shader.local_size[i];
        }
        if (group > 1024)
            return false;
        if (shader.stage != 5) {
            uint32_t magic, sph;
            if (shader.code_size < 0x80 || shader.constant_offset < 0x80 || group != 1)
                return false;
            memcpy(&magic, view.data + end, 4);
            memcpy(&sph, view.data + end + 0x30, 4);
            const unsigned sph_stage[] = {1, 5, 4, 2, 3};
            if (magic != 0x12345678 || ((sph >> 10) & 15) != sph_stage[shader.stage])
                return false;
        }
        end += (shader.code_size + 15u) & ~15u;
        if (end > size)
            return false;
    }
    if (end != size)
        return false;
    for (uint32_t index = 0; index < header.programs; ++index) {
        uint32_t stages[6], mask = 0;
        nabbit_catalog_program(&view, index, stages);
        for (unsigned stage = 0; stage < 6; ++stage) {
            if (stages[stage] == UINT32_MAX)
                continue;
            if (stages[stage] >= header.shaders)
                return false;
            NabbitCatalogShader shader;
            nabbit_catalog_shader(&view, stages[stage], &shader);
            if (shader.stage != stage)
                return false;
            mask |= 1u << stage;
        }
        if (!mask || ((mask & 32) && mask != 32))
            return false;
    }
    *catalog = view;
    return true;
}
