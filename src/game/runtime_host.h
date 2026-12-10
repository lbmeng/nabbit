#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define GUEST_SPACE UINT64_C(0x100000000)
enum { GUEST_PAGE_SIZE = 4096 };

bool plat_reserve_guest(void);
bool plat_exe_path(char *buffer, size_t size);
FILE *plat_fopen_utf8(const char *path, const char *mode);
bool plat_guest_readable(uint64_t address, size_t size);
int plat_written_pages(uint64_t address, uint64_t size, uint64_t *pages, int max,
                       uint64_t *page_size);
const char *plat_write_watch_mode(void);
uint64_t plat_write_watch_faults(void);
uint64_t plat_now_ns(void);
void plat_sleep_until_ns(uint64_t deadline);
void plat_commit(uint64_t address, uint64_t size);
bool plat_map_shader_code(size_t size);

extern const char plat_path_separator;
