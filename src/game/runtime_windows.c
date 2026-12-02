#include <windows.h>
#include <limits.h>

#include "runner_host.h"
#include "runtime_host.h"

bool plat_reserve_guest(void)
{
    return VirtualAlloc((void *)(uintptr_t)GUEST_BASE, GUEST_SPACE, MEM_RESERVE, PAGE_NOACCESS)
           == (void *)(uintptr_t)GUEST_BASE;
}

uint64_t rt_ticks(void)
{
    LARGE_INTEGER counter, frequency;
    QueryPerformanceCounter(&counter);
    QueryPerformanceFrequency(&frequency);
    return (uint64_t)counter.QuadPart / frequency.QuadPart * 19200000
           + (uint64_t)(counter.QuadPart % frequency.QuadPart) * 19200000 / frequency.QuadPart;
}

void plat_commit(uint64_t address, uint64_t size)
{
    if (VirtualAlloc((void *)(uintptr_t)address, size, MEM_COMMIT, PAGE_READWRITE)
        != (void *)(uintptr_t)address)
        runner_fail("cannot commit guest memory");
}
