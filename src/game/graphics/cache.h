#pragma once

#include <stdbool.h>
#include <stddef.h>

// Initialize once before compiler workers start; one process owns cache writes
void nabbit_cache_init(void);
bool nabbit_cache_writable(void);
void *nabbit_cache_read(const char *name, size_t limit, size_t *size);
bool nabbit_cache_write(const char *name, const void *data, size_t size);
