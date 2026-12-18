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
    CHECK(plat_reserve_guest());
    CHECK(!plat_guest_readable(0, 1));
    CHECK(!plat_guest_readable(UINT32_MAX, 2));
    CHECK(!plat_guest_readable(GUEST_SPACE, 0));
    CHECK(!plat_guest_readable(HEAP_BASE, 1));
    plat_commit(GUEST_BASE + HEAP_BASE + 4095, 2);
    CHECK(plat_guest_readable(HEAP_BASE, 8192));
    CHECK(!plat_guest_readable(HEAP_BASE - 1, 2));
    CHECK(!plat_guest_readable(HEAP_BASE, 8193));
    ST32(HEAP_BASE, 123);
    CHECK(!plat_reserve_guest() && LD32(HEAP_BASE) == 123);
}
