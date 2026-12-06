#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { NABBIT_STORAGE_RANGES = 16 };
typedef struct {
    uint64_t addr, size;
} StorageRange;
typedef struct {
    uint32_t entries[NABBIT_STORAGE_RANGES + 1][4];
    uint64_t size;
} StorageMap;

static inline bool storage_map_build(StorageMap *map, const StorageRange *ranges, uint64_t base,
                                     uint64_t space, uint64_t limit)
{
    memset(map, 0, sizeof *map);
    unsigned count = 0;
    for (unsigned i = 0; i < NABBIT_STORAGE_RANGES; ++i) {
        StorageRange r = ranges[i];
        if (!r.size)
            continue;
        uint64_t offset = (map->size + 15) & ~UINT64_C(15);
        if ((r.addr & 3) || r.addr < base || r.addr - base > UINT32_MAX || r.addr - base > space
            || r.size > UINT32_MAX || r.size > space - (r.addr - base) || offset > limit
            || r.size > limit - offset)
            return false;
        map->entries[count][0] = (uint32_t)(r.addr - base);
        map->entries[count][1] = (uint32_t)r.size;
        map->entries[count][2] = (uint32_t)(offset / 4);
        map->size = offset + r.size;
        ++count;
    }
    map->size = (map->size + 3) & ~UINT64_C(3);
    map->entries[NABBIT_STORAGE_RANGES][0] = count;
    return map->size <= limit;
}
