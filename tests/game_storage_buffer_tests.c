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
    puts("Storage-buffer maps preserve byte ranges, alignment and bounds");
    return 0;
}
