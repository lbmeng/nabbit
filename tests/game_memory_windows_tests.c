#include <windows.h>

#include "game_memory_tests.h"
#include "runner_host.h"

_Noreturn void runner_fail(const char *message)
{
    fprintf(stderr, "%s\n", message);
    exit(1);
}

int main(void)
{
    check_guest_mapping();
    DWORD previous;
    void *second = G2H(HEAP_BASE + 4096);
    CHECK(VirtualProtect(second, 4096, PAGE_READONLY, &previous));
    CHECK(plat_guest_readable(HEAP_BASE, 8192));
    CHECK(VirtualProtect(second, 4096, PAGE_NOACCESS, &previous));
    CHECK(plat_guest_readable(HEAP_BASE, 4096));
    CHECK(!plat_guest_readable(HEAP_BASE, 4097));
    CHECK(VirtualProtect(second, 4096, PAGE_READWRITE | PAGE_GUARD, &previous));
    CHECK(!plat_guest_readable(HEAP_BASE, 4097));
    puts("Windows guest protections passed");
    return 0;
}
