#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { NABBIT_STORAGE_BINDINGS = 16, NABBIT_STORAGE_RANGES = 32 };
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
    StorageRange sorted[NABBIT_STORAGE_RANGES];
    unsigned count = 0;
    for (unsigned i = 0; i < NABBIT_STORAGE_RANGES; ++i) {
        StorageRange r = ranges[i];
        if (!r.size)
            continue;
        if ((r.addr & 3) || r.addr < base || r.addr - base > UINT32_MAX || r.addr - base > space
            || r.size > UINT32_MAX || r.size > space - (r.addr - base)
            || r.size > UINT64_MAX - r.addr)
            return false;
        unsigned at = count++;
        while (at && sorted[at - 1].addr > r.addr) {
            sorted[at] = sorted[at - 1];
            --at;
        }
        sorted[at] = r;
    }
    unsigned merged = 0;
    for (unsigned i = 0; i < count; ++i) {
        StorageRange r = sorted[i];
        while (i + 1 < count && sorted[i + 1].addr <= r.addr + r.size) {
            StorageRange next = sorted[++i];
            if (next.addr + next.size > r.addr + r.size)
                r.size = next.addr + next.size - r.addr;
        }
        uint64_t offset = (map->size + 15) & ~UINT64_C(15);
        if (r.size > UINT32_MAX || offset > limit || r.size > limit - offset)
            return false;
        map->entries[merged][0] = (uint32_t)(r.addr - base);
        map->entries[merged][1] = (uint32_t)r.size;
        map->entries[merged][2] = (uint32_t)(offset / 4);
        map->size = offset + r.size;
        ++merged;
    }
    map->size = (map->size + 3) & ~UINT64_C(3);
    map->entries[NABBIT_STORAGE_RANGES][0] = merged;
    return map->size <= limit;
}

// Preserve CPU bytes that the GPU did not modify while this command ran
static inline void storage_copy_changes(void *guest, const void *before, const void *after,
                                        uint64_t size)
{
    uint8_t *dst = guest;
    const uint8_t *old = before, *now = after;
    for (uint64_t i = 0; i < size; ++i)
        if (old[i] != now[i])
            dst[i] = now[i];
}
