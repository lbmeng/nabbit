#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef uint64_t RomFsHeader[10];

const uint8_t *map_storage_image(const char *path, const char *name, bool optional,
                                 uint64_t *length);
