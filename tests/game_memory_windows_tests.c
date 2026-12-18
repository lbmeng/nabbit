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
    uint64_t pages[2], bytes, start = GUEST_BASE + HEAP_BASE;
    CHECK(plat_written_pages(start, 8192, pages, 2, &bytes) == 1);
    CHECK(bytes == 4096 && pages[0] == start);
    check_written_pages();

    DWORD previous;
    void *second = G2H(HEAP_BASE + 4096);
    CHECK(VirtualProtect(second, 4096, PAGE_READONLY, &previous));
    CHECK(plat_guest_readable(HEAP_BASE, 8192));
    CHECK(VirtualProtect(second, 4096, PAGE_NOACCESS, &previous));
    CHECK(plat_guest_readable(HEAP_BASE, 4096));
    CHECK(!plat_guest_readable(HEAP_BASE, 4097));
    CHECK(VirtualProtect(second, 4096, PAGE_READWRITE | PAGE_GUARD, &previous));
    CHECK(!plat_guest_readable(HEAP_BASE, 4097));
    puts("Windows guest protections and GetWriteWatch passed");
    return 0;
}
