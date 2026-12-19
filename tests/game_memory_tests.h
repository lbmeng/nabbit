#pragma once

#include <stdlib.h>

#include "runtime_host.h"
#include "rt.h"

#define CHECK(test)                                            \
    do {                                                       \
        if (!(test)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #test); \
            exit(1);                                           \
        }                                                      \
    } while (0)

static void check_guest_mapping(void)
{
    char short_path[2];
    CHECK(!plat_exe_path(short_path, 0));
    CHECK(!plat_exe_path(short_path, 1));
    CHECK(!plat_exe_path(short_path, sizeof short_path));
    CHECK(!plat_map_shader_code(0));
    CHECK(!plat_map_shader_code((size_t)HEAP_MAX + 1));
    CHECK(plat_reserve_guest());
    CHECK(!plat_guest_readable(0, 1));
    CHECK(!plat_guest_readable(UINT32_MAX, 2));
    CHECK(!plat_guest_readable(GUEST_SPACE, 0));
    CHECK(!plat_guest_readable(HEAP_BASE, 1));
    plat_commit(GUEST_BASE + HEAP_BASE + 4095, 2);
    CHECK(plat_guest_readable(HEAP_BASE, 8192));
    CHECK(!plat_guest_readable(HEAP_BASE - 1, 2));
    CHECK(!plat_guest_readable(HEAP_BASE, 8193));
    uint64_t start = GUEST_BASE + HEAP_BASE, page, bytes;
    CHECK(plat_written_pages(start, 0, &page, 1, &bytes) == -1);
    CHECK(plat_written_pages(start, 4096, &page, 0, &bytes) == -1);
    CHECK(plat_written_pages(start + 1, 4096, &page, 1, &bytes) == -1);
    CHECK(plat_written_pages(start, 4095, &page, 1, &bytes) == -1);
    CHECK(plat_written_pages(start - 4096, 4096, &page, 1, &bytes) == -1);
    CHECK(plat_written_pages(start + HEAP_MAX - 4096, 8192, &page, 1, &bytes) == -1);
    ST32(HEAP_BASE, 123);
    CHECK(!plat_reserve_guest() && LD32(HEAP_BASE) == 123);
}

static void check_written_pages(void)
{
    uint64_t pages[2], bytes, start = GUEST_BASE + HEAP_BASE;
    CHECK(plat_written_pages(start, 8192, pages, 2, &bytes) == 0);
    ST32(HEAP_BASE, 456);
    ST32(HEAP_BASE + 4, 789);
    CHECK(plat_written_pages(start, 8192, pages, 2, &bytes) == 1 && pages[0] == start);
    CHECK(bytes == 4096);
    CHECK(plat_written_pages(start, 8192, pages, 2, &bytes) == 0);
    ST32(HEAP_BASE + 4100, 321);
    CHECK(plat_written_pages(start, 8192, pages, 2, &bytes) == 1 && pages[0] == start + 4096);
    ST32(HEAP_BASE, 123);
    ST32(HEAP_BASE + 4096, 654);
    CHECK(plat_written_pages(start, 8192, pages, 2, &bytes) == 2);
    CHECK((pages[0] == start && pages[1] == start + 4096)
          || (pages[0] == start + 4096 && pages[1] == start));
    CHECK(plat_written_pages(start, 8192, pages, 2, &bytes) == 0);
}
