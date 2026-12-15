#include <stdio.h>
#include <stdlib.h>

#include "graphics/storage_buffer.h"

#define CHECK(value)                                            \
    do {                                                        \
        if (!(value)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #value); \
            exit(1);                                            \
        }                                                       \
    } while (0)

int main(void)
{
    StorageRange ranges[NABBIT_STORAGE_RANGES] = {{0x1010, 3}, {0, 0}, {0x1080, 33}};
    StorageMap map;
    CHECK(storage_map_build(&map, ranges, 0x1000, 0x1000, 64));
    CHECK(map.size == 52 && map.entries[NABBIT_STORAGE_RANGES][0] == 2);
    CHECK(map.entries[0][0] == 0x10 && map.entries[0][1] == 3 && map.entries[0][2] == 0);
    CHECK(map.entries[1][0] == 0x80 && map.entries[1][1] == 33 && map.entries[1][2] == 4);
    CHECK(!storage_map_build(&map, ranges, 0x1000, 0x1000, 51));
    ranges[0].addr = 0x1011;
    CHECK(!storage_map_build(&map, ranges, 0x1000, 0x1000, 64));
    ranges[0].addr = 0xfff;
    CHECK(!storage_map_build(&map, ranges, 0x1000, 0x1000, 64));
    ranges[0].addr = 0x1fff;
    CHECK(!storage_map_build(&map, ranges, 0x1000, 0x1000, 64));
    ranges[0] = (StorageRange){UINT64_MAX - 1, 3};
    CHECK(!storage_map_build(&map, ranges, 0x1000, 0x1000, 64));
    memset(ranges, 0, sizeof ranges);
    CHECK(storage_map_build(&map, ranges, 0x1000, 0x1000, 64));
    CHECK(map.size == 0 && map.entries[NABBIT_STORAGE_RANGES][0] == 0);
    ranges[0] = (StorageRange){0x1030, 32};
    ranges[1] = (StorageRange){0x1000, 64};
    ranges[2] = (StorageRange){0x1020, 4};
    ranges[3] = (StorageRange){0x1050, 16};
    CHECK(storage_map_build(&map, ranges, 0x1000, 0x1000, 96));
    CHECK(map.size == 96 && map.entries[NABBIT_STORAGE_RANGES][0] == 1);
    CHECK(map.entries[0][0] == 0 && map.entries[0][1] == 96);
    uint8_t old[] = {1, 2, 3, 4}, now[] = {1, 7, 3, 8}, guest[] = {9, 2, 6, 4};
    storage_copy_changes(guest, old, now, 4);
    CHECK(!memcmp(guest, (uint8_t[]){9, 7, 6, 8}, 4));
    memset(ranges, 0, sizeof ranges);
    for (unsigned i = 0; i < NABBIT_STORAGE_RANGES; ++i)
        ranges[i] = (StorageRange){0x1000 + i * 32, 16};
    CHECK(storage_map_build(&map, ranges, 0x1000, 0x1000, 512));
    CHECK(map.size == 512 && map.entries[NABBIT_STORAGE_RANGES][0] == NABBIT_STORAGE_RANGES);
    puts("Aliased storage bindings share bytes; writeback preserves unrelated CPU writes");
    puts("Storage-buffer maps preserve byte ranges, alignment and bounds");
    return 0;
}
