#pragma once

#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

bool desktop_device_font(unsigned index, char *path, size_t capacity, unsigned *face);
unsigned long desktop_process_id(void);

#ifdef __cplusplus
}
#endif
